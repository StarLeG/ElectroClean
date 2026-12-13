// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file main.cpp
 * @brief Точка входа графического приложения.
 */

#include "aboutdialog.h"
#include "mainwindow.h"
#include "actionlogger.h"
#include "projectinfo.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QLocale>
#include <QSettings>
#include <QTranslator>
#include <QTemporaryDir>
#include <QTimer>

namespace {

/**
 * @brief Подключает перевод интерфейса.
 *
 * Язык берётся из настроек, а если он не выбран — из языка системы. Исходные
 * строки написаны по-русски, поэтому для русского перевод не нужен.
 */
void installTranslator()
{
    QSettings settings;
    const QString configured = settings.value(QStringLiteral("language")).toString();
    const QString language = configured.isEmpty() ? QLocale::system().name().left(2) : configured;

    if (language == QStringLiteral("ru"))
        return;

    auto *translator = new QTranslator(qApp);
    const QString translationFile = QStringLiteral("electroclean_%1").arg(language);
    if (translator->load(translationFile, QStringLiteral(":/i18n")))
        QApplication::installTranslator(translator);
}

} // namespace

/**
 * @brief Запускает приложение.
 * @param[in] argc Число аргументов командной строки.
 * @param[in] argv Аргументы командной строки.
 * @return Код возврата цикла событий.
 */
int main(int argc, char *argv[])
{
    QApplication application(argc, argv);

    const electroclean::ProjectInfo info = electroclean::projectInfo();
    QApplication::setOrganizationName(info.authorName);
    QApplication::setOrganizationDomain(QStringLiteral("electroman.by"));
    QApplication::setApplicationName(info.applicationName);
    QApplication::setApplicationVersion(info.version);

    // Портативный режим: рядом с exe лежит portable.flag — настройки хранятся
    // в папке программы, а не в реестре или профиле пользователя.
    const QString portableFlag =
        QApplication::applicationDirPath() + QStringLiteral("/portable.flag");
    if (QFile::exists(portableFlag)) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                           QApplication::applicationDirPath());
    }

    // Скрытый ключ для проверки: открыть окно «О программе» без главного окна.
    // В обычном запуске его нет, из интерфейса он не вызывается.
    QCommandLineParser parser;
    QCommandLineOption aboutOption(QStringLiteral("about"),
                                   QStringLiteral("Открыть окно «О программе» и выйти."));
    aboutOption.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOption(aboutOption);
    QCommandLineOption checkStartup(QStringLiteral("check-startup"));
    checkStartup.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOption(checkStartup);
    parser.parse(QApplication::arguments());

    /** Пробный запуск не трогает журнал и настройки пользователя. */
    if (parser.isSet(checkStartup)) {
        QTemporaryDir directory;
        if (!directory.isValid() || !parser.isSet(aboutOption))
            return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        QSettings().setValue(QStringLiteral("language"), QStringLiteral("en"));
        installTranslator();
        electroclean::AboutDialog dialog;
        dialog.show();
        QTimer::singleShot(0, &dialog, [&dialog] {
            QApplication::exit(dialog.isVisible() && dialog.windowTitle() == QStringLiteral("About")
                                   ? 0
                                   : 1);
        });
        return QApplication::exec();
    }

    installTranslator();
    ActionLogger::instance().init();
    if (parser.isSet(aboutOption)) {
        electroclean::AboutDialog dialog;
        dialog.show();
        return QApplication::exec();
    }

    electroclean::MainWindow window;
    window.show();

    return QApplication::exec();
}
