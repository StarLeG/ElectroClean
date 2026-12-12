// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file aboutdialog.cpp
 * @brief Реализация окна «О программе».
 */

#include "aboutdialog.h"

#include "projectinfo.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace electroclean {

namespace {

/**
 * @brief Подпись, открывающая ссылку по щелчку.
 * @param[in] url Адрес, который нужно открыть.
 * @param[in] text Видимый текст; по умолчанию совпадает с адресом.
 * @return Созданная подпись. Владение остаётся у вызывающего.
 */
QLabel *linkLabel(const QString &url, const QString &text = QString())
{
    auto *label = new QLabel;
    const QString visible = text.isEmpty() ? url : text;
    label->setText(QStringLiteral("<a href=\"%1\">%2</a>").arg(url, visible));
    label->setTextInteractionFlags(Qt::TextBrowserInteraction);
    label->setOpenExternalLinks(true);
    return label;
}

/**
 * @brief Подпись с переносом длинного текста.
 * @param[in] text Показываемый текст.
 * @return Созданная подпись. Владение остаётся у вызывающего.
 */
QLabel *wrappingLabel(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

} // namespace

AboutDialog::AboutDialog(QWidget *parent) : QDialog(parent)
{
    setObjectName(QStringLiteral("aboutDialog"));
    setWindowTitle(tr("О программе"));
    buildUi();
    resize(560, 460);
}

void AboutDialog::buildUi()
{
    const ProjectInfo info = projectInfo();
    const SupportDetails support = supportDetails();

    auto *tabs = new QTabWidget(this);
    tabs->setObjectName(QStringLiteral("aboutTabs"));

    // --- О программе -------------------------------------------------------
    auto *aboutPage = new QWidget;
    auto *aboutLayout = new QVBoxLayout(aboutPage);
    auto *titleLabel = new QLabel(QStringLiteral("<h2>%1</h2>").arg(info.applicationName));
    titleLabel->setObjectName(QStringLiteral("aboutTitleLabel"));
    aboutLayout->addWidget(titleLabel);
    aboutLayout->addWidget(wrappingLabel(tr("Версия %1").arg(info.version)));
    aboutLayout->addWidget(wrappingLabel(info.description));
    aboutLayout->addWidget(
        wrappingLabel(tr("Программа бесплатна, в том числе для коммерческого использования. "
                         "Все функции открыты, телеметрия и аналитика отсутствуют.")));
    aboutLayout->addWidget(linkLabel(info.homepageUrl, tr("Репозиторий проекта")));
    aboutLayout->addStretch();
    tabs->addTab(aboutPage, tr("О программе"));

    // --- Разработчик --------------------------------------------------------
    auto *authorPage = new QWidget;
    auto *authorForm = new QFormLayout(authorPage);
    authorForm->addRow(tr("Автор"), new QLabel(info.authorName));
    authorForm->addRow(tr("Деятельность"), new QLabel(info.authorRole));

    // Описание автора и год начала ещё не заданы — показываем пометку, а не
    // придуманный текст.
    authorForm->addRow(tr("О себе"), wrappingLabel(info.authorAbout.isEmpty()
                                                       ? tr("Описание будет добавлено позже.")
                                                       : info.authorAbout));

    authorForm->addRow(tr("Почта"),
                       linkLabel(QStringLiteral("mailto:%1").arg(info.email), info.email));
    authorForm->addRow(tr("Telegram"),
                       linkLabel(QStringLiteral("https://t.me/ElectroManBY"), info.telegram));

    auto *sitesBox = new QGroupBox(tr("Сайты"));
    // Компоновка принадлежит группе: конструктор с родителем передаёт владение,
    // а clang-tidy этого не отслеживает и предупреждает на строке, где группа
    // уходит в форму.
    auto *sitesLayout = new QVBoxLayout(sitesBox);
    for (const QString &site : info.authorSites)
        sitesLayout->addWidget(linkLabel(site));
    // NOLINTNEXTLINE(clang-analyzer-cplusplus.NewDeleteLeaks)
    authorForm->addRow(sitesBox);

    authorForm->addRow(tr("Обратная связь"), linkLabel(info.issuesUrl, tr("Сообщить о проблеме")));
    tabs->addTab(authorPage, tr("Разработчик"));

    // --- Лицензия -----------------------------------------------------------
    auto *licensePage = new QWidget;
    auto *licenseLayout = new QVBoxLayout(licensePage);
    licenseLayout->addWidget(
        wrappingLabel(tr("Программа распространяется под лицензией GNU GPL версии 3 или новее "
                         "(GPL-3.0-or-later).")));
    licenseLayout->addWidget(
        wrappingLabel(tr("Qt используется под лицензией LGPLv3 и поставляется в виде динамических "
                         "библиотек. Тексты лицензий Qt входят в поставку, в каталог licenses.")));
    licenseLayout->addWidget(
        wrappingLabel(tr("Товарные знаки CrystalIDEA и Uninstall Tool принадлежат их владельцам. "
                         "Этот проект их не использует и с ними не связан.")));
    licenseLayout->addStretch();
    tabs->addTab(licensePage, tr("Лицензия"));

    // --- Поддержать ----------------------------------------------------------
    auto *supportPage = new QWidget;
    auto *supportLayout = new QVBoxLayout(supportPage);
    supportLayout->addWidget(
        wrappingLabel(tr("Программа бесплатна и останется такой. Если она сэкономила вам время — "
                         "можно поддержать разработку. Платить не обязательно.")));

    auto *yooMoneyBox = new QGroupBox(tr("ЮMoney"));
    auto *yooMoneyLayout = new QVBoxLayout(yooMoneyBox);
    yooMoneyLayout->addWidget(new QLabel(support.yooMoneyWallet));
    auto *copyYooMoney = new QPushButton(tr("Копировать номер"));
    copyYooMoney->setObjectName(QStringLiteral("copyYooMoneyButton"));
    connect(copyYooMoney, &QPushButton::clicked, this,
            [this, wallet = support.yooMoneyWallet] { copyToClipboard(wallet); });
    yooMoneyLayout->addWidget(copyYooMoney);
    yooMoneyLayout->addWidget(linkLabel(support.yooMoneyUrl, tr("Перевести через ЮMoney")));
    supportLayout->addWidget(yooMoneyBox);

    auto *webMoneyBox = new QGroupBox(tr("WebMoney"));
    auto *webMoneyLayout = new QVBoxLayout(webMoneyBox);
    webMoneyLayout->addWidget(linkLabel(support.webMoneyUrl, tr("Перевести через WebMoney")));
    webMoneyLayout->addWidget(linkLabel(support.webMoneyBotUrl, tr("Бот WebMoney")));
    supportLayout->addWidget(webMoneyBox);

    auto *ibanBox = new QGroupBox(tr("Беларусь, пополнение счёта по IBAN"));
    auto *ibanLayout = new QVBoxLayout(ibanBox);
    ibanLayout->addWidget(wrappingLabel(support.belarusIban));
    auto *copyIban = new QPushButton(tr("Копировать IBAN"));
    copyIban->setObjectName(QStringLiteral("copyIbanButton"));
    connect(copyIban, &QPushButton::clicked, this,
            [this, iban = support.belarusIban] { copyToClipboard(iban); });
    ibanLayout->addWidget(copyIban);
    ibanLayout->addWidget(wrappingLabel(support.belarusIbanPath));
    supportLayout->addWidget(ibanBox);

    auto *sberBox = new QGroupBox(tr("Клиентам Сбер Банка, в том числе из РФ"));
    auto *sberLayout = new QVBoxLayout(sberBox);
    sberLayout->addWidget(
        wrappingLabel(tr("Перевод по номеру телефона: %1").arg(support.sberPhone)));
    auto *copyPhone = new QPushButton(tr("Копировать номер"));
    copyPhone->setObjectName(QStringLiteral("copyPhoneButton"));
    connect(copyPhone, &QPushButton::clicked, this,
            [this, phone = support.sberPhone] { copyToClipboard(phone); });
    sberLayout->addWidget(copyPhone);
    sberLayout->addWidget(wrappingLabel(support.sberRecipientNote));
    supportLayout->addWidget(sberBox);

    supportLayout->addWidget(
        wrappingLabel(tr("Также помогает: сообщения об ошибках, протоколы и логи, переводы "
                         "интерфейса, рассказ коллегам.")));
    supportLayout->addWidget(
        wrappingLabel(tr("Реквизиты всегда сверяйте с официальной страницей проекта.")));
    supportLayout->addStretch();
    tabs->addTab(supportPage, tr("Поддержать"));

    // --- Qt ------------------------------------------------------------------
    auto *qtPage = new QWidget;
    auto *qtLayout = new QVBoxLayout(qtPage);
    qtLayout->addWidget(
        wrappingLabel(tr("Программа построена на Qt %1, который распространяется под лицензией "
                         "LGPLv3.")
                          .arg(QStringLiteral(QT_VERSION_STR))));
    qtLayout->addWidget(linkLabel(QStringLiteral("https://download.qt.io"), tr("Исходный код Qt")));
    auto *aboutQtButton = new QPushButton(tr("О Qt"));
    aboutQtButton->setObjectName(QStringLiteral("aboutQtButton"));
    connect(aboutQtButton, &QPushButton::clicked, qApp, &QApplication::aboutQt);
    qtLayout->addWidget(aboutQtButton);
    qtLayout->addStretch();
    tabs->addTab(qtPage, tr("Qt"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    layout->addWidget(buttons);
}

void AboutDialog::copyToClipboard(const QString &text) const
{
    QApplication::clipboard()->setText(text);
}

} // namespace electroclean
