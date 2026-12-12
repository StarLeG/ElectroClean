// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_projectinfo.cpp
 * @brief Проверка единого источника сведений о проекте.
 */

#include "aboutdialog.h"
#include "projectinfo.h"

#include <QLabel>
#include <QTabWidget>

#include <QtTest>

class ProjectInfoTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Версия состоит ровно из трёх числовых компонент. */
    void versionHasThreeComponents();

    /** @brief Обязательные сведения заполнены, а ещё не заданные — пусты. */
    void requiredFieldsAreFilled();

    /** @brief Реквизиты поддержки не пусты. */
    void supportDetailsAreFilled();

    /** @brief Окно «О программе» содержит все вкладки и реквизиты. */
    void aboutDialogShowsAllTabs();
};

void ProjectInfoTest::versionHasThreeComponents()
{
    const electroclean::ProjectInfo info = electroclean::projectInfo();

    const QStringList components = info.version.split(QLatin1Char('.'));
    QCOMPARE(components.size(), 3);

    for (const QString &component : components) {
        bool ok = false;
        component.toInt(&ok);
        QVERIFY(ok);
    }
}

void ProjectInfoTest::requiredFieldsAreFilled()
{
    const electroclean::ProjectInfo info = electroclean::projectInfo();

    QVERIFY(!info.applicationName.isEmpty());
    QVERIFY(!info.authorName.isEmpty());
    QVERIFY(!info.email.isEmpty());
    QVERIFY(info.homepageUrl.startsWith(QStringLiteral("https://")));
    QCOMPARE(info.authorSites.size(), 3);

    // Эти сведения автор ещё не задал, и тест закрепляет, что вместо них не
    // подставлен выдуманный текст.
    QVERIFY(info.authorAbout.isEmpty());
    QVERIFY(info.startYear.isEmpty());
}

void ProjectInfoTest::supportDetailsAreFilled()
{
    const electroclean::SupportDetails support = electroclean::supportDetails();

    QVERIFY(!support.yooMoneyWallet.isEmpty());
    QVERIFY(support.yooMoneyUrl.contains(support.yooMoneyWallet));
    QVERIFY(!support.belarusIban.isEmpty());
    QVERIFY(!support.sberPhone.isEmpty());
}

void ProjectInfoTest::aboutDialogShowsAllTabs()
{
    electroclean::AboutDialog dialog;
    dialog.show();

    auto *tabs = dialog.findChild<QTabWidget *>();
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->count(), 5);

    // Весь видимый текст всех вкладок собирается в одну строку, чтобы проверить
    // присутствие сведений, не завися от того, на какой вкладке они лежат.
    QString visibleText;
    const auto labels = dialog.findChildren<QLabel *>();
    for (const QLabel *label : labels)
        visibleText += label->text();

    const electroclean::ProjectInfo info = electroclean::projectInfo();
    QVERIFY(visibleText.contains(info.applicationName));
    QVERIFY(visibleText.contains(info.version));
    QVERIFY(visibleText.contains(info.email));

    const electroclean::SupportDetails support = electroclean::supportDetails();
    QVERIFY(visibleText.contains(support.yooMoneyWallet));
    QVERIFY(visibleText.contains(support.belarusIban));
    QVERIFY(visibleText.contains(support.sberPhone));
}

QTEST_MAIN(ProjectInfoTest)
#include "tst_projectinfo.moc"
