// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file leftoverscanner.cpp
 * @brief Поиск остатков удалённой программы в Windows.
 */

#include "leftoverscanner.h"

#include "leftovermatcher.h"
#include "protectedlocations.h"
#include "registrypaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>
#include <qt_windows.h>

#include <atomic>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

namespace electroclean {

namespace {

/** @brief Функция, принимающая очередной кандидат в остатки. */
using ConsiderFunction = std::function<bool(const QString &)>;

struct CloseRegistryKey
{
    void operator()(HKEY key) const { RegCloseKey(key); }
};
using RegistryKey = std::unique_ptr<std::remove_pointer_t<HKEY>, CloseRegistryKey>;

RegistryKey openReadOnlyKey(const QString &keyPath)
{
    QString path = nativeRegistryPath(keyPath);
    if (path.contains(QChar::Null))
        return {};
    if (path.startsWith(u'\\'))
        path = nativeRegistryPath(path.mid(1));
    const auto separator = path.indexOf(u'\\');
    const QString hive = separator < 0 ? path : path.left(separator);
    const QString subkey = separator < 0 ? QString{} : path.mid(separator + 1);
    const struct
    {
        QLatin1String name;
        HKEY handle;
    } roots[] = {{QLatin1String("HKEY_CURRENT_USER"), HKEY_CURRENT_USER},
                 {QLatin1String("HKEY_LOCAL_MACHINE"), HKEY_LOCAL_MACHINE},
                 {QLatin1String("HKEY_CLASSES_ROOT"), HKEY_CLASSES_ROOT},
                 {QLatin1String("HKEY_USERS"), HKEY_USERS},
                 {QLatin1String("HKEY_CURRENT_CONFIG"), HKEY_CURRENT_CONFIG}};
    for (const auto &root : roots) {
        if (hive.compare(root.name, Qt::CaseInsensitive) != 0)
            continue;
        HKEY key = nullptr;
        // В отличие от QSettings::NativeFormat, RegOpenKeyExW не создаёт ключ при проверке.
        if (RegOpenKeyExW(root.handle, subkey.toStdWString().c_str(), 0, KEY_READ, &key) ==
            ERROR_SUCCESS)
            return RegistryKey(key);
        break;
    }
    return {};
}

enum class RegistryNameKind
{
    Subkey,
    Value
};

QStringList registryNames(HKEY key, RegistryNameKind kind)
{
    const bool subkeys = kind == RegistryNameKind::Subkey;
    // Максимальные длины имени подраздела и значения, плюс завершающий ноль.
    std::wstring name(subkeys ? 256 : 16384, L'\0');
    QStringList names;
    for (DWORD index = 0;; ++index) {
        DWORD length = static_cast<DWORD>(name.size());
        const auto status = subkeys ? RegEnumKeyExW(key, index, name.data(), &length, nullptr,
                                                    nullptr, nullptr, nullptr)
                                    : RegEnumValueW(key, index, name.data(), &length, nullptr,
                                                    nullptr, nullptr, nullptr);
        if (status != ERROR_SUCCESS)
            break;
        names.append(QString::fromWCharArray(name.data(), length));
    }
    return names;
}

bool isUnambiguousRegistryName(const QString &name)
{
    // Пути остатков состоят из компонентов, разделённых '\\', и нормализуются перед очисткой.
    return !name.isEmpty() && name == name.trimmed() && name != QLatin1String(".") &&
           name != QLatin1String("..") && !name.contains(u'\\') && !name.contains(u'/');
}

bool isRemovableRegistryValueName(const QString &name)
{
    // QSettings в слое карантина воспринимает имя Default как значение без имени.
    return isUnambiguousRegistryName(name) &&
           name.compare(QLatin1String("Default"), Qt::CaseInsensitive) != 0;
}

/**
 * @brief Добавляет путь в список, если он не пуст и ещё не встречался.
 * @param[in,out] list Список путей.
 * @param[in] path Добавляемый путь.
 */
void appendUnique(QStringList &list, const QString &path)
{
    const QString trimmed = path.trimmed();
    if (!trimmed.isEmpty() && !list.contains(trimmed, Qt::CaseInsensitive))
        list.append(trimmed);
}

/**
 * @brief Соединяет путь ключа реестра с подразделом.
 * @param[in] parent Родительский ключ.
 * @param[in] child Имя или путь подраздела.
 * @return Полный путь без удвоенных разделителей.
 */
QString joinRegistryPath(const QString &parent, const QString &child)
{
    if (parent.isEmpty())
        return child;
    if (child.isEmpty())
        return parent;

    QString result = parent;
    while (result.endsWith(QLatin1Char('\\')))
        result.chop(1);
    return result + QLatin1Char('\\') + child;
}

/**
 * @brief Приводит расположение к ключу для отсева повторов.
 * @param[in] location Путь или ключ реестра.
 * @return Ключ без учёта регистра и различий разделителей.
 */
QString dedupKey(const QString &location)
{
    QString key = location.trimmed().toLower();
    key.replace(QLatin1Char('/'), QLatin1Char('\\'));
    while (key.endsWith(QLatin1Char('\\')))
        key.chop(1);
    return key;
}

/**
 * @brief Извлекает из командной строки путь к исполняемому файлу.
 * @param[in] command Командная строка из реестра.
 * @return Путь без кавычек и аргументов; пустая строка для пустой команды.
 */
QString commandTarget(const QString &command)
{
    QString text = command.trimmed();
    if (text.startsWith(QLatin1Char('"'))) {
        const qsizetype closingQuote = text.indexOf(QLatin1Char('"'), 1);
        if (closingQuote > 1)
            text = text.mid(1, closingQuote - 1);
    } else {
        for (qsizetype index = 0; index < text.size(); ++index) {
            if (text.at(index).isSpace()) {
                text.truncate(index);
                break;
            }
        }
    }

    // Службы иногда хранят путь в нативном виде \??\C:\...
    if (text.startsWith(QLatin1String("\\??\\")))
        text.remove(0, 4);
    return text.trimmed();
}

/**
 * @brief Достаёт путь приложения из строки правила брандмауэра.
 * @param[in] rule Значение правила в формате «поле=значение|...».
 * @return Путь приложения либо пустая строка, если правило без приложения.
 */
QString firewallApplicationPath(const QString &rule)
{
    const QStringList fields = rule.split(QLatin1Char('|'));
    for (const QString &field : fields) {
        if (field.startsWith(QLatin1String("App="), Qt::CaseInsensitive))
            return field.mid(4).trimmed();
    }
    return {};
}

/**
 * @brief Проверяет, что запись — ярлык.
 * @param[in] entry Сведения о файле.
 * @return true для файлов .lnk и .url.
 */
bool isShortcutFile(const QFileInfo &entry)
{
    if (!entry.isFile())
        return false;
    const QString suffix = entry.suffix().toLower();
    return suffix == QLatin1String("lnk") || suffix == QLatin1String("url");
}

/**
 * @brief Переводит текст, который увидит пользователь.
 * @param[in] text Исходная строка на русском.
 * @return Переведённая строка.
 */
QString scannerText(const char *text)
{
    return QCoreApplication::translate("WindowsLeftoverScanner", text);
}

/**
 * @brief Обходит каталог на ограниченную глубину.
 *
 * Для каталогов программ обход углубляется только в подкаталоги, которые
 * оказались связаны с программой: так большой Program Files не перебирается
 * целиком. Для ярлыков каталоги обходятся всегда, потому что ярлык может лежать
 * в любой вложенной папке меню «Пуск».
 * @param[in] root Каталог обхода.
 * @param[in] remainingDepth Сколько уровней осталось обойти.
 * @param[in] onlyShortcuts Учитывать только ярлыки.
 * @param[in] descendUnrelated Заходить в каталоги без признаков программы.
 * @param[in] cancelled Запрос отмены.
 * @param[in] consider Приёмник кандидатов; возвращает признак связи с программой.
 */
void scanDirectoryTree(const QString &root, int remainingDepth, bool onlyShortcuts,
                       bool descendUnrelated, const std::atomic_bool &cancelled,
                       const ConsiderFunction &consider)
{
    if (remainingDepth <= 0)
        return;

    QDir directory(root);
    if (!directory.exists())
        return;

    const QFileInfoList entries = directory.entryInfoList(
        QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
        QDir::DirsFirst | QDir::Name);
    for (const QFileInfo &entry : entries) {
        if (cancelled.load(std::memory_order_relaxed))
            return;

        const QString path = entry.absoluteFilePath();
        if (onlyShortcuts) {
            if (entry.isDir()) {
                scanDirectoryTree(path, remainingDepth - 1, true, true, cancelled, consider);
            } else if (isShortcutFile(entry)) {
                consider(path);
            }
            continue;
        }

        const bool related = consider(path);
        if (entry.isDir() && remainingDepth > 1 && (descendUnrelated || related))
            scanDirectoryTree(path, remainingDepth - 1, false, descendUnrelated, cancelled,
                              consider);
    }
}

/**
 * @brief Обходит ветку SOFTWARE на два уровня.
 *
 * Спускаемся только в подраздел с признаками программы: например, издатель
 * совпал, а внутри лежит ключ с её названием. Ветки Microsoft и Classes при этом
 * не перебираются.
 * @param[in] root Корневая ветка.
 * @param[in] registry Чтение реестра.
 * @param[in] cancelled Запрос отмены.
 * @param[in] consider Приёмник кандидатов.
 */
void scanRegistryRoot(const QString &root, const IRegistryReader &registry,
                      const std::atomic_bool &cancelled, const ConsiderFunction &consider)
{
    for (const QString &child : registry.childKeys(root)) {
        if (cancelled.load(std::memory_order_relaxed))
            return;
        if (!consider(child))
            continue;

        for (const QString &grandchild : registry.childKeys(child)) {
            if (cancelled.load(std::memory_order_relaxed))
                return;
            consider(grandchild);
        }
    }
}

/** @brief Один источник обхода с подписью для прогресса. */
struct ScanTask
{
    QString source;            /**< Что сейчас обрабатывается. */
    std::function<void()> run; /**< Сам обход. */
};

} // namespace

LeftoverScanSettings LeftoverScanSettings::current()
{
    LeftoverScanSettings settings;

    const auto addEnvironment = [&settings](const char *variable) {
        appendUnique(settings.programRoots, qEnvironmentVariable(variable));
    };
    addEnvironment("ProgramFiles");
    addEnvironment("ProgramFiles(x86)");
    addEnvironment("ProgramW6432");
    addEnvironment("ProgramData");
    addEnvironment("APPDATA");
    addEnvironment("LOCALAPPDATA");

    const QString userProfile = qEnvironmentVariable("USERPROFILE");
    if (!userProfile.isEmpty())
        appendUnique(settings.programRoots,
                     QDir(userProfile).filePath(QStringLiteral("AppData/LocalLow")));

    const QString programData = qEnvironmentVariable("ProgramData");
    if (!programData.isEmpty()) {
        appendUnique(
            settings.shortcutRoots,
            QDir(programData).filePath(QStringLiteral("Microsoft/Windows/Start Menu/Programs")));
    }
    const QString appData = qEnvironmentVariable("APPDATA");
    if (!appData.isEmpty()) {
        appendUnique(settings.shortcutRoots, QDir(appData).filePath(QStringLiteral(
                                                 "Microsoft/Windows/Start Menu/Programs")));
    }
    appendUnique(settings.shortcutRoots,
                 QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation));
    appendUnique(settings.shortcutRoots,
                 QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
    const QString publicProfile = qEnvironmentVariable("PUBLIC");
    if (!publicProfile.isEmpty())
        appendUnique(settings.shortcutRoots,
                     QDir(publicProfile).filePath(QStringLiteral("Desktop")));

    appendUnique(settings.tempRoots, QDir::tempPath());

    const QString systemRoot = qEnvironmentVariable("SystemRoot");
    if (!systemRoot.isEmpty())
        appendUnique(settings.taskRoots,
                     QDir(systemRoot).filePath(QStringLiteral("System32/Tasks")));

    settings.registryRoots = {
        QStringLiteral("HKCU\\Software"),
        QStringLiteral("HKLM\\SOFTWARE"),
        QStringLiteral("HKLM\\SOFTWARE\\Wow6432Node"),
    };
    settings.servicesRoot = QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services");
    settings.startupRoots = {
        QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
        QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"),
        QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run"),
        QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce"),
    };
    settings.classesRoot = QStringLiteral("HKLM\\SOFTWARE\\Classes");
    settings.firewallRulesRoot =
        QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                       "FirewallPolicy\\FirewallRules");
    return settings;
}

bool WindowsRegistryReader::keyExists(const QString &keyPath) const
{
    return static_cast<bool>(openReadOnlyKey(keyPath));
}

QStringList WindowsRegistryReader::childKeys(const QString &keyPath) const
{
    const auto key = openReadOnlyKey(keyPath);
    if (!key)
        return {};
    QStringList result;
    const auto names = registryNames(key.get(), RegistryNameKind::Subkey);
    result.reserve(names.size());
    for (const QString &name : names) {
        if (isUnambiguousRegistryName(name))
            result.append(joinRegistryPath(keyPath, name));
    }
    return result;
}

QStringList WindowsRegistryReader::valueNames(const QString &keyPath) const
{
    const auto key = openReadOnlyKey(keyPath);
    return key ? registryNames(key.get(), RegistryNameKind::Value) : QStringList{};
}

QString WindowsRegistryReader::value(const QString &keyPath, const QString &valueName) const
{
    const auto key = openReadOnlyKey(keyPath);
    if (!key || valueName.contains(QChar::Null))
        return {};

    const auto name = valueName.toStdWString();
    // Сохраняем исходную строку REG_EXPAND_SZ; сканер не подставляет переменные окружения.
    constexpr DWORD flags = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND;
    constexpr DWORD maxBytes = 1024 * 1024;
    DWORD size = 0;
    if (RegGetValueW(key.get(), nullptr, name.c_str(), flags, nullptr, nullptr, &size) !=
            ERROR_SUCCESS ||
        size > maxBytes || size % sizeof(wchar_t) != 0)
        return {};
    std::wstring text(size / sizeof(wchar_t) + 1, L'\0');
    size = static_cast<DWORD>(text.size() * sizeof(wchar_t));
    if (RegGetValueW(key.get(), nullptr, name.c_str(), flags, nullptr, text.data(), &size) !=
        ERROR_SUCCESS)
        return {};
    return QString::fromWCharArray(text.c_str());
}

WindowsLeftoverScanner::WindowsLeftoverScanner(LeftoverScanSettings settings,
                                               std::unique_ptr<IRegistryReader> registry)
    : m_settings(std::move(settings)),
      m_registry(registry ? std::move(registry) : std::make_unique<WindowsRegistryReader>())
{
}

QList<Leftover> WindowsLeftoverScanner::scan(const InstalledProgram &program) const
{
    std::atomic_bool cancelled = false;
    return scan(program, cancelled, {});
}

QList<Leftover> WindowsLeftoverScanner::scan(const InstalledProgram &program,
                                             const std::atomic_bool &cancelled,
                                             const LeftoverScanProgress &progress) const
{
    QList<Leftover> leftovers;
    QSet<QString> seen;

    const auto add = [&](Leftover leftover) -> bool {
        if (cancelled.load(std::memory_order_relaxed))
            return false;

        const QString path = leftover.path.trimmed();
        if (path.isEmpty())
            return false;
        leftover.path = path;

        const QString key = dedupKey(path);
        if (seen.contains(key))
            return false;
        seen.insert(key);

        if (!leftover.isRelated)
            return false;
        if (ProtectedLocations::isProtected(path))
            return false;

        leftovers.append(leftover);
        return true;
    };
    const auto consider = [&](const QString &location) -> bool {
        return add(LeftoverMatcher::evaluate(program, location));
    };

    QList<ScanTask> tasks;
    const auto addTask = [&tasks](const QString &source, std::function<void()> run) {
        tasks.append(ScanTask{source, std::move(run)});
    };

    if (!program.installLocation.trimmed().isEmpty() &&
        QFileInfo::exists(program.installLocation)) {
        addTask(program.installLocation, [&] { consider(program.installLocation); });
    }

    for (const QString &root : m_settings.programRoots) {
        if (root.trimmed().isEmpty())
            continue;
        addTask(root, [&, root] { scanDirectoryTree(root, 2, false, false, cancelled, consider); });
    }

    for (const QString &root : m_settings.shortcutRoots) {
        if (root.trimmed().isEmpty())
            continue;
        addTask(root, [&, root] { scanDirectoryTree(root, 4, true, true, cancelled, consider); });
    }

    for (const QString &root : m_settings.tempRoots) {
        if (root.trimmed().isEmpty())
            continue;
        addTask(root, [&, root] { scanDirectoryTree(root, 1, false, false, cancelled, consider); });
    }

    for (const QString &root : m_settings.taskRoots) {
        if (root.trimmed().isEmpty())
            continue;
        addTask(root, [&, root] { scanDirectoryTree(root, 2, false, false, cancelled, consider); });
    }

    if (!program.registryPath.trimmed().isEmpty()) {
        addTask(program.registryPath, [&] {
            if (m_registry->keyExists(program.registryPath))
                consider(program.registryPath);
        });
    }

    for (const QString &root : m_settings.registryRoots) {
        if (root.trimmed().isEmpty())
            continue;
        addTask(root, [&, root] { scanRegistryRoot(root, *m_registry, cancelled, consider); });
    }

    if (!m_settings.servicesRoot.trimmed().isEmpty()) {
        addTask(m_settings.servicesRoot, [&] {
            for (const QString &serviceKey : m_registry->childKeys(m_settings.servicesRoot)) {
                if (cancelled.load(std::memory_order_relaxed))
                    return;

                const QString imagePath =
                    commandTarget(m_registry->value(serviceKey, QStringLiteral("ImagePath")));
                const QString displayName =
                    m_registry->value(serviceKey, QStringLiteral("DisplayName"));

                Leftover evidence;
                if (!imagePath.isEmpty())
                    evidence = LeftoverMatcher::evaluate(program, imagePath);
                if (!evidence.isRelated && !displayName.isEmpty())
                    evidence = LeftoverMatcher::evaluate(program, displayName);
                if (!evidence.isRelated)
                    continue;

                evidence.path = serviceKey;
                evidence.reason = scannerText("Служба указывает на программу.");
                add(evidence);
            }
        });
    }

    for (const QString &root : m_settings.startupRoots) {
        if (root.trimmed().isEmpty())
            continue;
        addTask(root, [&, root] {
            for (const QString &valueName : m_registry->valueNames(root)) {
                if (cancelled.load(std::memory_order_relaxed))
                    return;
                if (!isRemovableRegistryValueName(valueName))
                    continue;

                const QString command = m_registry->value(root, valueName);
                Leftover evidence = LeftoverMatcher::evaluate(program, commandTarget(command));
                if (!evidence.isRelated)
                    evidence = LeftoverMatcher::evaluate(program, command);
                if (!evidence.isRelated)
                    continue;

                evidence.path = joinRegistryPath(root, valueName);
                evidence.registryValueName = valueName;
                evidence.reason = scannerText("Запись автозапуска указывает на программу.");
                add(evidence);
            }
        });
    }

    if (!m_settings.classesRoot.trimmed().isEmpty()) {
        addTask(m_settings.classesRoot, [&] {
            const auto considerChildren = [&](const QString &container) {
                for (const QString &child : m_registry->childKeys(container)) {
                    if (cancelled.load(std::memory_order_relaxed))
                        return;
                    consider(child);
                }
            };
            considerChildren(m_settings.classesRoot);
            considerChildren(
                joinRegistryPath(m_settings.classesRoot, QStringLiteral("Applications")));
            considerChildren(joinRegistryPath(m_settings.classesRoot, QStringLiteral("CLSID")));
            considerChildren(joinRegistryPath(m_settings.classesRoot, QStringLiteral("Interface")));
            considerChildren(joinRegistryPath(m_settings.classesRoot, QStringLiteral("TypeLib")));
        });
    }

    if (!m_settings.firewallRulesRoot.trimmed().isEmpty()) {
        addTask(m_settings.firewallRulesRoot, [&] {
            for (const QString &valueName : m_registry->valueNames(m_settings.firewallRulesRoot)) {
                if (cancelled.load(std::memory_order_relaxed))
                    return;
                if (!isRemovableRegistryValueName(valueName))
                    continue;

                const QString rule = m_registry->value(m_settings.firewallRulesRoot, valueName);
                const QString applicationPath = firewallApplicationPath(rule);
                Leftover evidence = LeftoverMatcher::evaluate(program, applicationPath);
                if (!evidence.isRelated)
                    continue;

                evidence.path = joinRegistryPath(m_settings.firewallRulesRoot, valueName);
                evidence.registryValueName = valueName;
                evidence.reason = scannerText("Правило брандмауэра указывает на программу.");
                add(evidence);
            }
        });
    }

    const int total = static_cast<int>(tasks.size());
    int completed = 0;
    for (const ScanTask &task : tasks) {
        if (cancelled.load(std::memory_order_relaxed))
            break;
        if (progress)
            progress(task.source, completed, total);
        if (cancelled.load(std::memory_order_relaxed))
            break;

        task.run();
        ++completed;
    }

    return leftovers;
}

} // namespace electroclean
