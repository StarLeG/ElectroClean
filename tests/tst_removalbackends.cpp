// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_removalbackends.cpp
 * @brief Проверка системных реализаций удаления на тестовой ветке реестра.
 */

#include "removalbackends.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using electroclean::WindowsDeferredDeleter;
using electroclean::WindowsRegistryBackup;

/** @brief Проверяет reg.exe и защиту от пустого пути в отложенном удалении. */
class RemovalBackendsTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();

    /** @brief Экспорт, удаление и импорт ключа возвращают значение. */
    void registryBackup_roundTrip();

    /** @brief Значение реестра переживает карантин отдельно от ключа. */
    void registryBackup_valueRoundTrip();

    /** @brief Пустой путь не попадает в очередь перезагрузки. */
    void deferredDeleter_rejectsEmptyPath();
};

void RemovalBackendsTest::cleanup()
{
    QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software\\ElectroCleanTest"),
                       QSettings::NativeFormat);
    settings.remove(QStringLiteral("Backup"));
    settings.sync();
}

void RemovalBackendsTest::registryBackup_roundTrip()
{
    const QString keyPath = QStringLiteral("HKEY_CURRENT_USER\\Software\\ElectroCleanTest\\Backup");
    QSettings writer(keyPath, QSettings::NativeFormat);
    writer.setValue(QStringLiteral("Value"), QStringLiteral("data"));
    writer.sync();
    QCOMPARE(writer.status(), QSettings::NoError);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString backupFile = QDir(directory.path()).filePath(QStringLiteral("backup.reg"));

    WindowsRegistryBackup backup;
    QString error;
    QVERIFY2(backup.exportKey(keyPath, backupFile, error), qPrintable(error));
    QVERIFY(QFileInfo::exists(backupFile));
    QVERIFY(QFileInfo(backupFile).size() > 0);

    QVERIFY2(backup.removeKey(keyPath, error), qPrintable(error));
    const QSettings removed(keyPath, QSettings::NativeFormat);
    QVERIFY(removed.childKeys().isEmpty());

    QVERIFY2(backup.importKey(backupFile, error), qPrintable(error));
    const QSettings restored(keyPath, QSettings::NativeFormat);
    QCOMPARE(restored.value(QStringLiteral("Value")).toString(), QStringLiteral("data"));
}

void RemovalBackendsTest::registryBackup_valueRoundTrip()
{
    const QString keyPath = QStringLiteral("HKEY_CURRENT_USER\\Software\\ElectroCleanTest\\Backup");
    QSettings writer(keyPath, QSettings::NativeFormat);
    writer.setValue(QStringLiteral("RunValue"), QStringLiteral("command"));
    writer.sync();
    QCOMPARE(writer.status(), QSettings::NoError);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString valueFile = QDir(directory.path()).filePath(QStringLiteral("value.json"));

    WindowsRegistryBackup backup;
    QString error;
    QVERIFY2(backup.exportValue(keyPath, QStringLiteral("RunValue"), valueFile, error),
             qPrintable(error));
    QVERIFY(QFileInfo::exists(valueFile));

    QVERIFY2(backup.removeValue(keyPath, QStringLiteral("RunValue"), error), qPrintable(error));
    const QSettings removed(keyPath, QSettings::NativeFormat);
    QVERIFY(!removed.contains(QStringLiteral("RunValue")));

    QVERIFY2(backup.importValue(valueFile, error), qPrintable(error));
    const QSettings restored(keyPath, QSettings::NativeFormat);
    QCOMPARE(restored.value(QStringLiteral("RunValue")).toString(), QStringLiteral("command"));
}

void RemovalBackendsTest::deferredDeleter_rejectsEmptyPath()
{
    WindowsDeferredDeleter deleter;
    QString error;
    QVERIFY(!deleter.schedule(QString(), error));
    QVERIFY(!error.isEmpty());
}

QTEST_GUILESS_MAIN(RemovalBackendsTest)
#include "tst_removalbackends.moc"
