// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file main.cpp
 * @brief Точка входа консольного режима electroclean-cli.
 *
 * На этапе каркаса поддерживает только --help и --version. Команды list,
 * uninstall, scan и остальные появятся на этапе CLI.
 */

#include "projectinfo.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QTextStream>

/**
 * @brief Разбирает аргументы и печатает справку или версию.
 * @param[in] argc Число аргументов командной строки.
 * @param[in] argv Аргументы командной строки.
 * @return 0 при успешном разборе, иначе код ошибки разбора.
 */
int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);

    const electroclean::ProjectInfo info = electroclean::projectInfo();
    QCoreApplication::setApplicationName(QStringLiteral("electroclean-cli"));
    QCoreApplication::setApplicationVersion(info.version);

    QCommandLineParser parser;
    parser.setApplicationDescription(info.description);
    parser.addHelpOption();
    parser.addVersionOption();
    parser.process(application);

    QTextStream out(stdout);
    out << QCoreApplication::applicationName() << " " << info.version << "\n";
    out << info.description << "\n";
    return 0;
}
