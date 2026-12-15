// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_windowsbackend.cpp
 * @brief Тесты Windows без обращения к установленным программам и редактору реестра.
 */

#include "registrysoftwarecatalog.h"
#include "windowsbackend.h"

#include <QBuffer>
#include <QDataStream>
#include <QFile>
#include <QImage>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

namespace electroclean {

/** @brief Проверяет границы между данными реестра и системными операциями. */
class WindowsBackendTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Некорректный путь не дойдёт до запуска редактора. */
    void programKey_onlyImmediateChildren()
    {
        const QString root = QStringLiteral(
            "HKEY_LOCAL_"
            "MACHINE\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall");
        QVERIFY(RegistrySoftwareCatalog::isProgramKey(root + QStringLiteral("\\Example")));
        QVERIFY(!RegistrySoftwareCatalog::isProgramKey(root));
        QVERIFY(!RegistrySoftwareCatalog::isProgramKey(root + QStringLiteral("\\")));
        QVERIFY(!RegistrySoftwareCatalog::isProgramKey(root + QStringLiteral("\\App\\Other")));
        QVERIFY(!RegistrySoftwareCatalog::isProgramKey(root + QStringLiteral("\\App/Other")));
        QVERIFY(!RegistrySoftwareCatalog::isProgramKey(root + QStringLiteral("\\App\0Other")));
        QVERIFY(!WindowsBackend().openRegistryKey(QStringLiteral("HKEY_LOCAL_MACHINE\\SYSTEM")));
    }

    /** @brief Отмена операции отбрасывает сведения о прежней ошибке. */
    void cancelled_doesNotReadSystem()
    {
        QString warning = QStringLiteral("old");
        QVERIFY(WindowsBackend().loadPrograms(std::atomic_bool{true}, warning).isEmpty());
        QVERIFY(warning.isEmpty());
    }

    /** @brief Загружается только содержимое выбранной ветки; имена ключей не теряются. */
    void programsInHive_readsOnlyNamedPrograms()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QSettings hive(directory.filePath(QStringLiteral("registry.ini")), QSettings::IniFormat);
        hive.setValue(QStringLiteral("Other/DisplayName"), QStringLiteral("Вне ветки"));
        hive.beginGroup(QStringLiteral("Uninstall"));
        hive.setValue(QStringLiteral("Ignore/Publisher"), QStringLiteral("Example"));
        hive.setValue(QStringLiteral("Editor/DisplayName"), QStringLiteral("Редактор"));
        hive.setValue(QStringLiteral("Editor/EstimatedSize"), 13);
        hive.setValue(QStringLiteral("Editor/UninstallString"), QStringLiteral("uninstall.exe"));
        hive.setValue(QStringLiteral("Runtime/DisplayName"), QStringLiteral("Среда"));
        hive.setValue(QStringLiteral("Runtime/SystemComponent"), 1);
        const QString root = QStringLiteral(
            "HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall");
        std::atomic_bool cancelled{true};
        QVERIFY(
            RegistrySoftwareCatalog::programsInHive(hive, root, QStringLiteral("x86"), cancelled)
                .isEmpty());
        cancelled = false;
        const auto programs =
            RegistrySoftwareCatalog::programsInHive(hive, root, QStringLiteral("x86"), cancelled);
        QCOMPARE(hive.group(), QStringLiteral("Uninstall"));
        QCOMPARE(programs.size(), 2);
        QVERIFY(!RegistrySoftwareCatalog::matchesProgram(InstalledProgram{}));
        const auto editorRecord = programs.first();
        hive.beginGroup(QStringLiteral("Editor"));
        QVERIFY(RegistrySoftwareCatalog::matchesRecord(editorRecord, hive));
        hive.setValue(QStringLiteral("DisplayName"), QStringLiteral("Новая установка"));
        QVERIFY(!RegistrySoftwareCatalog::matchesRecord(editorRecord, hive));
        hive.setValue(QStringLiteral("DisplayName"), QStringLiteral("Редактор"));
        hive.endGroup();
        for (const auto &program : programs) {
            QCOMPARE(program.architecture, QStringLiteral("x86"));
            QVERIFY(RegistrySoftwareCatalog::isProgramKey(program.registryPath));
            if (program.identifier == QStringLiteral("Editor")) {
                QCOMPARE(program.registryPath, QString(root + QStringLiteral("\\Editor")));
                QCOMPARE(program.group, ProgramGroup::Applications);
                QCOMPARE(program.sizeBytes, 13 * 1024);
            } else {
                QCOMPARE(program.identifier, QStringLiteral("Runtime"));
                QCOMPARE(program.registryPath, QString(root + QStringLiteral("\\Runtime")));
                QCOMPARE(program.group, ProgramGroup::Hidden);
                QVERIFY(program.isSystemComponent);
            }
        }
        hive.endGroup();
    }

    /** @brief Для известного значка ICO проверяется извлечение из контейнера через Win32. */
    void readIcon_extractsFirstResource()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage icon(32, 32, QImage::Format_ARGB32);
        icon.fill(Qt::magenta);
        QBuffer png;
        QVERIFY(png.open(QIODevice::WriteOnly));
        QVERIFY(icon.save(&png, "PNG"));
        const auto path = directory.filePath(QStringLiteral("icon.ico"));
        QFile container(path);
        QVERIFY(container.open(QIODevice::WriteOnly));
        QDataStream header(&container);
        header.setByteOrder(QDataStream::LittleEndian);
        /** ICONDIR и один ICONDIRENTRY: изображение PNG начинается на смещении 22. */
        header << quint16(0) << quint16(1) << quint16(1);
        header << quint8(32) << quint8(32) << quint8(0) << quint8(0);
        header << quint16(1) << quint16(32) << static_cast<quint32>(png.size()) << quint32(22);
        QCOMPARE(container.write(png.data()), png.size());
        container.close();
        const auto result = readWindowsIcon(QStringLiteral("\"%1\",0").arg(path));
        QVERIFY(!result.isNull());
        QCOMPARE(result.pixelColor(result.width() / 2, result.height() / 2), QColor(Qt::magenta));
    }

    /** @brief Индекс в кавычках, неверные пути и файлы неизвестных форматов. */
    void readIcon_localFileAndInvalidPaths()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath(QStringLiteral("test, image.png"));
        QImage icon(64, 64, QImage::Format_RGB32);
        icon.fill(Qt::green);
        QVERIFY(icon.save(path));
        const auto image = readWindowsIcon(QStringLiteral("\"%1\",0").arg(path));
        QCOMPARE(image.size(), QSize(32, 32));
        QCOMPARE(image.pixelColor(0, 0), QColor(Qt::green));
        QCOMPARE(readWindowsIcon(path).pixelColor(0, 0), QColor(Qt::green));
        QVERIFY(readWindowsIcon(QString()).isNull());
        QVERIFY(readWindowsIcon(path + QChar(QChar::Null)).isNull());
        QVERIFY(readWindowsIcon(QStringLiteral("relative.exe")).isNull());
        QVERIFY(readWindowsIcon(QStringLiteral("\\\\server\\share\\file.ico")).isNull());
        QVERIFY(readWindowsIcon(directory.filePath(QStringLiteral("missing.exe"))).isNull());
        const auto textPath = directory.filePath(QStringLiteral("icon.txt"));
        QVERIFY(QFile::copy(path, textPath));
        QVERIFY(readWindowsIcon(textPath).isNull());
        QFile brokenIcon(directory.filePath(QStringLiteral("broken.ico")));
        QVERIFY(brokenIcon.open(QIODevice::WriteOnly));
        brokenIcon.close();
        QVERIFY(readWindowsIcon(brokenIcon.fileName()).isNull());
    }
};

} // namespace electroclean

QTEST_GUILESS_MAIN(electroclean::WindowsBackendTest)
#include "tst_windowsbackend.moc"
