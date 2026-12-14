// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_protectedlocations.cpp
 * @brief Проверка чёрного списка защищённых путей и ключей реестра.
 */

#include "protectedlocations.h"

#include <QDir>
#include <QtTest>

using electroclean::ProtectedLocations;

/** @brief Проверяет, что системные расположения не попадут под удаление. */
class ProtectedLocationsTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Каталоги Windows и данные Microsoft защищены на любом диске. */
    void isProtectedPath_windowsSystemLocation_returnsTrue_data();
    void isProtectedPath_windowsSystemLocation_returnsTrue();

    /** @brief Каталоги Linux, которые нельзя удалять, защищены и в подкаталогах. */
    void isProtectedPath_linuxSystemLocation_returnsTrue_data();
    void isProtectedPath_linuxSystemLocation_returnsTrue();

    /** @brief Папки сторонних программ и пользовательские данные удалять можно. */
    void isProtectedPath_applicationFolder_returnsFalse_data();
    void isProtectedPath_applicationFolder_returnsFalse();

    /** @brief Корни дисков, домашний каталог и стандартные папки защищены. */
    void isProtectedPath_rootOrHome_returnsTrue();

    /** @brief Пустой, относительный или нераспознанный путь считается защищённым. */
    void isProtectedPath_emptyOrRelative_returnsTrue();

    /** @brief Ветки Windows и контейнеры, которые нельзя удалять целиком. */
    void isProtectedRegistryKey_criticalKey_returnsTrue_data();
    void isProtectedRegistryKey_criticalKey_returnsTrue();

    /** @brief Ветки сторонних программ и тестовая ветка проекта разрешены. */
    void isProtectedRegistryKey_applicationKey_returnsFalse_data();
    void isProtectedRegistryKey_applicationKey_returnsFalse();

    /** @brief Запись Uninstall, значение Run и конкретный ключ Classes разрешены. */
    void isProtectedRegistryKey_uninstallRecordAndRunValue_returnsFalse_data();
    void isProtectedRegistryKey_uninstallRecordAndRunValue_returnsFalse();

    /** @brief Общая проверка выбирает правило по виду расположения. */
    void isProtected_byLocationKind_returnsExpected_data();
    void isProtected_byLocationKind_returnsExpected();

    /** @brief Распознавание ключей реестра не путает их с путями файловой системы. */
    void isRegistryKey_detectsHivePrefix_data();
    void isRegistryKey_detectsHivePrefix();
};

void ProtectedLocationsTest::isProtectedPath_windowsSystemLocation_returnsTrue_data()
{
    QTest::addColumn<QString>("path");

    QTest::newRow("windows") << QStringLiteral("C:\\Windows");
    QTest::newRow("system32") << QStringLiteral("C:\\Windows\\System32");
    QTest::newRow("driver") << QStringLiteral("C:\\Windows\\System32\\drivers\\nic.sys");
    QTest::newRow("winsxs") << QStringLiteral("C:\\Windows\\WinSxS\\amd64_package");
    QTest::newRow("boot") << QStringLiteral("C:\\Windows\\Boot\\EFI");
    QTest::newRow("other-drive") << QStringLiteral("D:\\Windows\\System32");
    QTest::newRow("lowercase") << QStringLiteral("c:\\windows\\system32");
    QTest::newRow("windows-apps") << QStringLiteral(
        "C:\\Program Files\\WindowsApps\\Vendor.App_1.0");
    QTest::newRow("windows-apps-x86")
        << QStringLiteral("C:\\Program Files (x86)\\WindowsApps\\Vendor.App");
    QTest::newRow("recycle-bin") << QStringLiteral("C:\\$Recycle.Bin\\S-1-5-21");
    QTest::newRow("system-volume-information")
        << QStringLiteral("C:\\System Volume Information\\catalog");
    QTest::newRow("drive-boot") << QStringLiteral("C:\\boot\\bcd");
    QTest::newRow("tasks-container") << QStringLiteral("C:\\Windows\\System32\\Tasks");
    QTest::newRow("pagefile") << QStringLiteral("C:\\pagefile.sys");
    QTest::newRow("hiberfil") << QStringLiteral("C:\\hiberfil.sys");
    QTest::newRow("programdata-microsoft")
        << QStringLiteral("C:\\ProgramData\\Microsoft\\Windows Defender\\Definition");
    QTest::newRow("appdata-local-microsoft")
        << QStringLiteral("C:\\Users\\user\\AppData\\Local\\Microsoft\\Windows\\INetCache");
    QTest::newRow("appdata-roaming-microsoft")
        << QStringLiteral("C:\\Users\\user\\AppData\\Roaming\\Microsoft\\Windows\\Recent");
    QTest::newRow("appdata-packages")
        << QStringLiteral("C:\\Users\\user\\AppData\\Local\\Packages\\Vendor.App_1.0");
    QTest::newRow("network-share") << QStringLiteral("\\\\server\\share\\vendor\\app");
}

void ProtectedLocationsTest::isProtectedPath_windowsSystemLocation_returnsTrue()
{
    QFETCH(QString, path);
    QVERIFY2(ProtectedLocations::isProtectedPath(path), qPrintable(path));
}

void ProtectedLocationsTest::isProtectedPath_linuxSystemLocation_returnsTrue_data()
{
    QTest::addColumn<QString>("path");

    QTest::newRow("root") << QStringLiteral("/");
    QTest::newRow("usr") << QStringLiteral("/usr");
    QTest::newRow("usr-library") << QStringLiteral("/usr/lib/x86_64-linux-gnu/libfoo.so");
    QTest::newRow("etc") << QStringLiteral("/etc");
    QTest::newRow("etc-file") << QStringLiteral("/etc/vendor/app.conf");
    QTest::newRow("bin") << QStringLiteral("/bin/sh");
    QTest::newRow("sbin") << QStringLiteral("/sbin/init");
    QTest::newRow("lib") << QStringLiteral("/lib/x86_64-linux-gnu/libc.so.6");
    QTest::newRow("lib64") << QStringLiteral("/lib64/ld-linux-x86-64.so.2");
    QTest::newRow("boot") << QStringLiteral("/boot/vmlinuz");
    QTest::newRow("sys") << QStringLiteral("/sys/class");
    QTest::newRow("proc") << QStringLiteral("/proc/1");
    QTest::newRow("dev") << QStringLiteral("/dev/sda");
    QTest::newRow("run") << QStringLiteral("/run/user/1000");
    QTest::newRow("dpkg") << QStringLiteral("/var/lib/dpkg/status");
    QTest::newRow("flatpak") << QStringLiteral("/var/lib/flatpak/app/org.example.App");
    QTest::newRow("snap") << QStringLiteral("/snap/firefox/current");
    QTest::newRow("var-snap") << QStringLiteral("/var/snap/firefox");
    QTest::newRow("tmp-root") << QStringLiteral("/tmp");
    QTest::newRow("opt-root") << QStringLiteral("/opt");
    QTest::newRow("var-root") << QStringLiteral("/var");
    QTest::newRow("var-log-root") << QStringLiteral("/var/log");
    QTest::newRow("var-cache-root") << QStringLiteral("/var/cache");
    QTest::newRow("var-tmp-root") << QStringLiteral("/var/tmp");
    QTest::newRow("home-root") << QStringLiteral("/home");
    QTest::newRow("root-home") << QStringLiteral("/root");
    QTest::newRow("srv-root") << QStringLiteral("/srv");
    QTest::newRow("mnt-root") << QStringLiteral("/mnt");
    QTest::newRow("media-root") << QStringLiteral("/media");
    QTest::newRow("lost-found") << QStringLiteral("/lost+found");
}

void ProtectedLocationsTest::isProtectedPath_linuxSystemLocation_returnsTrue()
{
    QFETCH(QString, path);
    QVERIFY2(ProtectedLocations::isProtectedPath(path), qPrintable(path));
}

void ProtectedLocationsTest::isProtectedPath_applicationFolder_returnsFalse_data()
{
    QTest::addColumn<QString>("path");

    QTest::newRow("program-files") << QStringLiteral("C:\\Program Files\\Vendor\\App");
    QTest::newRow("program-files-x86") << QStringLiteral("C:\\Program Files (x86)\\Vendor\\App");
    QTest::newRow("programdata") << QStringLiteral("C:\\ProgramData\\Vendor\\App");
    QTest::newRow("appdata-local")
        << QStringLiteral("C:\\Users\\user\\AppData\\Local\\Vendor\\App");
    QTest::newRow("appdata-roaming")
        << QStringLiteral("C:\\Users\\user\\AppData\\Roaming\\Vendor\\App");
    QTest::newRow("other-drive") << QStringLiteral("D:\\Games\\Vendor\\App");
    QTest::newRow("windows-in-name") << QStringLiteral("D:\\Projects\\Windows\\App");
    QTest::newRow("system32-in-name") << QStringLiteral("C:\\Apps\\System32\\tool.dll");
    QTest::newRow("opt-application") << QStringLiteral("/opt/vendor/app");
    QTest::newRow("usr-in-name") << QStringLiteral("/opt/usr/app");
    QTest::newRow("tmp-application") << QStringLiteral("/tmp/vendor-cache");
    QTest::newRow("var-log-file") << QStringLiteral("/var/log/vendor.log");
    QTest::newRow("var-tmp-application") << QStringLiteral("/var/tmp/vendor");
    QTest::newRow("srv-application") << QStringLiteral("/srv/app/data");
    QTest::newRow("mnt-application") << QStringLiteral("/mnt/disk/app");
    QTest::newRow("home-config") << QStringLiteral("/home/user/.config/vendor/app.conf");
    QTest::newRow("uppercase-linux") << QStringLiteral("/USR/share");
    QTest::newRow("task-file") << QStringLiteral("C:\\Windows\\System32\\Tasks\\Vendor App");
}

void ProtectedLocationsTest::isProtectedPath_applicationFolder_returnsFalse()
{
    QFETCH(QString, path);
    QVERIFY2(!ProtectedLocations::isProtectedPath(path), qPrintable(path));
}

void ProtectedLocationsTest::isProtectedPath_rootOrHome_returnsTrue()
{
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("C:")));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("C:\\")));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("C:/")));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("D:")));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("C:\\Program Files")));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("C:\\Program Files (x86)")));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("C:\\ProgramData")));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("C:\\Users")));

    const QString home = QDir::homePath();
    QVERIFY(ProtectedLocations::isProtectedPath(home));
    QVERIFY(ProtectedLocations::isProtectedPath(home + QStringLiteral("/.config")));
    QVERIFY(ProtectedLocations::isProtectedPath(home + QStringLiteral("/.cache")));
    QVERIFY(ProtectedLocations::isProtectedPath(home + QStringLiteral("/.local/share")));
    QVERIFY(ProtectedLocations::isProtectedPath(home + QStringLiteral("/Desktop")));
    QVERIFY(ProtectedLocations::isProtectedPath(home + QStringLiteral("/Documents")));
    QVERIFY(!ProtectedLocations::isProtectedPath(home + QStringLiteral("/Projects/Vendor")));
}

void ProtectedLocationsTest::isProtectedPath_emptyOrRelative_returnsTrue()
{
    QVERIFY(ProtectedLocations::isProtectedPath(QString()));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("   ")));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("Program Files/Vendor")));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("relative\\path")));
    QVERIFY(ProtectedLocations::isProtectedPath(QStringLiteral("..\\Windows")));
}

void ProtectedLocationsTest::isProtectedRegistryKey_criticalKey_returnsTrue_data()
{
    QTest::addColumn<QString>("keyPath");

    QTest::newRow("hklm") << QStringLiteral("HKLM");
    QTest::newRow("hkcu") << QStringLiteral("HKCU");
    QTest::newRow("hkcr") << QStringLiteral("HKCR");
    QTest::newRow("hku") << QStringLiteral("HKU");
    QTest::newRow("hkcc") << QStringLiteral("HKCC");
    QTest::newRow("long-hklm") << QStringLiteral("HKEY_LOCAL_MACHINE");
    QTest::newRow("long-hkcu") << QStringLiteral("HKEY_CURRENT_USER");
    QTest::newRow("software") << QStringLiteral("HKLM\\SOFTWARE");
    QTest::newRow("current-user-software") << QStringLiteral("HKCU\\Software");
    QTest::newRow("hklm-system") << QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Control");
    QTest::newRow("services-container")
        << QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services");
    QTest::newRow("firewall-container")
        << QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                          "FirewallPolicy\\FirewallRules");
    QTest::newRow("hklm-security") << QStringLiteral("HKLM\\SECURITY\\Policy\\Secrets");
    QTest::newRow("hklm-sam") << QStringLiteral("HKLM\\SAM\\SAM\\Domains");
    QTest::newRow("hklm-hardware") << QStringLiteral("HKLM\\HARDWARE\\DESCRIPTION");
    QTest::newRow("uninstall-container")
        << QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall");
    QTest::newRow("run-container")
        << QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
    QTest::newRow("current-version-explorer")
        << QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer");
    QTest::newRow("windows-nt") << QStringLiteral(
        "HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion");
    QTest::newRow("classes") << QStringLiteral("HKLM\\SOFTWARE\\Classes");
    QTest::newRow("classes-clsid") << QStringLiteral("HKLM\\SOFTWARE\\Classes\\CLSID");
    QTest::newRow("classes-interface") << QStringLiteral("HKLM\\SOFTWARE\\Classes\\Interface");
    QTest::newRow("classes-typelib") << QStringLiteral("HKLM\\SOFTWARE\\Classes\\TypeLib");
    QTest::newRow("classes-applications")
        << QStringLiteral("HKLM\\SOFTWARE\\Classes\\Applications");
    QTest::newRow("wow6432node") << QStringLiteral("HKLM\\SOFTWARE\\Wow6432Node");
    QTest::newRow("wow6432node-microsoft")
        << QStringLiteral("HKLM\\SOFTWARE\\Wow6432Node\\Microsoft");
    QTest::newRow("wow6432node-uninstall") << QStringLiteral(
        "HKLM\\SOFTWARE\\Wow6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall");
    QTest::newRow("policies") << QStringLiteral("HKLM\\SOFTWARE\\Policies\\Vendor");
    QTest::newRow("hkcu-environment") << QStringLiteral("HKCU\\Environment");
    QTest::newRow("hkcu-classes") << QStringLiteral("HKCU\\Software\\Classes\\CLSID");
    QTest::newRow("long-hive-case")
        << QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion");
    QTest::newRow("long-hku") << QStringLiteral("HKEY_USERS\\S-1-5-21-1000-1000");
    QTest::newRow("long-hkcr-container") << QStringLiteral("HKEY_CLASSES_ROOT\\CLSID");
    QTest::newRow("long-hkcc") << QStringLiteral("HKEY_CURRENT_CONFIG\\Software");
    QTest::newRow("relative-key") << QStringLiteral("Software\\Vendor");
}

void ProtectedLocationsTest::isProtectedRegistryKey_criticalKey_returnsTrue()
{
    QFETCH(QString, keyPath);
    QVERIFY2(ProtectedLocations::isProtectedRegistryKey(keyPath), qPrintable(keyPath));
}

void ProtectedLocationsTest::isProtectedRegistryKey_applicationKey_returnsFalse_data()
{
    QTest::addColumn<QString>("keyPath");

    QTest::newRow("test-branch") << QStringLiteral("HKCU\\Software\\ElectroCleanTest");
    QTest::newRow("test-branch-deep")
        << QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Leftovers\\Key");
    QTest::newRow("current-user-vendor") << QStringLiteral("HKCU\\Software\\Vendor\\App");
    QTest::newRow("machine-vendor") << QStringLiteral("HKLM\\SOFTWARE\\Vendor");
    QTest::newRow("machine-vendor-version") << QStringLiteral("HKLM\\SOFTWARE\\Vendor\\App\\1.0");
    QTest::newRow("lowercase") << QStringLiteral("hklm\\software\\vendor\\app");
    QTest::newRow("long-hive") << QStringLiteral("HKEY_CURRENT_USER\\Software\\Vendor\\App");
    QTest::newRow("forward-slashes") << QStringLiteral("HKCU/Software/Vendor/App");
    QTest::newRow("not-microsoft") << QStringLiteral("HKLM\\SOFTWARE\\MicrosoftBackup");
    QTest::newRow("not-classes") << QStringLiteral("HKLM\\SOFTWARE\\ClassesBackup");
    QTest::newRow("not-policies") << QStringLiteral("HKLM\\SOFTWARE\\PoliciesBackup");
    QTest::newRow("wow6432node-vendor")
        << QStringLiteral("HKLM\\SOFTWARE\\Wow6432Node\\Vendor\\App");
    QTest::newRow("long-hkcr-clsid") << QStringLiteral("HKEY_CLASSES_ROOT\\CLSID\\"
                                                       "{66666666-6666-6666-6666-666666666666}");
    QTest::newRow("long-hklm-vendor")
        << QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Vendor\\App");
    QTest::newRow("progid") << QStringLiteral("HKLM\\SOFTWARE\\Classes\\Vendor.App");
    QTest::newRow("application-registration")
        << QStringLiteral("HKLM\\SOFTWARE\\Classes\\Applications\\vendor app.exe");
    QTest::newRow("interface") << QStringLiteral("HKLM\\SOFTWARE\\Classes\\Interface\\"
                                                 "{88888888-8888-8888-8888-888888888888}");
}

void ProtectedLocationsTest::isProtectedRegistryKey_applicationKey_returnsFalse()
{
    QFETCH(QString, keyPath);
    QVERIFY2(!ProtectedLocations::isProtectedRegistryKey(keyPath), qPrintable(keyPath));
}

void ProtectedLocationsTest::isProtectedRegistryKey_uninstallRecordAndRunValue_returnsFalse_data()
{
    QTest::addColumn<QString>("keyPath");

    QTest::newRow("machine-uninstall-record")
        << QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
                          "{11111111-1111-1111-1111-111111111111}");
    QTest::newRow("current-user-uninstall-record") << QStringLiteral(
        "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Vendor App");
    QTest::newRow("uninstall-record-subkey")
        << QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
                          "Vendor App\\Settings");
    QTest::newRow("machine-run-value")
        << QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run\\Vendor App");
    QTest::newRow("current-user-runonce-value")
        << QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce\\Vendor");
    QTest::newRow("machine-clsid") << QStringLiteral("HKLM\\SOFTWARE\\Classes\\CLSID\\"
                                                     "{22222222-2222-2222-2222-222222222222}");
    QTest::newRow("current-user-clsid") << QStringLiteral("HKCU\\Software\\Classes\\CLSID\\"
                                                          "{33333333-3333-3333-3333-333333333333}");
    QTest::newRow("root-clsid") << QStringLiteral(
        "HKCR\\CLSID\\{44444444-4444-4444-4444-444444444444}");
    QTest::newRow("wow6432node-uninstall-record")
        << QStringLiteral("HKLM\\SOFTWARE\\Wow6432Node\\Microsoft\\Windows\\CurrentVersion\\"
                          "Uninstall\\{55555555-5555-5555-5555-555555555555}");
    QTest::newRow("service") << QStringLiteral(
        "HKLM\\SYSTEM\\CurrentControlSet\\Services\\VendorService");
    QTest::newRow("firewall-rule")
        << QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                          "FirewallPolicy\\FirewallRules\\{77777777-7777-7777-7777-777777777777}");
}

void ProtectedLocationsTest::isProtectedRegistryKey_uninstallRecordAndRunValue_returnsFalse()
{
    QFETCH(QString, keyPath);
    QVERIFY2(!ProtectedLocations::isProtectedRegistryKey(keyPath), qPrintable(keyPath));
}

void ProtectedLocationsTest::isProtected_byLocationKind_returnsExpected_data()
{
    QTest::addColumn<QString>("location");
    QTest::addColumn<bool>("expected");

    QTest::newRow("registry-critical")
        << QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows") << true;
    QTest::newRow("registry-application") << QStringLiteral("HKCU\\Software\\Vendor\\App") << false;
    QTest::newRow("windows-critical") << QStringLiteral("C:\\Windows\\System32") << true;
    QTest::newRow("windows-application")
        << QStringLiteral("C:\\Program Files\\Vendor\\App") << false;
    QTest::newRow("linux-critical") << QStringLiteral("/etc") << true;
    QTest::newRow("linux-application") << QStringLiteral("/opt/vendor/app") << false;
    QTest::newRow("empty") << QString() << true;
    QTest::newRow("relative") << QStringLiteral("relative\\path") << true;
}

void ProtectedLocationsTest::isProtected_byLocationKind_returnsExpected()
{
    QFETCH(QString, location);
    QFETCH(bool, expected);
    QCOMPARE(ProtectedLocations::isProtected(location), expected);
}

void ProtectedLocationsTest::isRegistryKey_detectsHivePrefix_data()
{
    QTest::addColumn<QString>("location");
    QTest::addColumn<bool>("expected");

    QTest::newRow("hkcu") << QStringLiteral("HKCU\\Software\\Vendor") << true;
    QTest::newRow("hklm-lowercase") << QStringLiteral("hklm\\software") << true;
    QTest::newRow("long-name") << QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE") << true;
    QTest::newRow("forward-slashes") << QStringLiteral("HKCU/Software/Vendor") << true;
    QTest::newRow("windows-path") << QStringLiteral("C:\\Program Files\\Vendor") << false;
    QTest::newRow("windows-path-forward") << QStringLiteral("C:/Program Files/Vendor") << false;
    QTest::newRow("linux-path") << QStringLiteral("/opt/vendor/app") << false;
    QTest::newRow("relative") << QStringLiteral("relative\\path") << false;
}

void ProtectedLocationsTest::isRegistryKey_detectsHivePrefix()
{
    QFETCH(QString, location);
    QFETCH(bool, expected);
    QCOMPARE(ProtectedLocations::isRegistryKey(location), expected);
}

QTEST_GUILESS_MAIN(ProtectedLocationsTest)
#include "tst_protectedlocations.moc"
