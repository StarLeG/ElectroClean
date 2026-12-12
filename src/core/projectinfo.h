// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file projectinfo.h
 * @brief Единый источник сведений о проекте: автор, ссылки, реквизиты поддержки.
 *
 * @note Все данные о проекте собраны здесь, чтобы окно «О программе», README и
 *       прочие места не дублировали их. Версия берётся из CMake (project()), а не
 *       задаётся в коде. Неизвестные на сегодня сведения оставлены пустыми и
 *       помечены как требующие уточнения — они не выдуманы.
 */

#ifndef ELECTROCLEAN_CORE_PROJECTINFO_H
#define ELECTROCLEAN_CORE_PROJECTINFO_H

#include <QString>
#include <QStringList>

namespace electroclean {

/**
 * @brief Сведения о проекте и его авторе.
 *
 * Структура только для чтения: значения заданы константами, владения ресурсами
 * нет.
 */
struct ProjectInfo
{
    QString applicationName; /**< Отображаемое имя приложения. */
    QString version;         /**< Версия MAJOR.MINOR.PATCH. */
    QString description;     /**< Краткое описание назначения. */
    QString license;         /**< SPDX-идентификатор лицензии проекта. */
    QString homepageUrl;     /**< Адрес репозитория. */

    QString authorName;  /**< Имя автора. */
    QString authorRole;  /**< Форма деятельности автора. */
    QString authorAbout; /**< Описание автора; пусто, пока не задано автором. */
    QString startYear;   /**< Год начала разработки; пусто, пока не задан. */

    QString email;    /**< Контактная почта. */
    QString telegram; /**< Имя в Telegram, включая символ @. */

    QStringList authorSites; /**< Сайты автора и его проектов. */

    QString issuesUrl;   /**< Страница сообщений об ошибках. */
    QString releasesUrl; /**< Страница релизов, источник проверки обновлений. */
};

/**
 * @brief Реквизиты добровольной поддержки разработки.
 *
 * Показываются только на вкладке «Поддержать» и в README. Перед оплатой
 * реквизиты следует сверять с официальной страницей проекта.
 */
struct SupportDetails
{
    QString yooMoneyWallet; /**< Номер кошелька ЮMoney. */
    QString yooMoneyUrl;    /**< Ссылка на перевод через ЮMoney. */

    QString webMoneyUrl;    /**< Ссылка на перевод через WebMoney. */
    QString webMoneyBotUrl; /**< Ссылка на бота WebMoney для перевода. */

    QString belarusIban;     /**< IBAN для пополнения счёта в Беларуси. */
    QString belarusIbanPath; /**< Путь в ЕРИП до пополнения этого счёта. */

    QString sberPhone;         /**< Номер телефона для перевода клиентам Сбер Банка. */
    QString sberRecipientNote; /**< Напоминание проверить имя получателя перед оплатой. */
};

/**
 * @brief Возвращает сведения о проекте.
 * @return Заполненная структура; поля, которые ещё не заданы автором, пусты.
 */
ProjectInfo projectInfo();

/**
 * @brief Возвращает реквизиты поддержки проекта.
 * @return Заполненная структура реквизитов.
 */
SupportDetails supportDetails();

} // namespace electroclean

#endif
