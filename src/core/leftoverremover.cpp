// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file leftoverremover.cpp
 * @brief Карантин, восстановление и удаление найденных остатков.
 */

#include "leftoverremover.h"

#include "protectedlocations.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>

#include <algorithm>

namespace electroclean {

namespace {

/** @brief Переводит сообщение журнала для пользователя. */
QString removerText(const char *text)
{
    return QCoreApplication::translate("LeftoverRemover", text);
}

/**
 * @brief Добавляет строку журнала и обновляет счётчик действия.
 * @param[in,out] report Отчёт операции.
 * @param[in] path Обрабатываемый путь.
 * @param[in] action Что произошло.
 * @param[in] message Объяснение.
 */
void appendEntry(RemovalReport &report, const QString &path, RemovalAction action,
                 const QString &message)
{
    report.entries.append(RemovalLogEntry{path, action, message});
    switch (action) {
    case RemovalAction::Planned:
        ++report.plannedCount;
        break;
    case RemovalAction::Quarantined:
        ++report.quarantinedCount;
        break;
    case RemovalAction::Deleted:
        ++report.deletedCount;
        break;
    case RemovalAction::Deferred:
        ++report.deferredCount;
        break;
    case RemovalAction::Restored:
        ++report.restoredCount;
        break;
    case RemovalAction::Skipped:
        ++report.skippedCount;
        break;
    case RemovalAction::Failed:
        ++report.failedCount;
        break;
    }
}

/**
 * @brief Приводит путь к ключу для отсева повторов.
 * @param[in] path Путь или ключ реестра.
 * @return Ключ без учёта регистра и различий разделителей.
 */
QString dedupKey(const QString &path)
{
    QString key = path.trimmed();
    const bool windowsLike =
        ProtectedLocations::isRegistryKey(key) ||
        (key.size() >= 2 && key.at(0).isLetter() && key.at(1) == QLatin1Char(':'));
    if (windowsLike) {
        key = key.toLower();
        key.replace(QLatin1Char('/'), QLatin1Char('\\'));
        while (key.endsWith(QLatin1Char('\\')))
            key.chop(1);
        return key;
    }

    while (key.endsWith(QLatin1Char('/')))
        key.chop(1);
    return key;
}

/**
 * @brief Возвращает карантин по умолчанию.
 * @return Каталог в локальных данных приложения либо во временном каталоге.
 */
static QString defaultQuarantineRoot()
{
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!appData.isEmpty())
        return QDir(appData).filePath(QStringLiteral("quarantine"));
    return QDir(QDir::tempPath()).filePath(QStringLiteral("electroclean-quarantine"));
}

/**
 * @brief Создаёт каталог нового карантинного сеанса.
 * @param[in] root Корень карантина.
 * @param[out] error Причина отказа.
 * @return Путь сеанса либо пустая строка.
 */
QString createSessionDirectory(const QString &root, QString &error)
{
    if (!QDir().mkpath(root)) {
        error = removerText("Не удалось создать каталог карантина.");
        return {};
    }

    const QString stamp =
        QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    QString path = QDir(root).filePath(stamp);
    int suffix = 1;
    while (QFileInfo::exists(path))
        path = QDir(root).filePath(stamp + QStringLiteral("-%1").arg(suffix++));

    if (!QDir().mkpath(path)) {
        error = removerText("Не удалось создать каталог карантина.");
        return {};
    }
    return path;
}

/**
 * @brief Делает имя безопасным для файловой системы.
 * @param[in] name Исходное имя.
 * @return Имя без запрещённых символов, не длиннее 80 символов.
 */
QString sanitizeName(const QString &name)
{
    QString result = name.trimmed();
    static const QString forbidden = QStringLiteral("<>:\"/\\|?*");
    for (qsizetype index = 0; index < result.size(); ++index) {
        const QChar character = result.at(index);
        if (character.unicode() < 0x20 || forbidden.contains(character))
            result[index] = QLatin1Char('_');
    }
    result = result.trimmed();
    while (result.endsWith(QLatin1Char('.')) || result.endsWith(QLatin1Char(' ')))
        result.chop(1);
    if (result.size() > 80)
        result.truncate(80);
    return result.isEmpty() ? QStringLiteral("item") : result;
}

/**
 * @brief Формирует имя хранения внутри карантинного сеанса.
 * @param[in] index Порядковый номер элемента.
 * @param[in] path Исходный путь или ключ.
 * @param[in] registry Признак ключа реестра.
 * @param[in] value Признак отдельного значения реестра.
 * @return Имя без разделителей, однозначное внутри сеанса.
 */
QString storedName(int index, const QString &path, bool registry, bool value)
{
    QString leaf = registry ? path.section(QLatin1Char('\\'), -1) : QFileInfo(path).fileName();
    if (leaf.isEmpty())
        leaf = QStringLiteral("item");

    const QString prefix = QStringLiteral("%1").arg(index, 4, 10, QLatin1Char('0'));
    QString stored = prefix + QLatin1Char('_') + sanitizeName(leaf);
    if (registry)
        stored += value ? QStringLiteral(".json") : QStringLiteral(".reg");
    return stored;
}

/**
 * @brief Рекурсивно копирует каталог.
 * @param[in] source Исходный каталог.
 * @param[in] destination Каталог назначения.
 * @return true при полном успехе.
 */
bool copyDirectory(const QString &source, const QString &destination)
{
    if (!QDir().mkpath(destination))
        return false;

    const QFileInfoList entries = QDir(source).entryInfoList(
        QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
        QDir::DirsFirst | QDir::Name);
    for (const QFileInfo &entry : entries) {
        const QString target = QDir(destination).filePath(entry.fileName());
        if (entry.isDir()) {
            if (!copyDirectory(entry.absoluteFilePath(), target))
                return false;
        } else if (!QFile::copy(entry.absoluteFilePath(), target)) {
            return false;
        }
    }
    return true;
}

/**
 * @brief Переносит файл или каталог в карантин.
 *
 * Сначала пробует переименование; если карантин на другом томе, копирует и
 * удаляет исходник.
 * @param[in] source Исходный путь.
 * @param[in] destination Путь внутри карантина.
 * @param[out] error Причина отказа.
 * @return true при успешном переносе.
 */
bool moveItem(const QString &source, const QString &destination, QString &error)
{
    QDir().mkpath(QFileInfo(destination).absolutePath());

    if (QFileInfo(source).isDir()) {
        if (QDir().rename(source, destination))
            return true;
        if (!copyDirectory(source, destination)) {
            error = removerText("Не удалось скопировать каталог в карантин.");
            return false;
        }
        if (!QDir(source).removeRecursively()) {
            error = removerText("Каталог скопирован, но исходный удалить не удалось.");
            return false;
        }
        return true;
    }

    if (QFile::rename(source, destination))
        return true;
    if (!QFile::copy(source, destination)) {
        error = removerText("Не удалось скопировать файл в карантин.");
        return false;
    }

    QFile sourceFile(source);
    if (!sourceFile.remove()) {
        error = sourceFile.errorString();
        QFile::remove(destination);
        return false;
    }
    return true;
}

/**
 * @brief Удаляет файл или каталог.
 * @param[in] path Удаляемый путь.
 * @param[out] error Причина отказа.
 * @return true при успешном удалении.
 */
bool removeItem(const QString &path, QString &error)
{
    if (QFileInfo(path).isDir()) {
        if (QDir(path).removeRecursively())
            return true;
        error = removerText("Не удалось удалить каталог.");
        return false;
    }

    QFile file(path);
    if (file.remove())
        return true;

    // Read-only leftover files are common; clear the attribute and retry once.
    const QFileDevice::Permissions permissions = file.permissions();
    if (!permissions.testFlag(QFileDevice::WriteUser) &&
        file.setPermissions(permissions | QFileDevice::WriteUser) && file.remove()) {
        return true;
    }

    error = file.errorString();
    return false;
}

/**
 * @brief Записывает манифест карантинного сеанса.
 * @param[in] sessionDirectory Каталог сеанса.
 * @param[in] items Описания сохранённых элементов.
 * @param[out] error Причина отказа.
 * @return true при успешной записи.
 */
bool writeManifest(const QString &sessionDirectory, const QList<QJsonObject> &items, QString &error)
{
    QJsonArray array;
    for (const QJsonObject &item : items)
        array.append(item);

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("created"),
                QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    root.insert(QStringLiteral("items"), array);

    QFile file(QDir(sessionDirectory).filePath(QStringLiteral("manifest.json")));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        error = file.errorString();
        return false;
    }
    if (file.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) < 0) {
        error = file.errorString();
        return false;
    }
    return true;
}

/**
 * @brief Читает манифест карантинного сеанса целиком.
 * @param[in] sessionDirectory Каталог сеанса.
 * @param[out] root Корень JSON манифеста.
 * @param[out] error Причина отказа.
 * @return true при успешном чтении.
 */
bool readManifestObject(const QString &sessionDirectory, QJsonObject &root, QString &error)
{
    const QString path = QDir(sessionDirectory).filePath(QStringLiteral("manifest.json"));
    QFile file(path);
    if (!file.exists()) {
        error = removerText("Манифест карантина не найден.");
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    error.clear();

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = removerText("Манифест карантина повреждён.");
        return false;
    }
    root = document.object();
    return true;
}

/**
 * @brief Читает манифест карантинного сеанса.
 * @param[in] sessionDirectory Каталог сеанса.
 * @param[out] items Описания сохранённых элементов.
 * @param[out] error Причина отказа.
 * @return true при успешном чтении.
 */
bool readManifest(const QString &sessionDirectory, QJsonArray &items, QString &error)
{
    const QString path = QDir(sessionDirectory).filePath(QStringLiteral("manifest.json"));
    QFile file(path);
    if (!file.exists()) {
        error = removerText("Манифест карантина не найден.");
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = removerText("Манифест карантина повреждён.");
        return false;
    }
    items = document.object().value(QStringLiteral("items")).toArray();
    return true;
}

/**
 * @brief Проверяет, что файл манифеста не выводит за пределы сеанса.
 * @param[in] sessionDirectory Каталог сеанса.
 * @param[in] stored Относительное имя из манифеста.
 * @return true, если путь остаётся внутри сеанса.
 */
bool isSafeStoredPath(const QString &sessionDirectory, const QString &stored)
{
    if (stored.trimmed().isEmpty())
        return false;
    const QString sessionPath = QDir::cleanPath(QDir(sessionDirectory).absolutePath());
    const QString storedPath = QDir::cleanPath(QDir(sessionDirectory).filePath(stored));
    return storedPath.startsWith(sessionPath + QLatin1Char('/'));
}

} // namespace

LeftoverRemover::LeftoverRemover(std::unique_ptr<IDeferredDeleter> deferred,
                                 std::unique_ptr<IRegistryBackup> registryBackup)
    : m_deferred(std::move(deferred)), m_registryBackup(std::move(registryBackup))
{
}

RemovalReport LeftoverRemover::remove(const QList<Leftover> &leftovers,
                                      const RemovalOptions &options)
{
    RemovalReport report;
    report.mode = options.mode;
    QSet<QString> seen;
    QList<QJsonObject> manifestItems;
    QString sessionDirectory;

    if (options.mode == RemovalMode::Quarantine) {
        const QString root = options.quarantineRoot.trimmed().isEmpty()
                                 ? LeftoverRemover::defaultQuarantineRoot()
                                 : options.quarantineRoot.trimmed();
        QString error;
        sessionDirectory = createSessionDirectory(root, error);
        if (sessionDirectory.isEmpty()) {
            appendEntry(report, root, RemovalAction::Failed, error);
            return report;
        }
        report.quarantineDirectory = sessionDirectory;
    }

    for (const Leftover &leftover : leftovers) {
        const QString path = leftover.path.trimmed();
        if (path.isEmpty()) {
            appendEntry(report, path, RemovalAction::Skipped, removerText("Путь не задан."));
            continue;
        }

        const QString key = dedupKey(path);
        if (seen.contains(key))
            continue;
        seen.insert(key);

        if (ProtectedLocations::isProtected(path)) {
            appendEntry(report, path, RemovalAction::Skipped,
                        removerText("Защищённый системный путь или ключ реестра."));
            continue;
        }

        const bool registry = ProtectedLocations::isRegistryKey(path);
        if (!registry && !QFileInfo::exists(path)) {
            appendEntry(report, path, RemovalAction::Skipped, removerText("Уже отсутствует."));
            continue;
        }

        if (options.mode == RemovalMode::DryRun) {
            appendEntry(report, path, RemovalAction::Planned, removerText("Будет удалено."));
            continue;
        }

        if (registry) {
            if (!m_registryBackup) {
                appendEntry(report, path, RemovalAction::Failed,
                            removerText("Работа с реестром недоступна."));
                continue;
            }

            const QString valueName = leftover.registryValueName.trimmed();
            const bool isValue = !valueName.isEmpty();
            const QString keyPath = isValue ? path.section(QLatin1Char('\\'), 0, -2) : path;
            if (isValue && keyPath.isEmpty()) {
                appendEntry(report, path, RemovalAction::Failed,
                            removerText("Не удалось определить ключ значения реестра."));
                continue;
            }

            QString error;
            if (options.mode == RemovalMode::Quarantine) {
                const QString stored =
                    storedName(static_cast<int>(manifestItems.size()) + 1, path, true, isValue);
                const QString storedPath = QDir(sessionDirectory).filePath(stored);
                const bool exported =
                    isValue ? m_registryBackup->exportValue(keyPath, valueName, storedPath, error)
                            : m_registryBackup->exportKey(path, storedPath, error);
                if (!exported) {
                    appendEntry(
                        report, path, RemovalAction::Failed,
                        isValue
                            ? removerText("Не удалось экспортировать значение реестра: %1")
                                  .arg(error)
                            : removerText("Не удалось экспортировать ключ реестра: %1").arg(error));
                    continue;
                }

                QJsonObject item;
                item.insert(QStringLiteral("path"), path);
                item.insert(QStringLiteral("stored"), stored);
                item.insert(QStringLiteral("registry"), true);
                if (isValue) {
                    item.insert(QStringLiteral("key"), keyPath);
                    item.insert(QStringLiteral("value"), valueName);
                }
                manifestItems.append(item);

                const bool removed = isValue
                                         ? m_registryBackup->removeValue(keyPath, valueName, error)
                                         : m_registryBackup->removeKey(path, error);
                if (!removed) {
                    appendEntry(
                        report, path, RemovalAction::Failed,
                        isValue ? removerText("Не удалось удалить значение реестра: %1").arg(error)
                                : removerText("Не удалось удалить ключ реестра: %1").arg(error));
                    continue;
                }
                appendEntry(report, path, RemovalAction::Quarantined,
                            isValue ? removerText("Значение реестра экспортировано в карантин.")
                                    : removerText("Ключ реестра экспортирован в карантин."));
                continue;
            }

            const bool removed = isValue ? m_registryBackup->removeValue(keyPath, valueName, error)
                                         : m_registryBackup->removeKey(path, error);
            if (!removed) {
                appendEntry(report, path, RemovalAction::Failed,
                            isValue
                                ? removerText("Не удалось удалить значение реестра: %1").arg(error)
                                : removerText("Не удалось удалить ключ реестра: %1").arg(error));
                continue;
            }
            appendEntry(report, path, RemovalAction::Deleted,
                        isValue ? removerText("Значение реестра удалено.")
                                : removerText("Ключ реестра удалён."));
            continue;
        }

        if (options.mode == RemovalMode::Quarantine) {
            const QString stored =
                storedName(static_cast<int>(manifestItems.size()) + 1, path, false, false);
            const QString storedPath = QDir(sessionDirectory).filePath(stored);
            QString error;
            if (!moveItem(path, storedPath, error)) {
                appendEntry(report, path, RemovalAction::Failed,
                            removerText("Не удалось переместить в карантин: %1").arg(error));
                continue;
            }

            QJsonObject item;
            item.insert(QStringLiteral("path"), path);
            item.insert(QStringLiteral("stored"), stored);
            item.insert(QStringLiteral("registry"), false);
            manifestItems.append(item);
            appendEntry(report, path, RemovalAction::Quarantined,
                        removerText("Перемещено в карантин."));
            continue;
        }

        QString error;
        if (removeItem(path, error)) {
            appendEntry(report, path, RemovalAction::Deleted, removerText("Удалено."));
            continue;
        }
        if (options.allowDeferredDeletion && m_deferred) {
            QString deferredError;
            if (m_deferred->schedule(path, deferredError)) {
                appendEntry(report, path, RemovalAction::Deferred,
                            removerText("Удаление отложено до перезагрузки."));
                continue;
            }
            appendEntry(report, path, RemovalAction::Failed,
                        removerText("Не удалось удалить: %1. Не удалось запланировать удаление: "
                                    "%2")
                            .arg(error, deferredError));
            continue;
        }
        appendEntry(report, path, RemovalAction::Failed,
                    removerText("Не удалось удалить: %1").arg(error));
    }

    if (options.mode == RemovalMode::Quarantine && !sessionDirectory.isEmpty()) {
        QString error;
        if (!writeManifest(sessionDirectory, manifestItems, error))
            appendEntry(report, sessionDirectory, RemovalAction::Failed, error);
    }
    return report;
}

RemovalReport LeftoverRemover::restore(const QString &quarantineDirectory)
{
    RemovalReport report;
    report.quarantineDirectory = quarantineDirectory;

    QJsonArray items;
    QString error;
    if (!readManifest(quarantineDirectory, items, error)) {
        appendEntry(report, quarantineDirectory, RemovalAction::Failed, error);
        return report;
    }

    bool allRestored = true;
    for (const QJsonValue &value : items) {
        const QJsonObject item = value.toObject();
        const QString original = item.value(QStringLiteral("path")).toString();
        const QString stored = item.value(QStringLiteral("stored")).toString();
        const bool registry = item.value(QStringLiteral("registry")).toBool();

        if (original.trimmed().isEmpty() || !isSafeStoredPath(quarantineDirectory, stored)) {
            appendEntry(report, original, RemovalAction::Failed,
                        removerText("Небезопасный путь в манифесте."));
            allRestored = false;
            continue;
        }
        if (ProtectedLocations::isProtected(original)) {
            appendEntry(report, original, RemovalAction::Failed,
                        removerText("Защищённый системный путь или ключ реестра."));
            allRestored = false;
            continue;
        }

        const QString storedPath = QDir(quarantineDirectory).filePath(stored);
        if (!QFileInfo::exists(storedPath)) {
            appendEntry(report, original, RemovalAction::Failed,
                        removerText("Файл карантина не найден."));
            allRestored = false;
            continue;
        }

        if (registry) {
            if (!m_registryBackup) {
                appendEntry(report, original, RemovalAction::Failed,
                            removerText("Работа с реестром недоступна."));
                allRestored = false;
                continue;
            }

            const QString registryKey = item.value(QStringLiteral("key")).toString();
            const QString registryValue = item.value(QStringLiteral("value")).toString();
            const bool isValue = !registryValue.isEmpty();
            if (isValue) {
                if (registryKey.isEmpty() || !m_registryBackup->importValue(storedPath, error)) {
                    appendEntry(
                        report, original, RemovalAction::Failed,
                        removerText("Не удалось восстановить значение реестра: %1").arg(error));
                    allRestored = false;
                    continue;
                }
                appendEntry(report, original, RemovalAction::Restored,
                            removerText("Значение реестра восстановлено."));
                continue;
            }

            if (!m_registryBackup->importKey(storedPath, error)) {
                appendEntry(report, original, RemovalAction::Failed,
                            removerText("Не удалось восстановить ключ реестра: %1").arg(error));
                allRestored = false;
                continue;
            }
            appendEntry(report, original, RemovalAction::Restored,
                        removerText("Ключ реестра восстановлен."));
            continue;
        }

        if (QFileInfo::exists(original)) {
            appendEntry(report, original, RemovalAction::Failed,
                        removerText("Исходный путь уже существует."));
            allRestored = false;
            continue;
        }
        if (!QDir().mkpath(QFileInfo(original).absolutePath())) {
            appendEntry(report, original, RemovalAction::Failed,
                        removerText("Не удалось создать каталог назначения."));
            allRestored = false;
            continue;
        }
        if (!moveItem(storedPath, original, error)) {
            appendEntry(report, original, RemovalAction::Failed,
                        removerText("Не удалось восстановить: %1").arg(error));
            allRestored = false;
            continue;
        }
        appendEntry(report, original, RemovalAction::Restored, removerText("Восстановлено."));
    }

    if (allRestored && !QDir(quarantineDirectory).removeRecursively()) {
        appendEntry(report, quarantineDirectory, RemovalAction::Failed,
                    removerText("Не удалось удалить каталог карантина."));
    }
    return report;
}

QList<QString> LeftoverRemover::sessions(const QString &quarantineRoot)
{
    const QString root = quarantineRoot.trimmed().isEmpty()
                             ? LeftoverRemover::defaultQuarantineRoot()
                             : quarantineRoot.trimmed();
    QList<QString> directories;

    QDir directory(root);
    directory.setFilter(QDir::Dirs | QDir::NoDotAndDotDot);
    directory.setSorting(QDir::Name);
    const QFileInfoList entries = directory.entryInfoList();
    for (const QFileInfo &entry : entries) {
        if (entry.isSymLink())
            continue;
        // Сеанс узнаётся по манифесту: посторонние каталоги в корне не показываем.
        if (!QFileInfo::exists(
                QDir(entry.absoluteFilePath()).filePath(QStringLiteral("manifest.json")))) {
            continue;
        }
        directories.append(entry.absoluteFilePath());
    }
    // Имена сеансов начинаются с UTC-времени, поэтому обратный порядок даёт
    // новые первыми даже для сеансов, созданных в одну миллисекунду.
    std::reverse(directories.begin(), directories.end());
    return directories;
}

QuarantineSession LeftoverRemover::describe(const QString &quarantineDirectory)
{
    QuarantineSession session;
    session.directory = QDir::cleanPath(quarantineDirectory);

    QJsonObject root;
    QString error;
    if (!readManifestObject(session.directory, root, error)) {
        session.error = error;
        return session;
    }

    session.created =
        QDateTime::fromString(root.value(QStringLiteral("created")).toString(), Qt::ISODateWithMs);
    session.manifestValid = true;

    const QJsonArray items = root.value(QStringLiteral("items")).toArray();
    for (const QJsonValue &value : items) {
        const QJsonObject object = value.toObject();
        QuarantineItem item;
        item.path = object.value(QStringLiteral("path")).toString();
        item.stored = object.value(QStringLiteral("stored")).toString();
        item.registry = object.value(QStringLiteral("registry")).toBool();
        item.registryKey = object.value(QStringLiteral("key")).toString();
        item.registryValue = object.value(QStringLiteral("value")).toString();
        if (!item.registry) {
            const QFileInfo stored(QDir(session.directory).filePath(item.stored));
            if (stored.exists())
                item.sizeBytes = stored.isDir() ? 0 : stored.size();
            item.quarantinedAt = stored.exists() ? stored.lastModified() : QDateTime();
        }
        session.items.append(item);
    }
    return session;
}

QString LeftoverRemover::defaultQuarantineRoot()
{
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!appData.isEmpty())
        return QDir(appData).filePath(QStringLiteral("quarantine"));
    return QDir(QDir::tempPath()).filePath(QStringLiteral("electroclean-quarantine"));
}

} // namespace electroclean
