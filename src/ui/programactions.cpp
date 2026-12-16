// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file programactions.cpp
 * @brief Контекстное меню, копирование и свойства установленных программ.
 */

#include "programactions.h"

#include "programfilterproxy.h"
#include "programlistmodel.h"
#include "removalwizarddialog.h"
#ifdef Q_OS_WIN
#include "registrysoftwarecatalog.h"
#endif

#include <algorithm>

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QScrollArea>
#include <QTableView>
#include <QVBoxLayout>

namespace electroclean {

namespace {

/** @brief Сведения для окна свойств и копирования в одном и том же порядке. */
using Details = QList<QPair<QString, QString>>;

/**
 * @brief Собирает доступные поля, не подменяя неизвестные размеры и даты нулями.
 * @param[in] program Выбранная программа.
 * @return Пары «название — значение».
 */
Details details(const InstalledProgram &program)
{
    Details fields{
        {ProgramActions::tr("Название"), program.name},
        {ProgramActions::tr("Издатель"), program.publisher},
        {ProgramActions::tr("Версия"), program.version},
        {ProgramActions::tr("Разрядность"), program.architecture},
        {ProgramActions::tr("Размер"),
         program.sizeBytes > 0 ? QLocale().formattedDataSize(program.sizeBytes) : QString()},
        {ProgramActions::tr("Дата установки"), program.installDate.toString(Qt::ISODate)},
        {ProgramActions::tr("Путь установки"), program.installLocation},
        {ProgramActions::tr("Источник"), program.source},
        {ProgramActions::tr("Идентификатор"), program.identifier},
        {ProgramActions::tr("Ключ реестра"), program.registryPath},
        {ProgramActions::tr("Команда удаления"), program.uninstallString},
        {ProgramActions::tr("Отслежено"),
         program.isTracked ? ProgramActions::tr("Да") : ProgramActions::tr("Нет")}};
    fields.removeIf([](const auto &field) { return field.second.isEmpty(); });
    return fields;
}

/**
 * @brief Выбирает отдельное поле для копирования.
 * @param[in] program Запись каталога.
 * @param[in] field Суффикс команды меню.
 * @return Значение поля или полный набор сведений.
 */
QString fieldText(const InstalledProgram &program, const QString &field)
{
    if (field == QStringLiteral("Name"))
        return program.name;
    if (field == QStringLiteral("Version"))
        return program.version;
    if (field == QStringLiteral("Publisher"))
        return program.publisher;
    if (field == QStringLiteral("Path"))
        return program.installLocation;
    if (field == QStringLiteral("Command"))
        return program.uninstallString;
    QStringList lines;
    const auto fields = details(program);
    for (const auto &entry : fields)
        lines.append(entry.first + QStringLiteral(": ") + entry.second);
    return lines.join(QLatin1Char('\n'));
}

/** @brief Отбирает ключи, поддерживаемые платформой.
 * @param[in] path Путь к записи каталога.
 * @return true для допустимых ключей Uninstall.
 */
bool validProgramKey(const QString &path)
{
#ifdef Q_OS_WIN
    return RegistrySoftwareCatalog::isProgramKey(path);
#else
    Q_UNUSED(path)
    return false;
#endif
}

} // namespace

ProgramActions::ProgramActions(QTableView *table, ProgramFilterProxy *proxy,
                               ProgramListModel *model, IPlatformBackend *backend)
    : QObject(table), m_table(table), m_proxy(proxy), m_model(model), m_backend(backend),
      m_menu(new QMenu(table))
{
    m_menu->setObjectName(QStringLiteral("programContextMenu"));
    const auto command = [this](const QString &id, const QString &label) {
        auto *action = m_menu->addAction(label);
        action->setObjectName(id);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        m_table->addAction(action);
        return action;
    };
    m_uninstall = command(QStringLiteral("actionUninstall"), tr("Удалить…"));
    m_uninstall->setShortcut(QKeySequence(Qt::Key_Delete));
    connect(m_uninstall, &QAction::triggered, this,
            [this] { removePrograms(BatchMode::Uninstall); });
    m_forceUninstall =
        command(QStringLiteral("actionForceUninstall"), tr("Принудительно удалить…"));
    m_forceUninstall->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Delete));
    connect(m_forceUninstall, &QAction::triggered, this,
            [this] { removePrograms(BatchMode::Force); });
    m_removeRecords =
        command(QStringLiteral("actionRemoveRecords"), tr("Удалить только записи из списка…"));
    connect(m_removeRecords, &QAction::triggered, this,
            [this] { removePrograms(BatchMode::Records); });
    m_menu->addSeparator();
    m_folder = command(QStringLiteral("actionFolder"), tr("Открыть папку установки"));
    m_registry = command(QStringLiteral("actionRegistry"), tr("Открыть в редакторе реестра"));
    connect(m_folder, &QAction::triggered, this, &ProgramActions::openFolder);
    connect(m_registry, &QAction::triggered, this, &ProgramActions::openRegistry);
    m_menu->addSeparator();
    m_copy = m_menu->addMenu(tr("Копировать"));
    const Details copyFields{{QStringLiteral("Name"), tr("Название")},
                             {QStringLiteral("Version"), tr("Версию")},
                             {QStringLiteral("Publisher"), tr("Издателя")},
                             {QStringLiteral("Path"), tr("Путь установки")},
                             {QStringLiteral("Command"), tr("Команду удаления")},
                             {QStringLiteral("All"), tr("Все сведения")}};
    for (const auto &entry : copyFields) {
        auto *action = m_copy->addAction(entry.second);
        action->setObjectName(QStringLiteral("actionCopy") + entry.first);
        action->setData(entry.first);
        if (entry.first == QStringLiteral("All")) {
            action->setShortcut(QKeySequence::Copy);
            action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            m_table->addAction(action);
        }
        connect(action, &QAction::triggered, this, [this, action] {
            const QString text = selectionText(action->data().toString());
            if (!text.isEmpty())
                QApplication::clipboard()->setText(text);
        });
    }
    m_menu->addSeparator();
    m_search = command(QStringLiteral("actionSearchOnline"), tr("Поиск в интернете"));
    connect(m_search, &QAction::triggered, this, [this] {
        const auto programs = selection();
        if (programs.size() == 1 && !QDesktopServices::openUrl(searchUrl(programs.first().name)))
            QMessageBox::warning(m_table, tr("Поиск"), tr("Не удалось открыть браузер."));
    });
    m_properties = command(QStringLiteral("actionProperties"), tr("Свойства…"));
    m_properties->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Return));
    connect(m_properties, &QAction::triggered, this, &ProgramActions::showProperties);
    connect(table, &QTableView::doubleClicked, this, &ProgramActions::showProperties);
    table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(table, &QTableView::customContextMenuRequested, this, [this](const QPoint &point) {
        const auto index = m_table->indexAt(point);
        if (!index.isValid())
            return;
        if (!m_table->selectionModel()->isSelected(index))
            m_table->selectRow(index.row());
        m_menu->popup(m_table->viewport()->mapToGlobal(point));
    });
    connect(table->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            &ProgramActions::updateActions);
    connect(proxy, &QAbstractItemModel::modelReset, this, &ProgramActions::updateActions);
    updateActions();
}

QList<InstalledProgram> ProgramActions::selection() const
{
    auto rows = m_table->selectionModel()->selectedRows();
    std::sort(rows.begin(), rows.end(), [](const QModelIndex &left, const QModelIndex &right) {
        return left.row() < right.row();
    });
    QList<InstalledProgram> programs;
    for (const auto &row : std::as_const(rows)) {
        if (auto program = m_model->programAt(m_proxy->mapToSource(row).row()))
            programs.append(*program);
    }
    return programs;
}

void ProgramActions::updateActions()
{
    const auto programs = selection();
    const bool single = programs.size() == 1;
    m_uninstall->setEnabled(BatchRemoval(programs, BatchMode::Uninstall).hasWork());
    m_forceUninstall->setEnabled(BatchRemoval(programs, BatchMode::Force).hasWork());
    m_removeRecords->setEnabled(
        BatchRemoval(programs, BatchMode::Records, validProgramKey).hasWork());
    m_properties->setEnabled(single);
    m_folder->setEnabled(single && !programs.first().installLocation.isEmpty());
    m_registry->setEnabled(single && !programs.first().registryPath.isEmpty());
    m_search->setEnabled(single);
    m_copy->setEnabled(!programs.isEmpty());
    const auto actions = m_copy->actions();
    for (auto *action : actions) {
        const auto field = action->data().toString();
        action->setEnabled(
            std::any_of(programs.cbegin(), programs.cend(), [&field](const auto &program) {
                return field == QStringLiteral("All") || !fieldText(program, field).isEmpty();
            }));
    }
}

QString ProgramActions::selectionText(const QString &field) const
{
    const auto programs = selection();
    QStringList rows;
    for (const auto &program : programs)
        rows.append(fieldText(program, field));
    return rows.join(field.isEmpty() || field == QStringLiteral("All") ? QStringLiteral("\n\n")
                                                                       : QStringLiteral("\n"));
}

QUrl ProgramActions::searchUrl(const QString &name)
{
    const QByteArray address =
        QByteArrayLiteral("https://www.google.com/search?q=") + QUrl::toPercentEncoding(name);
    return QUrl::fromEncoded(address);
}

void ProgramActions::openFolder()
{
    const auto programs = selection();
    if (programs.size() != 1)
        return;
    const auto path = QDir::fromNativeSeparators(programs.first().installLocation);
    if (!QDir::isAbsolutePath(path) || path.startsWith(QStringLiteral("//")) ||
        !QFileInfo(path).isDir() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        QMessageBox::warning(m_table, tr("Папка установки"),
                             tr("Не удалось открыть каталог программы."));
}

void ProgramActions::removePrograms(BatchMode mode)
{
    BatchRemoval batch(selection(), mode, validProgramKey);
    if (!batch.hasWork())
        return;

    RemovalWizardDialog dialog(std::move(batch), m_table);
    dialog.exec();
    if (dialog.programListChanged())
        emit programListChanged();
}

void ProgramActions::openRegistry()
{
    const auto programs = selection();
    if (programs.size() != 1 || programs.first().registryPath.isEmpty())
        return;
    if (QMessageBox::question(m_table, tr("Редактор реестра"),
                              tr("Открыть ключ программы в редакторе реестра? Windows может "
                                 "запросить права администратора для запуска редактора."),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes)
        return;
    if (!m_backend->openRegistryKey(programs.first().registryPath))
        QMessageBox::warning(m_table, tr("Редактор реестра"),
                             tr("Не удалось открыть ключ программы."));
}

void ProgramActions::showProperties()
{
    const auto programs = selection();
    if (programs.size() != 1)
        return;
    const auto &program = programs.first();
    auto *dialog = new QDialog(m_table);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName(QStringLiteral("programProperties"));
    dialog->setWindowTitle(tr("Свойства: %1").arg(program.name));
    auto *layout = new QVBoxLayout(dialog);
    auto *scroll = new QScrollArea(dialog);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *body = new QWidget(scroll);
    auto *form = new QFormLayout;
    body->setLayout(form);
    scroll->setWidget(body);
    const auto fields = details(program);
    for (const auto &field : fields) {
        auto *value = new QLabel(body);
        value->setTextFormat(Qt::PlainText);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        value->setWordWrap(true);
        value->setText(field.second);
        form->addRow(field.first + QLatin1Char(':'), value);
    }
    layout->addWidget(scroll);
    auto *buttons = new QDialogButtonBox(dialog);
    buttons->addButton(tr("Закрыть"), QDialogButtonBox::RejectRole);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog->resize(580, 420);
    dialog->open();
}

} // namespace electroclean
