// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_leftoverscanner.cpp
 * @brief Проверка поиска остатков Windows на песочнице и подставном реестре.
 */

#include "leftoverscanner.h"
#include "leftovermatcher.h"
#include "protectedlocations.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>
#include <memory>

using electroclean::InstalledProgram;
using electroclean::IRegistryReader;
using electroclean::Leftover;
using electroclean::LeftoverScanSettings;
using electroclean::MatchConfidence;
using electroclean::WindowsLeftoverScanner;

namespace {

/** @brief Подставной реестр: дерево ключей и значений задаётся прямо в тесте. */
class FakeRegistryReader final : public IRegistryReader
{
public:
    QHash<QString, QStringList> children;           /**< Ключ → полные пути подразделов. */
    QHash<QString, QHash<QString, QString>> values; /**< Ключ → значения. */

    bool keyExists(const QString &keyPath) const override
    {
        return children.value(keyPath).size() > 0 || values.value(keyPath).size() > 0;
    }

    QStringList childKeys(const QString &keyPath) const override { return children.value(keyPath); }

    QStringList valueNames(const QString &keyPath) const override
    {
        return values.value(keyPath).keys();
    }

    QString value(const QString &keyPath, const QString &valueName) const override
    {
        return values.value(keyPath).value(valueName);
    }
};

/** @brief Создаёт каталог внутри песочницы и возвращает его путь. */
QString makeDirectory(const QString &root, const QString &relativePath)
{
    const QString path = QDir(root).filePath(relativePath);
    QDir().mkpath(path);
    return path;
}

/** @brief Создаёт пустой файл внутри песочницы и возвращает его путь. */
QString makeFile(const QString &root, const QString &relativePath)
{
    const QString path = QDir(root).filePath(relativePath);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "cannot create test file" << path << file.errorString();
        return {};
    }
    file.write("x", 1);
    return path;
}

} // namespace

/** @brief Проверяет, какие остатки Windows-сканер находит и как их оценивает. */
class LeftoverScannerTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    /** @brief Файлы, ярлыки, временные файлы и задания планировщика. */
    void scan_fileSystem_findsProgramLeftovers();

    /** @brief Запись Uninstall, ветки Software, службы, автозапуск, ассоциации и брандмауэр. */
    void scan_registry_findsProgramLeftovers();

    /** @brief Посторонние и защищённые расположения в результат не попадают. */
    void scan_skipsUnrelatedAndProtectedLocations();

    /** @brief Прогресс сообщает о каждом источнике, отмена прекращает работу. */
    void scan_reportsProgressAndStopsOnCancel();

    /** @brief Краткий вызов без прогресса даёт тот же результат. */
    void scan_plainOverloadMatchesDetailed();

    /** @brief Настоящее чтение реестра работает в тестовой ветке проекта. */
    void registryReader_readsTestBranch();

private:
    std::unique_ptr<QTemporaryDir> m_sandbox; /**< Песочница файловой системы. */
    InstalledProgram m_program;               /**< Проверяемая программа. */
    LeftoverScanSettings m_settings;          /**< Источники для сканера. */
    FakeRegistryReader *m_registry = nullptr; /**< Подставной реестр, во владении сканера. */
    std::unique_ptr<WindowsLeftoverScanner> m_scanner; /**< Проверяемый сканер. */
};

void LeftoverScannerTest::init()
{
    m_sandbox.reset(new QTemporaryDir);
    QVERIFY(m_sandbox->isValid());

    const QString root = m_sandbox->path();
    const QString programRoot = QDir(root).filePath(QStringLiteral("Program Files"));
    makeDirectory(root, QStringLiteral("Program Files/Vendor App"));
    makeFile(root, QStringLiteral("Program Files/Vendor App/app.exe"));
    makeDirectory(root, QStringLiteral("Program Files/Vendor/Vendor App"));
    makeFile(root, QStringLiteral("Program Files/Vendor/Vendor App/app.exe"));
    makeDirectory(root, QStringLiteral("Program Files/Other Tool"));
    makeDirectory(root, QStringLiteral("Program Files/WindowsApps"));

    const QString desktopShortcut = QDir(root).filePath(QStringLiteral("Desktop/Vendor App.url"));
    makeFile(root, QStringLiteral("Desktop/Vendor App.url"));
    makeFile(root, QStringLiteral("Desktop/Other.url"));
    makeFile(root, QStringLiteral("Start Menu/Vendor App.url"));
    makeFile(root, QStringLiteral("Start Menu/Sub/Other.url"));
    QVERIFY(QFileInfo::exists(desktopShortcut));

    makeDirectory(root, QStringLiteral("Temp/Vendor App"));
    makeFile(root, QStringLiteral("Temp/Vendor App/cache.tmp"));
    makeDirectory(root, QStringLiteral("Temp/Other"));

    makeFile(root, QStringLiteral("Tasks/Vendor App"));
    makeFile(root, QStringLiteral("Tasks/Other Task"));

    m_program.name = QStringLiteral("Vendor App");
    m_program.publisher = QStringLiteral("Vendor");
    m_program.installLocation = QDir(programRoot).filePath(QStringLiteral("Vendor App"));
    m_program.registryPath = QStringLiteral("HKCU\\Software\\Vendor\\App");
    m_program.identifier = QStringLiteral("{11111111-1111-1111-1111-111111111111}");

    auto registry = std::make_unique<FakeRegistryReader>();
    m_registry = registry.get();

    m_registry->children[QStringLiteral("HKCU\\Software")] = {
        QStringLiteral("HKCU\\Software\\Vendor"),
        QStringLiteral("HKCU\\Software\\Other"),
        QStringLiteral("HKCU\\Software\\Microsoft"),
    };
    m_registry->children[QStringLiteral("HKCU\\Software\\Vendor")] = {
        QStringLiteral("HKCU\\Software\\Vendor\\App"),
    };
    m_registry
        ->values[QStringLiteral("HKCU\\Software\\Vendor\\App")][QStringLiteral("DisplayName")] =
        QStringLiteral("Vendor App");

    const QString servicesRoot = QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services");
    m_registry->children[servicesRoot] = {
        servicesRoot + QStringLiteral("\\VendorService"),
        servicesRoot + QStringLiteral("\\OtherService"),
    };
    m_registry
        ->values[servicesRoot + QStringLiteral("\\VendorService")][QStringLiteral("DisplayName")] =
        QStringLiteral("Vendor App Service");
    m_registry
        ->values[servicesRoot + QStringLiteral("\\VendorService")][QStringLiteral("ImagePath")] =
        QStringLiteral("\"%1\"").arg(
            QDir(programRoot).filePath(QStringLiteral("Vendor App/service.exe")));
    m_registry
        ->values[servicesRoot + QStringLiteral("\\OtherService")][QStringLiteral("DisplayName")] =
        QStringLiteral("Other Service");
    m_registry
        ->values[servicesRoot + QStringLiteral("\\OtherService")][QStringLiteral("ImagePath")] =
        QStringLiteral("C:\\Other\\service.exe");

    const QString startupRoot =
        QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
    m_registry->values[startupRoot][QStringLiteral("Vendor App")] =
        QStringLiteral("\"%1\" --hidden")
            .arg(QDir(programRoot).filePath(QStringLiteral("Vendor App/app.exe")));
    m_registry->values[startupRoot][QStringLiteral("Other")] = QStringLiteral("C:\\Other\\app.exe");

    const QString classesRoot = QStringLiteral("HKLM\\SOFTWARE\\Classes");
    m_registry->children[classesRoot] = {
        classesRoot + QStringLiteral("\\Vendor.App"),
        classesRoot + QStringLiteral("\\Other.ProgId"),
        classesRoot + QStringLiteral("\\CLSID"),
        classesRoot + QStringLiteral("\\Applications"),
    };
    m_registry->children[classesRoot + QStringLiteral("\\CLSID")] = {
        classesRoot + QStringLiteral("\\CLSID\\{11111111-1111-1111-1111-111111111111}"),
    };
    m_registry->children[classesRoot + QStringLiteral("\\Applications")] = {
        classesRoot + QStringLiteral("\\Applications\\vendor app.exe"),
    };

    const QString firewallRoot =
        QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                       "FirewallPolicy\\FirewallRules");
    m_registry->values[firewallRoot][QStringLiteral("Vendor App")] =
        QStringLiteral("v2.30|Action=Allow|App=%1|Name=Vendor App")
            .arg(QDir(programRoot).filePath(QStringLiteral("Vendor App/app.exe")));
    m_registry->values[firewallRoot][QStringLiteral("Other")] =
        QStringLiteral("v2.30|Action=Allow|App=C:\\Other\\app.exe|Name=Other");

    m_settings.programRoots = {programRoot};
    m_settings.shortcutRoots = {QDir(root).filePath(QStringLiteral("Desktop")),
                                QDir(root).filePath(QStringLiteral("Start Menu"))};
    m_settings.tempRoots = {QDir(root).filePath(QStringLiteral("Temp"))};
    m_settings.taskRoots = {QDir(root).filePath(QStringLiteral("Tasks"))};
    m_settings.registryRoots = {QStringLiteral("HKCU\\Software")};
    m_settings.servicesRoot = servicesRoot;
    m_settings.startupRoots = {startupRoot};
    m_settings.classesRoot = classesRoot;
    m_settings.firewallRulesRoot = firewallRoot;

    m_scanner = std::make_unique<WindowsLeftoverScanner>(m_settings, std::move(registry));
}

void LeftoverScannerTest::cleanup()
{
    QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software\\ElectroCleanTest"),
                       QSettings::NativeFormat);
    settings.remove(QStringLiteral("Reader"));
    settings.sync();
}

void LeftoverScannerTest::scan_fileSystem_findsProgramLeftovers()
{
    const QString root = m_sandbox->path();
    const QList<Leftover> leftovers = m_scanner->scan(m_program);

    QHash<QString, MatchConfidence> found;
    for (const Leftover &leftover : leftovers)
        found.insert(leftover.path, leftover.confidence);

    QCOMPARE(found.value(QDir(root).filePath(QStringLiteral("Program Files/Vendor App"))),
             MatchConfidence::High);
    QCOMPARE(found.value(QDir(root).filePath(QStringLiteral("Program Files/Vendor"))),
             MatchConfidence::Low);
    QCOMPARE(found.value(QDir(root).filePath(QStringLiteral("Program Files/Vendor/Vendor App"))),
             MatchConfidence::Medium);
    QCOMPARE(found.value(QDir(root).filePath(QStringLiteral("Desktop/Vendor App.url"))),
             MatchConfidence::Medium);
    QCOMPARE(found.value(QDir(root).filePath(QStringLiteral("Start Menu/Vendor App.url"))),
             MatchConfidence::Medium);
    QCOMPARE(found.value(QDir(root).filePath(QStringLiteral("Temp/Vendor App"))),
             MatchConfidence::Medium);
    QCOMPARE(found.value(QDir(root).filePath(QStringLiteral("Tasks/Vendor App"))),
             MatchConfidence::Medium);

    QVERIFY(!found.contains(QDir(root).filePath(QStringLiteral("Program Files/Other Tool"))));
    QVERIFY(!found.contains(QDir(root).filePath(QStringLiteral("Desktop/Other.url"))));
    QVERIFY(!found.contains(QDir(root).filePath(QStringLiteral("Temp/Other"))));
    QVERIFY(!found.contains(QDir(root).filePath(QStringLiteral("Tasks/Other Task"))));
}

void LeftoverScannerTest::scan_registry_findsProgramLeftovers()
{
    const QList<Leftover> leftovers = m_scanner->scan(m_program);

    QHash<QString, MatchConfidence> found;
    for (const Leftover &leftover : leftovers)
        found.insert(leftover.path, leftover.confidence);

    QCOMPARE(found.value(QStringLiteral("HKCU\\Software\\Vendor")), MatchConfidence::Low);
    QCOMPARE(found.value(QStringLiteral("HKCU\\Software\\Vendor\\App")), MatchConfidence::High);
    QCOMPARE(
        found.value(QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\VendorService")),
        MatchConfidence::High);
    QCOMPARE(found.value(QStringLiteral(
                 "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\Vendor App")),
             MatchConfidence::High);
    QCOMPARE(found.value(QStringLiteral("HKLM\\SOFTWARE\\Classes\\Vendor.App")),
             MatchConfidence::Medium);
    QCOMPARE(found.value(QStringLiteral("HKLM\\SOFTWARE\\Classes\\Applications\\vendor app.exe")),
             MatchConfidence::Medium);
    QCOMPARE(found.value(QStringLiteral("HKLM\\SOFTWARE\\Classes\\CLSID\\"
                                        "{11111111-1111-1111-1111-111111111111}")),
             MatchConfidence::High);
    QCOMPARE(found.value(QStringLiteral(
                 "HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                 "FirewallPolicy\\FirewallRules\\Vendor App")),
             MatchConfidence::High);

    QVERIFY(!found.contains(QStringLiteral("HKCU\\Software\\Other")));
    QVERIFY(!found.contains(QStringLiteral("HKCU\\Software\\Microsoft")));
    QVERIFY(
        !found.contains(QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\OtherService")));
    QVERIFY(!found.contains(
        QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\Other")));
    QVERIFY(!found.contains(QStringLiteral("HKLM\\SOFTWARE\\Classes\\Other.ProgId")));
    QVERIFY(!found.contains(
        QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                       "FirewallPolicy\\FirewallRules\\Other")));

    bool foundStartupValue = false;
    bool foundFirewallValue = false;
    for (const Leftover &leftover : leftovers) {
        if (leftover.path ==
            QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\Vendor App")) {
            QCOMPARE(leftover.registryValueName, QStringLiteral("Vendor App"));
            foundStartupValue = true;
        }
        if (leftover.path ==
            QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                           "FirewallPolicy\\FirewallRules\\Vendor App")) {
            QCOMPARE(leftover.registryValueName, QStringLiteral("Vendor App"));
            foundFirewallValue = true;
        }
    }
    QVERIFY(foundStartupValue);
    QVERIFY(foundFirewallValue);
}

void LeftoverScannerTest::scan_skipsUnrelatedAndProtectedLocations()
{
    const QString root = m_sandbox->path();
    const QList<Leftover> leftovers = m_scanner->scan(m_program);

    QStringList paths;
    for (const Leftover &leftover : leftovers) {
        paths.append(leftover.path);
        QVERIFY2(!electroclean::ProtectedLocations::isProtected(leftover.path),
                 qPrintable(leftover.path));
        QVERIFY(!leftover.reason.isEmpty());
    }

    QVERIFY(!paths.contains(QDir(root).filePath(QStringLiteral("Program Files/WindowsApps"))));
    QVERIFY(!paths.contains(QStringLiteral("HKCU\\Software\\Microsoft")));
}

void LeftoverScannerTest::scan_reportsProgressAndStopsOnCancel()
{
    QStringList sources;
    int lastCompleted = -1;
    int reportedTotal = -1;
    std::atomic_bool neverCancelled = false;
    m_scanner->scan(m_program, neverCancelled,
                    [&](const QString &source, int completed, int total) {
                        sources.append(source);
                        lastCompleted = completed;
                        reportedTotal = total;
                    });
    QVERIFY(sources.size() >= 5);
    QCOMPARE(lastCompleted, sources.size() - 1);
    QVERIFY(reportedTotal >= sources.size());

    std::atomic_bool cancelled = false;
    int progressCalls = 0;
    const QList<Leftover> interrupted =
        m_scanner->scan(m_program, cancelled, [&](const QString &, int, int) {
            ++progressCalls;
            cancelled = true;
        });
    QVERIFY(interrupted.isEmpty());
    QCOMPARE(progressCalls, 1);
}

void LeftoverScannerTest::scan_plainOverloadMatchesDetailed()
{
    const QList<Leftover> plain = m_scanner->scan(m_program);
    std::atomic_bool cancelled = false;
    const QList<Leftover> detailed = m_scanner->scan(m_program, cancelled, {});

    QCOMPARE(plain.size(), detailed.size());
    QHash<QString, MatchConfidence> plainMap;
    for (const Leftover &leftover : plain)
        plainMap.insert(leftover.path, leftover.confidence);
    for (const Leftover &leftover : detailed)
        QCOMPARE(plainMap.value(leftover.path), leftover.confidence);
}

void LeftoverScannerTest::registryReader_readsTestBranch()
{
    const QString nativeRoot =
        QStringLiteral("HKEY_CURRENT_USER\\Software\\ElectroCleanTest\\Reader");
    QSettings writer(nativeRoot, QSettings::NativeFormat);
    writer.setValue(QStringLiteral("Value"), QStringLiteral("data"));
    writer.beginGroup(QStringLiteral("Child"));
    writer.setValue(QStringLiteral("Name"), QStringLiteral("Vendor App"));
    writer.endGroup();
    writer.sync();
    QCOMPARE(writer.status(), QSettings::NoError);

    const QString shortRoot = QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Reader");
    electroclean::QSettingsRegistryReader reader;
    QVERIFY(reader.keyExists(shortRoot));
    QVERIFY(reader.childKeys(shortRoot).contains(shortRoot + QStringLiteral("\\Child")));
    QCOMPARE(reader.valueNames(shortRoot), QStringList{QStringLiteral("Value")});
    QCOMPARE(reader.value(shortRoot, QStringLiteral("Value")), QStringLiteral("data"));
    QCOMPARE(reader.value(shortRoot + QStringLiteral("\\Child"), QStringLiteral("Name")),
             QStringLiteral("Vendor App"));
    QVERIFY(!reader.keyExists(shortRoot + QStringLiteral("\\Missing")));
}

QTEST_GUILESS_MAIN(LeftoverScannerTest)
#include "tst_leftoverscanner.moc"
