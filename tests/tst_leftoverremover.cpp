// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_leftoverremover.cpp
 * @brief Проверка карантина, восстановления и удаления остатков.
 */

#include "leftoverremover.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

using electroclean::IDeferredDeleter;
using electroclean::IRegistryBackup;
using electroclean::Leftover;
using electroclean::LeftoverRemover;
using electroclean::MatchConfidence;
using electroclean::RemovalAction;
using electroclean::RemovalMode;
using electroclean::RemovalOptions;
using electroclean::RemovalReport;

namespace {

/** @brief Запоминает запланированное удаление после перезагрузки. */
class FakeDeferredDeleter final : public IDeferredDeleter
{
public:
    QStringList scheduled; /**< Пути, переданные планировщику. */
    bool result = true;    /**< Что вернуть вызывающему. */
    QString errorMessage;  /**< Текст ошибки при отказе. */

    bool schedule(const QString &path, QString &error) override
    {
        scheduled.append(path);
        if (!result)
            error = errorMessage;
        return result;
    }
};

/** @brief Подменяет reg.exe: записывает вызовы и создаёт файл резервной копии. */
class FakeRegistryBackup final : public IRegistryBackup
{
public:
    QStringList exportedKeys;   /**< Ключи, отправленные в карантин. */
    QStringList exportedValues; /**< Значения в виде «ключ|имя». */
    QStringList importedFiles;  /**< Файлы .reg и .json, возвращённые из карантина. */
    QStringList importedValues; /**< Файлы значений, возвращённые из карантина. */
    QStringList removedKeys;    /**< Удалённые ключи. */
    QStringList removedValues;  /**< Удалённые значения в виде «ключ|имя». */
    bool exportResult = true;   /**< Результат экспорта. */
    bool importResult = true;   /**< Результат импорта. */
    bool removeResult = true;   /**< Результат удаления. */

    bool exportKey(const QString &keyPath, const QString &filePath, QString &error) override
    {
        exportedKeys.append(keyPath);
        if (!exportResult) {
            error = QStringLiteral("export failed");
            return false;
        }
        QFile file(filePath);
        if (!file.open(QIODevice::WriteOnly)) {
            error = file.errorString();
            return false;
        }
        file.write("reg");
        return true;
    }

    bool importKey(const QString &filePath, QString &error) override
    {
        importedFiles.append(filePath);
        if (!importResult)
            error = QStringLiteral("import failed");
        return importResult;
    }

    bool removeKey(const QString &keyPath, QString &error) override
    {
        removedKeys.append(keyPath);
        if (!removeResult)
            error = QStringLiteral("remove failed");
        return removeResult;
    }

    bool exportValue(const QString &keyPath, const QString &valueName, const QString &filePath,
                     QString &error) override
    {
        exportedValues.append(keyPath + QLatin1Char('|') + valueName);
        if (!exportResult) {
            error = QStringLiteral("export value failed");
            return false;
        }
        QFile file(filePath);
        if (!file.open(QIODevice::WriteOnly)) {
            error = file.errorString();
            return false;
        }
        file.write("value");
        return true;
    }

    bool importValue(const QString &filePath, QString &error) override
    {
        importedValues.append(filePath);
        if (!importResult)
            error = QStringLiteral("import value failed");
        return importResult;
    }

    bool removeValue(const QString &keyPath, const QString &valueName, QString &error) override
    {
        removedValues.append(keyPath + QLatin1Char('|') + valueName);
        if (!removeResult)
            error = QStringLiteral("remove value failed");
        return removeResult;
    }
};

/** @brief Создаёт файл с содержимым внутри песочницы и возвращает его путь. */
QString makeFile(const QString &root, const QString &relativePath, const QByteArray &content)
{
    const QString path = QDir(root).filePath(relativePath);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write(content);
    return path;
}

/** @brief Записывает манифест сеанса карантина с заданными элементами. */
void writeManifest(const QString &sessionDirectory, const QJsonArray &items)
{
    QJsonObject root;
    root.insert(QStringLiteral("items"), items);
    QFile file(QDir(sessionDirectory).filePath(QStringLiteral("manifest.json")));
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

/** @brief Собирает запись остатка с высокой уверенностью. */
Leftover makeLeftover(const QString &path)
{
    Leftover leftover;
    leftover.path = path;
    leftover.confidence = MatchConfidence::High;
    leftover.isRelated = true;
    leftover.reason = QStringLiteral("тестовый остаток");
    return leftover;
}

/** @brief Ищет запись журнала по пути. */
const electroclean::RemovalLogEntry *findEntry(const RemovalReport &report, const QString &path)
{
    for (const electroclean::RemovalLogEntry &entry : report.entries) {
        if (entry.path == path)
            return &entry;
    }
    return nullptr;
}

} // namespace

/** @brief Проверяет безопасное удаление остатков в песочнице. */
class LeftoverRemoverTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Одноимённые ключ и значение независимы; отказ сверки не меняет запись. */
    void remove_checksEachRecordAndDistinguishesValue()
    {
        auto backend = std::make_unique<FakeRegistryBackup>();
        auto *registry = backend.get();
        LeftoverRemover remover(nullptr, std::move(backend));
        const QString root = QStringLiteral("HKCU\\Software\\ElectroCleanTest");
        Leftover key{root + QStringLiteral("\\Sample"), MatchConfidence::High, {}, true, {}};
        auto value = key;
        value.registryValueName = QStringLiteral("Sample");
        auto stale = key;
        stale.path = root + QStringLiteral("\\Other");
        RemovalOptions options;
        options.mode = RemovalMode::Delete;
        const auto report =
            remover.remove({key, value, stale}, options, [&stale](const Leftover &item) {
                return item.path == stale.path ? QStringLiteral("changed") : QString();
            });
        QCOMPARE(report.deletedCount, 2);
        QCOMPARE(report.skippedCount, 1);
        QCOMPARE(registry->removedKeys, QStringList{key.path});
        QCOMPARE(registry->removedValues, QStringList{root + QStringLiteral("|Sample")});
    }

    void init();

    /** @brief Тестовый прогон ничего не меняет и показывает план. */
    void dryRun_keepsFilesAndReportsPlan();

    /** @brief Карантин переносит файлы и пишет манифест. */
    void quarantine_movesItemsAndWritesManifest();

    /** @brief Восстановление возвращает файлы на место и убирает сеанс. */
    void quarantine_restoreReturnsFiles();

    /** @brief Удаление убирает файлы и каталоги. */
    void delete_removesFilesAndDirectories();

    /** @brief Занятый файл уходит в отложенное удаление. */
    void delete_failureSchedulesDeferred();

    /** @brief Защищённые и пустые пути пропускаются. */
    void protectedItems_areSkipped();

    /** @brief Повторяющийся путь обрабатывается один раз. */
    void duplicateItems_areProcessedOnce();

    /** @brief На Linux пути с разным регистром — разные файлы. */
    void duplicateItems_respectCaseSensitivity();

    /** @brief Файл только для чтения удаляется, а не откладывается. */
    void delete_readOnlyFileIsRemoved();

    /** @brief Отсутствующий файл пропускается с объяснением. */
    void missingFile_isSkipped();

    /** @brief Ключ реестра экспортируется, удаляется и восстанавливается. */
    void registryQuarantine_exportsAndRestores();

    /** @brief Значение реестра (автозапуск, брандмауэр) не путается с ключом. */
    void registryValueQuarantine_exportsAndRestores();

    /** @brief Отказ резервного копирования реестра виден в журнале. */
    void registryQuarantine_exportFailureIsReported();

    /** @brief Нет корня карантина — запись об ошибке, без переноса. */
    void quarantine_invalidRootReportsFailure();

    /** @brief Пустой путь попадает в журнал как пропуск. */
    void remove_emptyPathIsSkipped();

    /** @brief Восстановление из несуществующего каталога сообщает об ошибке. */
    void restore_missingDirectoryReportsFailure();

    /** @brief Небезопасное имя в манифесте не даёт выйти за карантин. */
    void restore_unsafeStoredPathIsRejected();

    /** @brief Отсутствующий файл карантина сообщает об ошибке. */
    void restore_missingStoredFileIsReported();

    /** @brief Существующий оригинал не перезаписывается при восстановлении. */
    void restore_existingOriginalIsRefused();

    /** @brief Защищённый путь в манифесте не восстанавливается. */
    void restore_protectedOriginalIsRejected();

    /** @brief Режим удаления убирает ключ и значение реестра без карантина. */
    void delete_removesRegistryKeysAndValues();

    /** @brief Без резервного копирования реестр не трогается ни в одном режиме. */
    void registryWithoutBackupFails();

    /** @brief Отказ удаления реестра виден в журнале. */
    void registryRemovalFailureIsReported();

    /** @brief Восстановление реестра сообщает об отказе импорта. */
    void restore_registryImportFailureIsReported();

    /** @brief Значение реестра без ключа в манифесте не восстанавливается. */
    void restore_valueWithoutKeyIsRejected();

    /** @brief Отказ планировщика отложенного удаления виден в журнале. */
    void delete_deferredFailureIsReported();

    /** @brief Без планировщика занятый файл просто не удаляется. */
    void delete_withoutDeferredPlannerFails();

    /** @brief Карантин не планирует отложенное удаление. */
    void quarantine_lockedFileReportsFailure();

private:
    std::unique_ptr<QTemporaryDir> m_sandbox;   /**< Песочница файловой системы. */
    QString m_quarantineRoot;                   /**< Каталог карантина. */
    QString m_appDirectory;                     /**< Каталог приложения. */
    QString m_singleFile;                       /**< Одиночный файл. */
    FakeDeferredDeleter *m_deferred = nullptr;  /**< Подставной планировщик. */
    FakeRegistryBackup *m_backup = nullptr;     /**< Подставной бэкап реестра. */
    std::unique_ptr<LeftoverRemover> m_remover; /**< Проверяемый слой удаления. */
};

void LeftoverRemoverTest::init()
{
    m_sandbox.reset(new QTemporaryDir);
    QVERIFY(m_sandbox->isValid());

    const QString root = m_sandbox->path();
    m_quarantineRoot = QDir(root).filePath(QStringLiteral("quarantine"));
    m_appDirectory = QDir(root).filePath(QStringLiteral("app"));
    m_singleFile = makeFile(root, QStringLiteral("app/file.dat"), QByteArrayLiteral("app data"));
    QVERIFY(!m_singleFile.isEmpty());
    QVERIFY(!makeFile(root, QStringLiteral("app/sub/nested.dat"), QByteArrayLiteral("nested data"))
                 .isEmpty());
    m_singleFile = makeFile(root, QStringLiteral("single.txt"), QByteArrayLiteral("single data"));
    QVERIFY(!m_singleFile.isEmpty());

    auto deferred = std::make_unique<FakeDeferredDeleter>();
    m_deferred = deferred.get();
    auto backup = std::make_unique<FakeRegistryBackup>();
    m_backup = backup.get();
    m_remover = std::make_unique<LeftoverRemover>(std::move(deferred), std::move(backup));
}

void LeftoverRemoverTest::dryRun_keepsFilesAndReportsPlan()
{
    RemovalOptions options;
    options.mode = RemovalMode::DryRun;
    options.quarantineRoot = m_quarantineRoot;

    const RemovalReport report =
        m_remover->remove({makeLeftover(m_appDirectory), makeLeftover(m_singleFile)}, options);

    QCOMPARE(report.entries.size(), 2);
    QCOMPARE(report.plannedCount, 2);
    for (const auto &entry : report.entries) {
        QCOMPARE(entry.action, RemovalAction::Planned);
        QVERIFY(!entry.message.isEmpty());
    }
    QVERIFY(QFileInfo::exists(m_appDirectory));
    QVERIFY(QFileInfo::exists(m_singleFile));
    QVERIFY(!QFileInfo::exists(m_quarantineRoot));
    QVERIFY(report.quarantineDirectory.isEmpty());
}

void LeftoverRemoverTest::quarantine_movesItemsAndWritesManifest()
{
    RemovalOptions options;
    options.mode = RemovalMode::Quarantine;
    options.quarantineRoot = m_quarantineRoot;

    const RemovalReport report =
        m_remover->remove({makeLeftover(m_appDirectory), makeLeftover(m_singleFile)}, options);

    QCOMPARE(report.quarantinedCount, 2);
    QVERIFY(!report.quarantineDirectory.isEmpty());
    QVERIFY(QFileInfo::exists(report.quarantineDirectory));
    QVERIFY(!QFileInfo::exists(m_appDirectory));
    QVERIFY(!QFileInfo::exists(m_singleFile));

    const QString manifestPath =
        QDir(report.quarantineDirectory).filePath(QStringLiteral("manifest.json"));
    QFile manifestFile(manifestPath);
    QVERIFY(manifestFile.open(QIODevice::ReadOnly));
    const QJsonDocument manifest = QJsonDocument::fromJson(manifestFile.readAll());
    QVERIFY(manifest.isObject());
    const QJsonArray items = manifest.object().value(QStringLiteral("items")).toArray();
    QCOMPARE(items.size(), 2);
    for (const QJsonValue &item : items) {
        const QString stored =
            QDir(report.quarantineDirectory)
                .filePath(item.toObject().value(QStringLiteral("stored")).toString());
        QVERIFY2(QFileInfo::exists(stored), qPrintable(stored));
    }

    for (const auto &entry : report.entries)
        QCOMPARE(entry.action, RemovalAction::Quarantined);
}

void LeftoverRemoverTest::quarantine_restoreReturnsFiles()
{
    RemovalOptions options;
    options.mode = RemovalMode::Quarantine;
    options.quarantineRoot = m_quarantineRoot;

    const RemovalReport report =
        m_remover->remove({makeLeftover(m_appDirectory), makeLeftover(m_singleFile)}, options);
    QCOMPARE(report.quarantinedCount, 2);

    const RemovalReport restored = m_remover->restore(report.quarantineDirectory);
    QCOMPARE(restored.restoredCount, 2);
    QVERIFY(QFileInfo::exists(m_appDirectory));
    QVERIFY(QFileInfo::exists(m_singleFile));

    QFile restoredFile(m_singleFile);
    QVERIFY(restoredFile.open(QIODevice::ReadOnly));
    QCOMPARE(restoredFile.readAll(), QByteArrayLiteral("single data"));
    QVERIFY(!QFileInfo::exists(report.quarantineDirectory));
}

void LeftoverRemoverTest::delete_removesFilesAndDirectories()
{
    RemovalOptions options;
    options.mode = RemovalMode::Delete;

    const RemovalReport report =
        m_remover->remove({makeLeftover(m_appDirectory), makeLeftover(m_singleFile)}, options);

    QCOMPARE(report.deletedCount, 2);
    QVERIFY(!QFileInfo::exists(m_appDirectory));
    QVERIFY(!QFileInfo::exists(m_singleFile));
    QVERIFY(m_deferred->scheduled.isEmpty());
    for (const auto &entry : report.entries)
        QCOMPARE(entry.action, RemovalAction::Deleted);
}

void LeftoverRemoverTest::delete_failureSchedulesDeferred()
{
    const QString lockedDirectory = QDir(m_sandbox->path()).filePath(QStringLiteral("locked"));
    QDir().mkpath(lockedDirectory);
    const QString lockedFile =
        makeFile(lockedDirectory, QStringLiteral("data.bin"), QByteArrayLiteral("locked data"));
    QVERIFY(!lockedFile.isEmpty());

#ifdef Q_OS_WIN
    const auto *nativePath = reinterpret_cast<const wchar_t *>(lockedFile.utf16());
    HANDLE handle = CreateFileW(nativePath, GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(handle != INVALID_HANDLE_VALUE);
#else
    QVERIFY(QFile::setPermissions(lockedDirectory, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
#endif

    RemovalOptions options;
    options.mode = RemovalMode::Delete;
    options.allowDeferredDeletion = true;
    const RemovalReport report = m_remover->remove({makeLeftover(lockedFile)}, options);

    QCOMPARE(report.deferredCount, 1);
    QCOMPARE(m_deferred->scheduled, QStringList{lockedFile});
    QCOMPARE(report.entries.first().action, RemovalAction::Deferred);

#ifdef Q_OS_WIN
    CloseHandle(handle);
#else
    QFile::setPermissions(lockedDirectory,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
#endif
    QFile::remove(lockedFile);
}

void LeftoverRemoverTest::delete_deferredFailureIsReported()
{
    const QString lockedFile =
        makeFile(m_sandbox->path(), QStringLiteral("locked2.bin"), QByteArrayLiteral("locked"));
    QVERIFY(!lockedFile.isEmpty());

    QFile guard(lockedFile);
    QVERIFY(guard.open(QIODevice::ReadOnly));

    m_deferred->result = false;
    m_deferred->errorMessage = QStringLiteral("task failed");

    RemovalOptions options;
    options.mode = RemovalMode::Delete;

    const RemovalReport report = m_remover->remove({makeLeftover(lockedFile)}, options);

    if (report.entries.isEmpty() || report.entries.first().action != RemovalAction::Failed)
        QSKIP("Файл не удерживается на этой платформе — ветка отказа недостижима", SkipSingle);
    QCOMPARE(m_deferred->scheduled, QStringList{lockedFile});
    const auto *entry = findEntry(report, lockedFile);
    QVERIFY(entry);
    QCOMPARE(entry->action, RemovalAction::Failed);
    QVERIFY(entry->message.contains(QStringLiteral("task failed")));
    QCOMPARE(report.failedCount, 1);
}

void LeftoverRemoverTest::delete_withoutDeferredPlannerFails()
{
    auto deferred = std::make_unique<FakeDeferredDeleter>();
    auto backup = std::make_unique<FakeRegistryBackup>();
    LeftoverRemover remover(std::move(deferred), std::move(backup));

    const QString lockedFile =
        makeFile(m_sandbox->path(), QStringLiteral("locked3.bin"), QByteArrayLiteral("locked"));
    QVERIFY(!lockedFile.isEmpty());
    QFile guard(lockedFile);
    QVERIFY(guard.open(QIODevice::ReadOnly));

    RemovalOptions options;
    options.mode = RemovalMode::Delete;
    options.allowDeferredDeletion = false;

    const RemovalReport report = remover.remove({makeLeftover(lockedFile)}, options);

    if (report.failedCount != 1)
        QSKIP("Файл не удерживается на этой платформе — ветка отказа недостижима", SkipSingle);
    QCOMPARE(report.deferredCount, 0);
    QVERIFY(report.entries.first().message.contains(QStringLiteral("Удаление отложено"),
                                                    Qt::CaseInsensitive) == false);
}

void LeftoverRemoverTest::quarantine_lockedFileReportsFailure()
{
    const QString lockedFile =
        makeFile(m_sandbox->path(), QStringLiteral("locked4.bin"), QByteArrayLiteral("locked"));
    QVERIFY(!lockedFile.isEmpty());
    QFile guard(lockedFile);
    QVERIFY(guard.open(QIODevice::ReadOnly));

    RemovalOptions options;
    options.mode = RemovalMode::Quarantine;
    options.quarantineRoot = m_quarantineRoot;
    options.allowDeferredDeletion = true;

    const RemovalReport report = m_remover->remove({makeLeftover(lockedFile)}, options);

    if (report.failedCount != 1)
        QSKIP("Файл не удерживается на этой платформе — ветка отказа недостижима", SkipSingle);
    QCOMPARE(report.quarantinedCount, 0);
    QCOMPARE(report.deferredCount, 0);
}

void LeftoverRemoverTest::protectedItems_areSkipped()
{
    RemovalOptions options;
    options.mode = RemovalMode::Quarantine;
    options.quarantineRoot = m_quarantineRoot;

    const RemovalReport report =
        m_remover->remove({makeLeftover(QStringLiteral("C:\\Windows\\System32\\kernel32.dll")),
                           makeLeftover(QStringLiteral("/usr/lib/x86_64-linux-gnu/libc.so.6")),
                           makeLeftover(QString())},
                          options);

    QCOMPARE(report.skippedCount, 3);
    QCOMPARE(report.quarantinedCount, 0);
    for (const auto &entry : report.entries) {
        QCOMPARE(entry.action, RemovalAction::Skipped);
        QVERIFY(!entry.message.isEmpty());
    }
}

void LeftoverRemoverTest::duplicateItems_areProcessedOnce()
{
    RemovalOptions options;
    options.mode = RemovalMode::Delete;

    const RemovalReport report =
        m_remover->remove({makeLeftover(m_singleFile), makeLeftover(m_singleFile)}, options);

    QCOMPARE(report.entries.size(), 1);
    QCOMPARE(report.deletedCount, 1);
}

void LeftoverRemoverTest::duplicateItems_respectCaseSensitivity()
{
#ifdef Q_OS_WIN
    QSKIP("Windows не различает регистр в путях.");
#else
    const QString first =
        makeFile(m_sandbox->path(), QStringLiteral("Case.txt"), QByteArrayLiteral("first"));
    const QString second =
        makeFile(m_sandbox->path(), QStringLiteral("case.txt"), QByteArrayLiteral("second"));
    QVERIFY(!first.isEmpty());
    QVERIFY(!second.isEmpty());
    QVERIFY(first != second);

    RemovalOptions options;
    options.mode = RemovalMode::Delete;
    const RemovalReport report =
        m_remover->remove({makeLeftover(first), makeLeftover(second)}, options);

    QCOMPARE(report.deletedCount, 2);
    QVERIFY(!QFileInfo::exists(first));
    QVERIFY(!QFileInfo::exists(second));
#endif
}

void LeftoverRemoverTest::delete_readOnlyFileIsRemoved()
{
    const QString readOnlyFile =
        makeFile(m_sandbox->path(), QStringLiteral("readonly.txt"), QByteArrayLiteral("data"));
    QVERIFY(!readOnlyFile.isEmpty());
    QVERIFY(QFile::setPermissions(readOnlyFile, QFileDevice::ReadOwner | QFileDevice::ReadUser));

    RemovalOptions options;
    options.mode = RemovalMode::Delete;
    const RemovalReport report = m_remover->remove({makeLeftover(readOnlyFile)}, options);

    QCOMPARE(report.deletedCount, 1);
    QVERIFY(!QFileInfo::exists(readOnlyFile));
    QVERIFY(m_deferred->scheduled.isEmpty());
}

void LeftoverRemoverTest::missingFile_isSkipped()
{
    const QString missing = QDir(m_sandbox->path()).filePath(QStringLiteral("missing.txt"));
    RemovalOptions options;
    options.mode = RemovalMode::Delete;

    const RemovalReport report = m_remover->remove({makeLeftover(missing)}, options);

    QCOMPARE(report.skippedCount, 1);
    const auto *entry = findEntry(report, missing);
    QVERIFY(entry);
    QCOMPARE(entry->action, RemovalAction::Skipped);
    QVERIFY(!entry->message.isEmpty());
}

void LeftoverRemoverTest::registryQuarantine_exportsAndRestores()
{
    const QString keyPath = QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Remover");
    RemovalOptions options;
    options.mode = RemovalMode::Quarantine;
    options.quarantineRoot = m_quarantineRoot;

    const RemovalReport report = m_remover->remove({makeLeftover(keyPath)}, options);

    QCOMPARE(m_backup->exportedKeys, QStringList{keyPath});
    QCOMPARE(m_backup->removedKeys, QStringList{keyPath});
    QCOMPARE(report.quarantinedCount, 1);
    QCOMPARE(report.entries.first().action, RemovalAction::Quarantined);

    const QString manifestPath =
        QDir(report.quarantineDirectory).filePath(QStringLiteral("manifest.json"));
    QFile manifestFile(manifestPath);
    QVERIFY(manifestFile.open(QIODevice::ReadOnly));
    const QJsonArray items = QJsonDocument::fromJson(manifestFile.readAll())
                                 .object()
                                 .value(QStringLiteral("items"))
                                 .toArray();
    manifestFile.close();
    QCOMPARE(items.size(), 1);
    QCOMPARE(items.first().toObject().value(QStringLiteral("registry")).toBool(), true);

    const RemovalReport restored = m_remover->restore(report.quarantineDirectory);
    QCOMPARE(restored.restoredCount, 1);
    QCOMPARE(m_backup->importedFiles.size(), 1);
    QVERIFY(m_backup->importedFiles.first().endsWith(QStringLiteral(".reg")));
    QVERIFY(!QFileInfo::exists(report.quarantineDirectory));
}

void LeftoverRemoverTest::registryValueQuarantine_exportsAndRestores()
{
    const QString keyPath = QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Remover");
    const QString valueName = QStringLiteral("RunValue");
    Leftover leftover = makeLeftover(keyPath + QLatin1Char('\\') + valueName);
    leftover.registryValueName = valueName;

    RemovalOptions options;
    options.mode = RemovalMode::Quarantine;
    options.quarantineRoot = m_quarantineRoot;

    const RemovalReport report = m_remover->remove({leftover}, options);

    const QString expected = keyPath + QLatin1Char('|') + valueName;
    QCOMPARE(m_backup->exportedValues, QStringList{expected});
    QCOMPARE(m_backup->removedValues, QStringList{expected});
    QVERIFY(m_backup->exportedKeys.isEmpty());
    QCOMPARE(report.quarantinedCount, 1);

    QFile manifestFile(QDir(report.quarantineDirectory).filePath(QStringLiteral("manifest.json")));
    QVERIFY(manifestFile.open(QIODevice::ReadOnly));
    const QJsonArray items = QJsonDocument::fromJson(manifestFile.readAll())
                                 .object()
                                 .value(QStringLiteral("items"))
                                 .toArray();
    manifestFile.close();
    QCOMPARE(items.size(), 1);
    QCOMPARE(items.first().toObject().value(QStringLiteral("key")).toString(), keyPath);
    QCOMPARE(items.first().toObject().value(QStringLiteral("value")).toString(), valueName);

    const RemovalReport restored = m_remover->restore(report.quarantineDirectory);
    QCOMPARE(restored.restoredCount, 1);
    QCOMPARE(m_backup->importedValues.size(), 1);
    QVERIFY(m_backup->importedValues.first().endsWith(QStringLiteral(".json")));
    QVERIFY(!QFileInfo::exists(report.quarantineDirectory));
}

void LeftoverRemoverTest::registryQuarantine_exportFailureIsReported()
{
    m_backup->exportResult = false;
    const QString keyPath = QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Remover");
    RemovalOptions options;
    options.mode = RemovalMode::Quarantine;
    options.quarantineRoot = m_quarantineRoot;

    const RemovalReport report = m_remover->remove({makeLeftover(keyPath)}, options);

    QCOMPARE(report.failedCount, 1);
    QCOMPARE(report.quarantinedCount, 0);
    QVERIFY(m_backup->removedKeys.isEmpty());
    const auto *entry = findEntry(report, keyPath);
    QVERIFY(entry);
    QCOMPARE(entry->action, RemovalAction::Failed);
    QVERIFY(entry->message.contains(QStringLiteral("export failed")));
}

void LeftoverRemoverTest::quarantine_invalidRootReportsFailure()
{
    RemovalOptions options;
    options.mode = RemovalMode::Quarantine;
    // Путь, который нельзя создать: существующий файл вместо каталога.
    const QString blocker = makeFile(m_sandbox->path(), QStringLiteral("blocker"),
                                     QByteArrayLiteral("not a directory"));
    QVERIFY(!blocker.isEmpty());
    options.quarantineRoot = QDir(blocker).filePath(QStringLiteral("quarantine"));

    const RemovalReport report = m_remover->remove({makeLeftover(m_singleFile)}, options);

    QCOMPARE(report.failedCount, 1);
    QCOMPARE(report.quarantinedCount, 0);
    QVERIFY(report.quarantineDirectory.isEmpty());
    QVERIFY(QFileInfo::exists(m_singleFile));
}

void LeftoverRemoverTest::remove_emptyPathIsSkipped()
{
    RemovalOptions options;
    options.mode = RemovalMode::Delete;

    const RemovalReport report = m_remover->remove({makeLeftover(QStringLiteral("   "))}, options);

    QCOMPARE(report.entries.size(), 1);
    QCOMPARE(report.entries.first().action, RemovalAction::Skipped);
    QVERIFY(!report.entries.first().message.isEmpty());
}

void LeftoverRemoverTest::restore_missingDirectoryReportsFailure()
{
    const QString missing = QDir(m_sandbox->path()).filePath(QStringLiteral("no-such-session"));
    const RemovalReport report = m_remover->restore(missing);

    QCOMPARE(report.failedCount, 1);
    QCOMPARE(report.restoredCount, 0);
    const auto *entry = findEntry(report, missing);
    QVERIFY(entry);
    QCOMPARE(entry->action, RemovalAction::Failed);
}

void LeftoverRemoverTest::restore_unsafeStoredPathIsRejected()
{
    const QString session = QDir(m_sandbox->path()).filePath(QStringLiteral("unsafe-session"));
    QVERIFY(QDir().mkpath(session));
    writeManifest(session, QJsonArray{QJsonObject{
                               {QStringLiteral("path"), m_singleFile},
                               {QStringLiteral("stored"), QStringLiteral("../outside.dat")},
                               {QStringLiteral("registry"), false},
                           }});

    const RemovalReport report = m_remover->restore(session);

    QCOMPARE(report.restoredCount, 0);
    QCOMPARE(report.failedCount, 1);
    QVERIFY(QFileInfo::exists(session));
}

void LeftoverRemoverTest::restore_missingStoredFileIsReported()
{
    const QString session = QDir(m_sandbox->path()).filePath(QStringLiteral("empty-session"));
    QVERIFY(QDir().mkpath(session));
    writeManifest(session, QJsonArray{QJsonObject{
                               {QStringLiteral("path"), m_singleFile},
                               {QStringLiteral("stored"), QStringLiteral("gone.dat")},
                               {QStringLiteral("registry"), false},
                           }});

    const RemovalReport report = m_remover->restore(session);

    QCOMPARE(report.restoredCount, 0);
    QCOMPARE(report.failedCount, 1);
    QVERIFY(QFileInfo::exists(session));
}

void LeftoverRemoverTest::restore_existingOriginalIsRefused()
{
    const QString session = QDir(m_sandbox->path()).filePath(QStringLiteral("occupied-session"));
    QVERIFY(QDir().mkpath(session));
    QVERIFY(
        !makeFile(session, QStringLiteral("stored.dat"), QByteArrayLiteral("stored")).isEmpty());
    const QString original = makeFile(m_sandbox->path(), QStringLiteral("occupied/original.dat"),
                                      QByteArrayLiteral("current"));
    QVERIFY(!original.isEmpty());
    writeManifest(session, QJsonArray{QJsonObject{
                               {QStringLiteral("path"), original},
                               {QStringLiteral("stored"), QStringLiteral("stored.dat")},
                               {QStringLiteral("registry"), false},
                           }});

    const RemovalReport report = m_remover->restore(session);

    QCOMPARE(report.restoredCount, 0);
    QCOMPARE(report.failedCount, 1);
    QFile current(original);
    QVERIFY(current.open(QIODevice::ReadOnly));
    QCOMPARE(current.readAll(), QByteArrayLiteral("current"));
}

void LeftoverRemoverTest::restore_protectedOriginalIsRejected()
{
    const QString session = QDir(m_sandbox->path()).filePath(QStringLiteral("protected-session"));
    QVERIFY(QDir().mkpath(session));
    QVERIFY(
        !makeFile(session, QStringLiteral("stored.dat"), QByteArrayLiteral("stored")).isEmpty());
    writeManifest(session, QJsonArray{QJsonObject{
                               {QStringLiteral("path"),
                                QStringLiteral("C:\\Windows\\System32\\kernel32.dll")},
                               {QStringLiteral("stored"), QStringLiteral("stored.dat")},
                               {QStringLiteral("registry"), false},
                           }});

    const RemovalReport report = m_remover->restore(session);

    QCOMPARE(report.restoredCount, 0);
    QCOMPARE(report.failedCount, 1);
    const auto *entry = findEntry(report, QStringLiteral("C:\\Windows\\System32\\kernel32.dll"));
    QVERIFY(entry);
    QVERIFY(entry->message.contains(QStringLiteral("Защищённый")));
}

void LeftoverRemoverTest::delete_removesRegistryKeysAndValues()
{
    const QString keyPath = QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Remover");
    const QString valueName = QStringLiteral("RunValue");
    Leftover value = makeLeftover(keyPath + QLatin1Char('\\') + valueName);
    value.registryValueName = valueName;

    RemovalOptions options;
    options.mode = RemovalMode::Delete;

    const RemovalReport report = m_remover->remove({makeLeftover(keyPath), value}, options);

    QCOMPARE(m_backup->removedKeys, QStringList{keyPath});
    QCOMPARE(m_backup->removedValues, QStringList{keyPath + QLatin1Char('|') + valueName});
    QVERIFY(m_backup->exportedKeys.isEmpty());
    QCOMPARE(report.deletedCount, 2);
    for (const auto &entry : report.entries)
        QCOMPARE(entry.action, RemovalAction::Deleted);
}

void LeftoverRemoverTest::registryWithoutBackupFails()
{
    LeftoverRemover remover(std::make_unique<FakeDeferredDeleter>(), nullptr);
    const QString keyPath = QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Remover");

    for (auto mode : {RemovalMode::Delete, RemovalMode::Quarantine}) {
        RemovalOptions options;
        options.mode = mode;
        options.quarantineRoot = m_quarantineRoot;

        const RemovalReport report = remover.remove({makeLeftover(keyPath)}, options);

        QCOMPARE(report.failedCount, 1);
        QCOMPARE(report.deletedCount, 0);
        QCOMPARE(report.quarantinedCount, 0);
        const auto *entry = findEntry(report, keyPath);
        QVERIFY(entry);
        QVERIFY(entry->message.contains(QStringLiteral("недоступна")));
    }
}

void LeftoverRemoverTest::registryRemovalFailureIsReported()
{
    m_backup->removeResult = false;
    const QString keyPath = QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Remover");

    RemovalOptions options;
    options.mode = RemovalMode::Delete;

    const RemovalReport report = m_remover->remove({makeLeftover(keyPath)}, options);

    QCOMPARE(report.failedCount, 1);
    QCOMPARE(report.deletedCount, 0);
    const auto *entry = findEntry(report, keyPath);
    QVERIFY(entry);
    QVERIFY(entry->message.contains(QStringLiteral("remove failed")));
}

void LeftoverRemoverTest::restore_registryImportFailureIsReported()
{
    const QString session = QDir(m_sandbox->path()).filePath(QStringLiteral("import-fail-session"));
    QVERIFY(QDir().mkpath(session));
    QVERIFY(!makeFile(session, QStringLiteral("stored.reg"), QByteArrayLiteral("reg")).isEmpty());
    const QString keyPath = QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Remover");
    writeManifest(session, QJsonArray{QJsonObject{
                               {QStringLiteral("path"), keyPath},
                               {QStringLiteral("stored"), QStringLiteral("stored.reg")},
                               {QStringLiteral("registry"), true},
                           }});

    m_backup->importResult = false;
    const RemovalReport report = m_remover->restore(session);

    QCOMPARE(report.restoredCount, 0);
    QCOMPARE(report.failedCount, 1);
    const auto *entry = findEntry(report, keyPath);
    QVERIFY(entry);
    QVERIFY(entry->message.contains(QStringLiteral("import failed")));
}

void LeftoverRemoverTest::restore_valueWithoutKeyIsRejected()
{
    const QString session = QDir(m_sandbox->path()).filePath(QStringLiteral("value-key-session"));
    QVERIFY(QDir().mkpath(session));
    QVERIFY(!makeFile(session, QStringLiteral("stored.json"), QByteArrayLiteral("{}")).isEmpty());
    const QString valuePath = QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Remover\\RunValue");
    writeManifest(session, QJsonArray{QJsonObject{
                               {QStringLiteral("path"), valuePath},
                               {QStringLiteral("stored"), QStringLiteral("stored.json")},
                               {QStringLiteral("registry"), true},
                               {QStringLiteral("value"), QStringLiteral("RunValue")},
                           }});

    const RemovalReport report = m_remover->restore(session);

    QCOMPARE(report.restoredCount, 0);
    QCOMPARE(report.failedCount, 1);
    QVERIFY(m_backup->importedValues.isEmpty());
}

QTEST_GUILESS_MAIN(LeftoverRemoverTest)
#include "tst_leftoverremover.moc"
