// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_windowsbackend.cpp
 * @brief Тесты Windows без обращения к установленным программам и редактору реестра.
 */

#include "registrysoftwarecatalog.h"
#include "windowsbackend.h"

#include <QImage>
#include <QTemporaryDir>
#include <QtTest>

namespace electroclean {

/** @brief Проверяет границы между данными реестра и системными операциями. */
class WindowsBackendTest : public QObject
{
    Q_OBJECT

private slots:
    void programKey_onlyImmediateChildren()
    {
        const QString root = QStringLiteral(
            "HKEY_LOCAL_"
            "MACHINE\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall");
        QVERIFY(RegistrySoftwareCatalog::isProgramKey(root + QStringLiteral("\\Example")));
        QVERIFY(!RegistrySoftwareCatalog::isProgramKey(root));
        QVERIFY(!RegistrySoftwareCatalog::isProgramKey(root + QStringLiteral("\\")));
        QVERIFY(!RegistrySoftwareCatalog::isProgramKey(root + QStringLiteral("\\App\\Other")));
        QVERIFY(!WindowsBackend().openRegistryKey(QStringLiteral("HKEY_LOCAL_MACHINE\\SYSTEM")));
    }

    void cancelled_doesNotReadSystem()
    {
        QString warning = QStringLiteral("old");
        QVERIFY(WindowsBackend().loadPrograms(std::atomic_bool{true}, warning).isEmpty());
        QVERIFY(warning.isEmpty());
    }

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
        QVERIFY(readWindowsIcon(QStringLiteral("relative.exe")).isNull());
        QVERIFY(readWindowsIcon(QStringLiteral("\\\\server\\share\\file.ico")).isNull());
        QVERIFY(readWindowsIcon(directory.filePath(QStringLiteral("missing.exe"))).isNull());
    }
};

} // namespace electroclean

QTEST_GUILESS_MAIN(electroclean::WindowsBackendTest)
#include "tst_windowsbackend.moc"
