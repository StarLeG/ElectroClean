// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file removalexport.cpp
 * @brief Экспорт найденных остатков и текстовый журнал операции удаления.
 */

#include "removalexport.h"

#include "leftovercategory.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QXmlStreamWriter>

namespace electroclean {

namespace {

/** @brief Переводит строку интерфейса. */
QString exportText(const char *text)
{
    return QCoreApplication::translate("RemovalExport", text);
}

/**
 * @brief Переводит уверенность в стабильный ключ экспорта.
 * @param[in] confidence Оценка сопоставления.
 * @return "high", "medium" или "low".
 */
QString confidenceKey(MatchConfidence confidence)
{
    switch (confidence) {
    case MatchConfidence::High:
        return QStringLiteral("high");
    case MatchConfidence::Medium:
        return QStringLiteral("medium");
    case MatchConfidence::Low:
        return QStringLiteral("low");
    }
    return QStringLiteral("low");
}

/**
 * @brief Переводит запись программы в JSON-объект.
 * @param[in] program Установленная программа.
 * @return Объект с непустыми полями.
 */
QJsonObject programJson(const InstalledProgram &program)
{
    QJsonObject object;
    const auto put = [&object](const char *key, const QString &value) {
        if (!value.isEmpty())
            object.insert(QLatin1String(key), value);
    };
    put("name", program.name);
    put("publisher", program.publisher);
    put("version", program.version);
    put("identifier", program.identifier);
    put("installLocation", program.installLocation);
    put("registryPath", program.registryPath);
    put("source", program.source);
    return object;
}

/**
 * @brief Записывает непустое поле XML только при наличии значения.
 * @param[in,out] writer Открытый писатель XML.
 * @param[in] name Имя атрибута.
 * @param[in] value Значение.
 */
void writeOptionalAttribute(QXmlStreamWriter &writer, const char *name, const QString &value)
{
    if (!value.isEmpty())
        writer.writeAttribute(QLatin1String(name), value);
}

} // namespace

QByteArray leftoversToJson(const InstalledProgram &program, const QList<Leftover> &leftovers)
{
    QJsonArray items;
    for (const Leftover &leftover : leftovers) {
        QJsonObject item;
        item.insert(QStringLiteral("path"), leftover.path);
        item.insert(QStringLiteral("confidence"), confidenceKey(leftover.confidence));
        item.insert(QStringLiteral("category"), leftoverCategoryKey(leftoverCategory(leftover)));
        item.insert(QStringLiteral("reason"), leftover.reason);
        item.insert(QStringLiteral("related"), leftover.isRelated);
        if (!leftover.registryValueName.isEmpty())
            item.insert(QStringLiteral("registryValueName"), leftover.registryValueName);
        items.append(item);
    }

    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("electroclean-leftovers"));
    root.insert(QStringLiteral("formatVersion"), 1);
    root.insert(QStringLiteral("program"), programJson(program));
    root.insert(QStringLiteral("leftovers"), items);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

QByteArray leftoversToXml(const InstalledProgram &program, const QList<Leftover> &leftovers)
{
    QByteArray xml;
    QXmlStreamWriter writer(&xml);
    writer.setAutoFormatting(true);
    writer.writeStartDocument();
    writer.writeStartElement(QStringLiteral("electroclean-leftovers"));
    writer.writeAttribute(QStringLiteral("formatVersion"), QStringLiteral("1"));

    writer.writeStartElement(QStringLiteral("program"));
    writeOptionalAttribute(writer, "name", program.name);
    writeOptionalAttribute(writer, "publisher", program.publisher);
    writeOptionalAttribute(writer, "version", program.version);
    writeOptionalAttribute(writer, "identifier", program.identifier);
    writeOptionalAttribute(writer, "installLocation", program.installLocation);
    writeOptionalAttribute(writer, "registryPath", program.registryPath);
    writeOptionalAttribute(writer, "source", program.source);
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("leftovers"));
    writer.writeAttribute(QStringLiteral("count"), QString::number(leftovers.size()));
    for (const Leftover &leftover : leftovers) {
        writer.writeStartElement(QStringLiteral("leftover"));
        writer.writeAttribute(QStringLiteral("path"), leftover.path);
        writer.writeAttribute(QStringLiteral("confidence"), confidenceKey(leftover.confidence));
        writer.writeAttribute(QStringLiteral("category"),
                              leftoverCategoryKey(leftoverCategory(leftover)));
        writer.writeAttribute(QStringLiteral("related"), leftover.isRelated
                                                             ? QStringLiteral("true")
                                                             : QStringLiteral("false"));
        if (!leftover.registryValueName.isEmpty()) {
            writer.writeAttribute(QStringLiteral("registryValueName"), leftover.registryValueName);
        }
        writer.writeTextElement(QStringLiteral("reason"), leftover.reason);
        writer.writeEndElement();
    }
    writer.writeEndElement();

    writer.writeEndElement();
    writer.writeEndDocument();
    return xml;
}

bool saveLeftovers(const QString &filePath, const InstalledProgram &program,
                   const QList<Leftover> &leftovers, QString &error)
{
    error.clear();
    const QString suffix = QFileInfo(filePath).suffix().toLower();
    QByteArray content;
    if (suffix == QStringLiteral("json"))
        content = leftoversToJson(program, leftovers);
    else if (suffix == QStringLiteral("xml"))
        content = leftoversToXml(program, leftovers);
    else {
        error = exportText("Формат определяется по расширению .json или .xml.");
        return false;
    }

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    if (file.write(content) != content.size()) {
        error = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

QString removalActionText(RemovalAction action)
{
    switch (action) {
    case RemovalAction::Planned:
        return exportText("план");
    case RemovalAction::Quarantined:
        return exportText("карантин");
    case RemovalAction::Deleted:
        return exportText("удалено");
    case RemovalAction::Deferred:
        return exportText("после перезагрузки");
    case RemovalAction::Restored:
        return exportText("восстановлено");
    case RemovalAction::Skipped:
        return exportText("пропущено");
    case RemovalAction::Failed:
        return exportText("ошибка");
    }
    return exportText("неизвестно");
}

QString removalModeText(RemovalMode mode)
{
    switch (mode) {
    case RemovalMode::DryRun:
        return exportText("Тестовый прогон (ничего не изменяется)");
    case RemovalMode::Quarantine:
        return exportText("Карантин с возможностью восстановления");
    case RemovalMode::Delete:
        return exportText("Немедленное удаление");
    }
    return exportText("Неизвестный режим");
}

QString removalReportText(const QString &programName, const RemovalReport &report)
{
    QStringList lines;
    lines.append(exportText("Удаление программы: %1").arg(programName));
    lines.append(exportText("Режим: %1").arg(removalModeText(report.mode)));
    lines.append(exportText("Обработано записей: %1").arg(report.entries.size()));
    lines.append(exportText("План: %1, карантин: %2, удалено: %3, после перезагрузки: %4, "
                            "пропущено: %5, ошибок: %6")
                     .arg(report.plannedCount)
                     .arg(report.quarantinedCount)
                     .arg(report.deletedCount)
                     .arg(report.deferredCount)
                     .arg(report.skippedCount)
                     .arg(report.failedCount));
    if (!report.quarantineDirectory.isEmpty())
        lines.append(exportText("Карантин: %1").arg(report.quarantineDirectory));
    lines.append(QString());

    for (const RemovalLogEntry &entry : report.entries) {
        QString line = QStringLiteral("[%1] %2").arg(removalActionText(entry.action), entry.path);
        if (!entry.message.isEmpty())
            line += QStringLiteral(" — ") + entry.message;
        lines.append(line);
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace electroclean
