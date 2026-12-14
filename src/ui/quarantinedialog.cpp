// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file quarantinedialog.cpp
 * @brief Окно просмотра карантина и восстановления удалённых остатков.
 */

#include "quarantinedialog.h"

#include "removalexport.h"
#include "platforminterfaces.h"

#ifdef Q_OS_WIN
#include "removalbackends.h"
#endif

#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace electroclean {

namespace {

/**
 * @brief Форматирует размер в удобных единицах.
 * @param[in] bytes Размер в байтах.
 * @return Строка вида «1,2 МиБ».
 */
QString formatSize(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

/**
 * @brief Описывает вид сохранённого элемента.
 * @param[in] item Элемент манифеста.
 * @return Подпись для списка содержимого.
 */
QString itemKind(const QuarantineItem &item)
{
    if (item.registry) {
        return item.registryValue.isEmpty() ? QuarantineDialog::tr("Ключ реестра")
                                            : QuarantineDialog::tr("Значение реестра");
    }
    // Каталоги в манифесте не отличаются от файлов; размер у каталога равен нулю.
    if (item.sizeBytes == 0)
        return QuarantineDialog::tr("Файл или каталог");
    return QuarantineDialog::tr("Файл");
}

} // namespace

QuarantineDialog::QuarantineDialog(QWidget *parent) : QDialog(parent)
{
#ifdef Q_OS_WIN
    m_ownedRemover = std::make_unique<LeftoverRemover>(std::make_unique<WindowsDeferredDeleter>(),
                                                       std::make_unique<WindowsRegistryBackup>());
#else
    m_ownedRemover = std::make_unique<LeftoverRemover>();
#endif
    m_remover = m_ownedRemover.get();
    m_quarantineRoot = LeftoverRemover::defaultQuarantineRoot();
    initialize();
}

QuarantineDialog::QuarantineDialog(LeftoverRemover *remover, const QString &quarantineRoot,
                                   QWidget *parent)
    : QDialog(parent), m_remover(remover),
      m_quarantineRoot(quarantineRoot.trimmed().isEmpty() ? LeftoverRemover::defaultQuarantineRoot()
                                                          : quarantineRoot.trimmed())
{
    initialize();
}

QuarantineDialog::~QuarantineDialog()
{
    if (m_restoreWatcher != nullptr && m_restoreWatcher->isRunning())
        m_restoreWatcher->waitForFinished();
}

void QuarantineDialog::initialize()
{
    setObjectName(QStringLiteral("quarantineDialog"));
    setWindowTitle(tr("Карантин"));
    resize(900, 560);

    m_restoreWatcher = new QFutureWatcher<RemovalReport>(this);
    connect(m_restoreWatcher, &QFutureWatcher<RemovalReport>::finished, this,
            &QuarantineDialog::onRestoreFinished);

    buildUi();
    reload();
}

void QuarantineDialog::buildUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);

    auto *hint = new QLabel(tr("Удалённые остатки хранятся в карантине и могут быть возвращены "
                               "на исходные места. Сеанс исчезает из списка, когда всё в нём "
                               "восстановлено."),
                            this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *splitter = new QSplitter(Qt::Horizontal, this);

    m_sessionList = new QListWidget(splitter);
    m_sessionList->setObjectName(QStringLiteral("sessionList"));
    m_sessionList->setMinimumWidth(220);
    connect(m_sessionList, &QListWidget::currentRowChanged, this,
            &QuarantineDialog::showSelectedSession);
    splitter->addWidget(m_sessionList);

    auto *detail = new QWidget(splitter);
    auto *detailLayout = new QVBoxLayout(detail);
    detailLayout->setContentsMargins(0, 0, 0, 0);
    m_sessionHint = new QLabel(detail);
    m_sessionHint->setObjectName(QStringLiteral("sessionHint"));
    m_sessionHint->setWordWrap(true);
    detailLayout->addWidget(m_sessionHint);

    m_itemView = new QPlainTextEdit(detail);
    m_itemView->setObjectName(QStringLiteral("itemView"));
    m_itemView->setReadOnly(true);
    m_itemView->setLineWrapMode(QPlainTextEdit::NoWrap);
    detailLayout->addWidget(m_itemView, 1);
    splitter->addWidget(detail);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);

    layout->addWidget(splitter, 1);

    auto *buttons = new QHBoxLayout;
    m_refreshButton = new QPushButton(tr("Обновить"), this);
    m_refreshButton->setObjectName(QStringLiteral("refreshSessions"));
    connect(m_refreshButton, &QPushButton::clicked, this, &QuarantineDialog::reload);
    m_openFolderButton = new QPushButton(tr("Открыть каталог сеанса"), this);
    m_openFolderButton->setObjectName(QStringLiteral("openSessionFolder"));
    connect(m_openFolderButton, &QPushButton::clicked, this, &QuarantineDialog::openSelectedFolder);
    m_restoreButton = new QPushButton(tr("Восстановить сеанс…"), this);
    m_restoreButton->setObjectName(QStringLiteral("restoreSession"));
    m_restoreButton->setDefault(true);
    connect(m_restoreButton, &QPushButton::clicked, this, &QuarantineDialog::restoreSelected);
    buttons->addWidget(m_refreshButton);
    buttons->addWidget(m_openFolderButton);
    buttons->addStretch();
    buttons->addWidget(m_restoreButton);

    auto *closeBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(closeBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    buttons->addWidget(closeBox);
    layout->addLayout(buttons);
}

void QuarantineDialog::closeEvent(QCloseEvent *event)
{
    if (m_restoreRunning) {
        event->ignore();
        return;
    }
    QDialog::closeEvent(event);
}

void QuarantineDialog::reload()
{
    const QString previous = selectedDirectory();
    m_sessionList->clear();

    const QList<QString> directories = LeftoverRemover::sessions(m_quarantineRoot);
    for (const QString &directory : directories) {
        const QuarantineSession session = LeftoverRemover::describe(directory);
        const QString name = QDir(directory).dirName();
        auto *item = new QListWidgetItem(
            tr("%1 — элементов: %2").arg(name).arg(session.items.size()), m_sessionList);
        item->setData(Qt::UserRole, directory);
        if (session.created.isValid()) {
            item->setToolTip(
                tr("Создан: %1")
                    .arg(QLocale().toString(session.created.toLocalTime(), QLocale::ShortFormat)));
        }
    }

    if (m_sessionList->count() == 0) {
        m_sessionHint->setText(tr("Карантин пуст."));
        m_itemView->clear();
    } else {
        const qsizetype row = directories.indexOf(previous);
        m_sessionList->setCurrentRow(row >= 0 ? int(row) : 0);
    }
    updateActions();
}

QString QuarantineDialog::selectedDirectory() const
{
    const QListWidgetItem *item = m_sessionList->currentItem();
    return item != nullptr ? item->data(Qt::UserRole).toString() : QString();
}

void QuarantineDialog::showSelectedSession()
{
    const QString directory = selectedDirectory();
    if (directory.isEmpty()) {
        m_sessionHint->setText(m_sessionList->count() == 0 ? tr("Карантин пуст.") : QString());
        m_itemView->clear();
        updateActions();
        return;
    }

    const QuarantineSession session = LeftoverRemover::describe(directory);
    if (!session.manifestValid) {
        m_sessionHint->setText(tr("Манифест сеанса не прочитан: %1").arg(session.error));
        m_itemView->clear();
        updateActions();
        return;
    }

    qint64 fileBytes = 0;
    int fileCount = 0;
    int registryCount = 0;
    QStringList lines;
    for (const QuarantineItem &item : session.items) {
        if (item.registry)
            ++registryCount;
        else {
            ++fileCount;
            fileBytes += item.sizeBytes;
        }
    }
    m_sessionHint->setText(tr("Файлов и каталогов: %1 (%2), записей реестра: %3.")
                               .arg(fileCount)
                               .arg(formatSize(fileBytes))
                               .arg(registryCount));

    for (const QuarantineItem &item : session.items) {
        QString line = QStringLiteral("[%1] %2").arg(itemKind(item), item.path);
        if (!item.registry && item.sizeBytes > 0)
            line += QStringLiteral(" — ") + formatSize(item.sizeBytes);
        lines.append(line);
    }
    m_itemView->setPlainText(lines.join(QLatin1Char('\n')));
    updateActions();
}

void QuarantineDialog::updateActions()
{
    const bool hasSelection = !selectedDirectory().isEmpty() && !m_restoreRunning;
    if (m_restoreButton != nullptr)
        m_restoreButton->setEnabled(hasSelection && m_remover != nullptr);
    if (m_openFolderButton != nullptr)
        m_openFolderButton->setEnabled(!selectedDirectory().isEmpty());
    if (m_refreshButton != nullptr)
        m_refreshButton->setEnabled(!m_restoreRunning);
    if (m_sessionList != nullptr)
        m_sessionList->setEnabled(!m_restoreRunning);
}

void QuarantineDialog::restoreSelected()
{
    if (m_restoreRunning || m_remover == nullptr)
        return;
    const QString directory = selectedDirectory();
    if (directory.isEmpty())
        return;

    const QuarantineSession session = LeftoverRemover::describe(directory);
    if (!session.manifestValid) {
        QMessageBox::warning(this, tr("Карантин"),
                             tr("Манифест сеанса не прочитан: %1").arg(session.error));
        return;
    }
    if (session.items.isEmpty()) {
        QMessageBox::information(this, tr("Карантин"), tr("В сеансе нет элементов."));
        return;
    }

    const auto answer =
        QMessageBox::question(this, tr("Восстановление из карантина"),
                              tr("Вернуть на исходные места элементов: %1?\n\n"
                                 "Если исходный путь уже занят, элемент останется в карантине.")
                                  .arg(session.items.size()),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    m_restoreRunning = true;
    m_restoringDirectory = directory;
    m_restoreButton->setText(tr("Восстановление…"));
    updateActions();

    LeftoverRemover *remover = m_remover;
    m_restoreWatcher->setFuture(
        QtConcurrent::run([remover, directory] { return remover->restore(directory); }));
}

void QuarantineDialog::onRestoreFinished()
{
    const RemovalReport report = m_restoreWatcher->result();
    m_restoreRunning = false;
    m_restoreButton->setText(tr("Восстановить сеанс…"));

    QStringList failed;
    for (const RemovalLogEntry &entry : report.entries) {
        if (entry.action == RemovalAction::Failed)
            failed.append(QStringLiteral("%1 — %2").arg(entry.path, entry.message));
    }

    QString text = tr("Восстановлено: %1.").arg(report.restoredCount);
    const qsizetype remaining = report.entries.size() - report.restoredCount;
    if (remaining > 0)
        text += tr("\nОсталось в карантине: %1.").arg(remaining);
    m_itemView->setPlainText(removalReportText(m_restoringDirectory, report));

    m_restoringDirectory.clear();
    reload();

    if (failed.isEmpty()) {
        QMessageBox::information(this, tr("Карантин"), text);
    } else {
        QMessageBox::warning(
            this, tr("Карантин"),
            text + tr("\n\nНе удалось восстановить:\n%1").arg(failed.join(QLatin1Char('\n'))));
    }
}

void QuarantineDialog::openSelectedFolder()
{
    const QString directory = selectedDirectory();
    if (directory.isEmpty())
        return;
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory))) {
        QMessageBox::warning(this, tr("Карантин"), tr("Не удалось открыть каталог карантина."));
    }
}

} // namespace electroclean
