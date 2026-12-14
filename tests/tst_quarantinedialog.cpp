// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_quarantinedialog.cpp
 * @brief Проверка окна карантина: список сеансов, содержимое и восстановление.
 */

#include "quarantinedialog.h"

#include "leftoverremover.h"

#include <QTemporaryDir>
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopedPointer>

namespace electroclean {

/** @brief Проверяет сеансы карантина и возврат элементов на исходные места. */
class QuarantineDialogTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Подготавливает карантин с двумя сеансами. */
    void init();
    /** @brief Убирает песочницу теста. */
    void cleanup();

    /** @brief Окно показывает пустой карантин. */
    void emptyQuarantine_showsHint();
    /** @brief Список сеансов заполняется и новые идут первыми. */
    void sessions_areListedNewestFirst();
    /** @brief Содержимое сеанса показывается без изменений на диске. */
    void content_describesItemsWithoutRestoring();
    /** @brief Восстановление возвращает файл и оставляет пустой сеанс удалённым. */
    void restore_movesFilesBackAndDropsSession();
    /** @brief Занятый исходный путь оставляет элемент в карантине. */
    void restore_keepsItemWhenTargetExists();
    /** @brief Повреждённый манифест не восстанавливается и не удаляется. */
    void restore_refusesBrokenManifest();

private:
    /** @brief Создаёт сеанс карантина с одним файлом известного содержимого. */
    void createSession(const QString &stamp, const QString &originalPath, const QString &content);

    std::unique_ptr<QTemporaryDir> m_directory; /**< Песочница теста. */
    std::unique_ptr<LeftoverRemover> m_remover; /**< Слой удаления без бэкендов платформы. */
    QString m_quarantineRoot;                   /**< Корень карантина в песочнице. */
};

void QuarantineDialogTest::init()
{
    m_directory = std::make_unique<QTemporaryDir>();
    QVERIFY(m_directory->isValid());
    m_quarantineRoot = m_directory->filePath(QStringLiteral("quarantine"));
    QVERIFY(QDir().mkpath(m_quarantineRoot));
    m_remover = std::make_unique<LeftoverRemover>();
}

void QuarantineDialogTest::cleanup()
{
    m_remover.reset();
    m_directory.reset();
}

void QuarantineDialogTest::createSession(const QString &stamp, const QString &originalPath,
                                         const QString &content)
{
    const QString directory = QDir(m_quarantineRoot).filePath(stamp);
    QVERIFY(QDir().mkpath(QDir(directory).filePath(QStringLiteral("items"))));

    const QString stored = QStringLiteral("items/0001-app.dat");
    QFile storedFile(QDir(directory).filePath(stored));
    QVERIFY(storedFile.open(QIODevice::WriteOnly));
    storedFile.write(content.toUtf8());
    storedFile.close();

    const QString manifest =
        QStringLiteral(R"({"version":1,"created":"2026-01-02T10:20:30.000Z","items":)"
                       R"([{"path":"%1","stored":"%2","registry":false}]})")
            .arg(originalPath, stored);
    QFile manifestFile(QDir(directory).filePath(QStringLiteral("manifest.json")));
    QVERIFY(manifestFile.open(QIODevice::WriteOnly));
    manifestFile.write(manifest.toUtf8());
    manifestFile.close();
}

void QuarantineDialogTest::emptyQuarantine_showsHint()
{
    QuarantineDialog dialog(m_remover.get(), m_quarantineRoot);
    QCOMPARE(dialog.findChild<QListWidget *>(QStringLiteral("sessionList"))->count(), 0);
    QCOMPARE(dialog.findChild<QLabel *>(QStringLiteral("sessionHint"))->text(),
             QStringLiteral("Карантин пуст."));
}

void QuarantineDialogTest::sessions_areListedNewestFirst()
{
    createSession(QStringLiteral("20260101-120000-000"), QStringLiteral("first.dat"),
                  QStringLiteral("first"));
    createSession(QStringLiteral("20260102-120000-000"), QStringLiteral("second.dat"),
                  QStringLiteral("second"));

    QuarantineDialog dialog(m_remover.get(), m_quarantineRoot);
    auto *list = dialog.findChild<QListWidget *>(QStringLiteral("sessionList"));
    QCOMPARE(list->count(), 2);
    QCOMPARE(list->item(0)->data(Qt::UserRole).toString(),
             QDir(m_quarantineRoot).filePath(QStringLiteral("20260102-120000-000")));
    QCOMPARE(list->currentRow(), 0);
}

void QuarantineDialogTest::content_describesItemsWithoutRestoring()
{
    const QString original = m_directory->filePath(QStringLiteral("Vendor App/app.dat"));
    const QString session = QDir(m_quarantineRoot).filePath(QStringLiteral("20260102-120000-000"));
    createSession(QStringLiteral("20260102-120000-000"), original, QStringLiteral("payload"));

    QuarantineDialog dialog(m_remover.get(), m_quarantineRoot);
    const QString shown =
        dialog.findChild<QPlainTextEdit *>(QStringLiteral("itemView"))->toPlainText();
    QVERIFY(shown.contains(original));
    QVERIFY(!QFileInfo::exists(original));
    QVERIFY(QFileInfo::exists(QDir(session).filePath(QStringLiteral("items/0001-app.dat"))));
}

void QuarantineDialogTest::restore_movesFilesBackAndDropsSession()
{
    const QString original = m_directory->filePath(QStringLiteral("Vendor App/app.dat"));
    const QString session = QDir(m_quarantineRoot).filePath(QStringLiteral("20260102-120000-000"));
    createSession(QStringLiteral("20260102-120000-000"), original, QStringLiteral("payload"));
    QVERIFY(!QFileInfo::exists(original));

    QuarantineDialog dialog(m_remover.get(), m_quarantineRoot);
    const RemovalReport report = m_remover->restore(session);
    QCOMPARE(report.restoredCount, 1);
    QCOMPARE(report.failedCount, 0);
    QVERIFY(QFileInfo::exists(original));
    QVERIFY(!QFileInfo::exists(session));

    QFile restored(original);
    QVERIFY(restored.open(QIODevice::ReadOnly));
    QCOMPARE(restored.readAll(), QByteArrayLiteral("payload"));
}

void QuarantineDialogTest::restore_keepsItemWhenTargetExists()
{
    const QString original = m_directory->filePath(QStringLiteral("Vendor App/app.dat"));
    QVERIFY(QDir().mkpath(QFileInfo(original).absolutePath()));
    QFile occupied(original);
    QVERIFY(occupied.open(QIODevice::WriteOnly));
    occupied.close();

    const QString session = QDir(m_quarantineRoot).filePath(QStringLiteral("20260102-120000-000"));
    createSession(QStringLiteral("20260102-120000-000"), original, QStringLiteral("payload"));
    const RemovalReport report = m_remover->restore(session);
    QCOMPARE(report.restoredCount, 0);
    QCOMPARE(report.failedCount, 1);
    // Сеанс остаётся на месте: восстанавливать из него ещё есть что.
    QVERIFY(QFileInfo::exists(session));
}

void QuarantineDialogTest::restore_refusesBrokenManifest()
{
    const QString directory =
        QDir(m_quarantineRoot).filePath(QStringLiteral("20260102-120000-000"));
    QVERIFY(QDir().mkpath(directory));
    QFile broken(QDir(directory).filePath(QStringLiteral("manifest.json")));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    broken.write("{ это не json");
    broken.close();

    QuarantineDialog dialog(m_remover.get(), m_quarantineRoot);
    const QuarantineSession session = LeftoverRemover::describe(directory);
    QVERIFY(!session.manifestValid);
    QVERIFY(!session.error.isEmpty());

    LeftoverRemover plain;
    QuarantineDialog brokenDialog(&plain, m_quarantineRoot);
    QVERIFY(brokenDialog.findChild<QLabel *>(QStringLiteral("sessionHint"))
                ->text()
                .startsWith(QStringLiteral("Манифест")));

    // Восстановление по повреждённому манифесту не проходит и ничего не удаляет.
    const RemovalReport report = m_remover->restore(directory);
    QCOMPARE(report.restoredCount, 0);
    QCOMPARE(report.failedCount, 1);
}

} // namespace electroclean

QTEST_MAIN(electroclean::QuarantineDialogTest)

#include "tst_quarantinedialog.moc"
