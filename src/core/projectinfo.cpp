// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file projectinfo.cpp
 * @brief Реализация единого источника сведений о проекте.
 */

#include "projectinfo.h"

#include "electroclean_projectinfo.h"

namespace electroclean {

namespace {

/** @brief Адрес репозитория проекта. */
const QString repositoryUrl = QStringLiteral("https://github.com/StarLeG/ElectroClean");

} // namespace

ProjectInfo projectInfo()
{
    ProjectInfo info;

    info.applicationName = QStringLiteral(ELECTROCLEAN_APPLICATION_NAME);
    info.version = QStringLiteral(ELECTROCLEAN_VERSION_STRING);
    info.description =
        QStringLiteral("Деинсталлятор с глубокой очисткой остатков, монитором установки "
                       "и менеджером автозапуска");
    info.license = QStringLiteral("GPL-3.0-or-later");
    info.homepageUrl = QStringLiteral(ELECTROCLEAN_HOMEPAGE_URL);

    info.authorName = QStringLiteral("Олег Старинский");
    info.authorRole = QStringLiteral("ИП");
    // Описание автора и год начала автор ещё не задал — оставляем пустыми,
    // а не подставляем догадку.
    info.authorAbout = QString();
    info.startYear = QString();

    info.email = QStringLiteral("info@electroman.by");
    info.telegram = QStringLiteral("@ElectroManBY");

    info.authorSites = QStringList{QStringLiteral("https://modbustoolkit.electroman.by"),
                                   QStringLiteral("https://electroman.by"),
                                   QStringLiteral("https://bp-diary.electroman.by/")};

    info.issuesUrl = repositoryUrl + QStringLiteral("/issues");
    info.releasesUrl = repositoryUrl + QStringLiteral("/releases");

    return info;
}

SupportDetails supportDetails()
{
    SupportDetails support;

    support.yooMoneyWallet = QStringLiteral("4100119514684342");
    support.yooMoneyUrl = QStringLiteral("https://yoomoney.ru/to/4100119514684342");

    support.webMoneyUrl = QStringLiteral("https://pay.web.money/d/1kji");
    support.webMoneyBotUrl = QStringLiteral("https://t.me/WebMoneyWalletBot/donate?startapp=1kji");

    support.belarusIban = QStringLiteral("BY18 BPSB 3014 F000 0000 1164 7609");
    support.belarusIbanPath =
        QStringLiteral("ЕРИП → Банковские, финансовые услуги → Банки, НКФО → Сбер Банк → "
                       "Пополнение счета с картой");

    support.sberPhone = QStringLiteral("+375 29 714-28-82");
    support.sberRecipientNote = QStringLiteral("Перед оплатой проверьте имя получателя.");

    return support;
}

} // namespace electroclean
