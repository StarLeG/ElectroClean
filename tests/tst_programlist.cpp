// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_programlist.cpp
 * @brief Проверка разбора записей реестра, модели списка и фильтра.
 */

#include "programfilterproxy.h"
#include "programlistmodel.h"
#include "uninstallkeyreader.h"

#include <QtTest>

class ProgramListTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Обычная запись попадает в группу приложений с разобранными полями. */
    void readsRegularApplication();

    /** @brief Запись без отображаемого имени пропускается. */
    void skipsEntryWithoutName();

    /** @brief Признак SystemComponent скрывает запись, сохраняя флаг компонента. */
    void classifiesSystemComponent();

    /** @brief Пакет драйверов считается системным, хотя помечен как обычная запись. */
    void classifiesDriverPackageAsSystem();

    /** @brief Запись без команды удаления и без пометки компонента считается скрытой. */
    void classifiesEntryWithoutUninstallAsHidden();

    /** @brief Размер переводится из килобайтов реестра в байты. */
    void convertsEstimatedSizeToBytes();

    /** @brief Значки не переносятся между версиями списка. */
    void icons_resetAndRejectInvalidRows()
    {
        electroclean::ProgramListModel model;
        electroclean::InstalledProgram program;
        program.isTracked = true;
        model.setDefaultIcons(QStringLiteral("default"), QStringLiteral("tracked"));
        model.setPrograms({program});
        const auto first = model.index(0, 0);
        QCOMPARE(first.data(Qt::DecorationRole).toString(), QStringLiteral("default"));
        QCOMPARE(model.index(0, static_cast<int>(electroclean::ProgramColumn::Tracked))
                     .data(Qt::DecorationRole)
                     .toString(),
                 QStringLiteral("tracked"));
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        model.setProgramIcon(-1, QStringLiteral("wrong"));
        model.setProgramIcon(1, QStringLiteral("wrong"));
        model.setProgramIcon(0, QVariant());
        QCOMPARE(changed.count(), 0);
        model.setProgramIcon(0, QStringLiteral("program"));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(first.data(Qt::DecorationRole).toString(), QStringLiteral("program"));
        model.setPrograms({program});
        QCOMPARE(model.index(0, 0).data(Qt::DecorationRole).toString(), QStringLiteral("default"));
    }

    /** @brief Неверный размер не переполняет qint64; индекс значка сохраняется. */
    void registry_overflowAndDisplayIcon()
    {
        const QMap<QString, QString> values{
            {QStringLiteral("DisplayName"), QStringLiteral("Update")},
            {QStringLiteral("EstimatedSize"), QStringLiteral("9223372036854775807")},
            {QStringLiteral("DisplayIcon"), QStringLiteral("  C:/Test/icon.dll,-5 ")},
        };
        const auto program = electroclean::programFromUninstallValues(
            QStringLiteral("KB12345"), values, QStringLiteral("x86"));
        QVERIFY(program.has_value());
        QCOMPARE(program->sizeBytes, 0);
        QCOMPARE(program->iconPath, QStringLiteral("C:/Test/icon.dll,-5"));
        QCOMPARE(program->group, electroclean::ProgramGroup::System);
    }

    /** @brief Фильтр сужает список по мере ввода и не трогает другие группы. */
    void filterNarrowsByTextAndGroup();

    /** @brief Сортировка по размеру идёт по числу байтов, а не по тексту. */
    void sortsSizeNumerically();
};

void ProgramListTest::readsRegularApplication()
{
    const QMap<QString, QString> values{
        {QStringLiteral("DisplayName"), QStringLiteral("Заметный Редактор")},
        {QStringLiteral("Publisher"), QStringLiteral("Пример")},
        {QStringLiteral("DisplayVersion"), QStringLiteral("2.4.1")},
        {QStringLiteral("InstallLocation"), QStringLiteral("C:/Apps/Editor")},
        {QStringLiteral("UninstallString"), QStringLiteral("C:/Apps/Editor/uninstall.exe")},
        {QStringLiteral("InstallDate"), QStringLiteral("20240315")},
    };

    const std::optional<electroclean::InstalledProgram> program =
        electroclean::programFromUninstallValues(QStringLiteral("{GUID}"), values,
                                                 QStringLiteral("x64"));

    QVERIFY(program.has_value());
    QCOMPARE(program->identifier, QStringLiteral("{GUID}"));
    QCOMPARE(program->name, QStringLiteral("Заметный Редактор"));
    QCOMPARE(program->publisher, QStringLiteral("Пример"));
    QCOMPARE(program->version, QStringLiteral("2.4.1"));
    QCOMPARE(program->installLocation, QStringLiteral("C:/Apps/Editor"));
    QCOMPARE(program->installDate, QDate(2024, 3, 15));
    QCOMPARE(program->architecture, QStringLiteral("x64"));
    QCOMPARE(program->group, electroclean::ProgramGroup::Applications);
    QVERIFY(!program->isSystemComponent);
}

void ProgramListTest::skipsEntryWithoutName()
{
    const QMap<QString, QString> values{
        {QStringLiteral("Publisher"), QStringLiteral("Кто-то")},
    };

    const std::optional<electroclean::InstalledProgram> program =
        electroclean::programFromUninstallValues(QStringLiteral("NoName"), values,
                                                 QStringLiteral("x64"));

    QVERIFY(!program.has_value());
}

void ProgramListTest::classifiesDriverPackageAsSystem()
{
    const QMap<QString, QString> values{
        {QStringLiteral("DisplayName"),
         QStringLiteral("Windows Driver Package - Vendor (device) Ports (1.0)")},
        {QStringLiteral("UninstallString"), QStringLiteral("drvinst.exe /u")},
    };

    const std::optional<electroclean::InstalledProgram> program =
        electroclean::programFromUninstallValues(QStringLiteral("Driver"), values,
                                                 QStringLiteral("x64"));

    QVERIFY(program.has_value());
    QCOMPARE(program->group, electroclean::ProgramGroup::System);
}

void ProgramListTest::classifiesSystemComponent()
{
    const QMap<QString, QString> values{
        {QStringLiteral("DisplayName"), QStringLiteral("Среда выполнения")},
        {QStringLiteral("SystemComponent"), QStringLiteral("1")},
    };

    const std::optional<electroclean::InstalledProgram> program =
        electroclean::programFromUninstallValues(QStringLiteral("Runtime"), values,
                                                 QStringLiteral("x64"));

    QVERIFY(program.has_value());
    QCOMPARE(program->group, electroclean::ProgramGroup::Hidden);
    QVERIFY(program->isSystemComponent);
}

void ProgramListTest::classifiesEntryWithoutUninstallAsHidden()
{
    const QMap<QString, QString> values{
        {QStringLiteral("DisplayName"), QStringLiteral("Запись без удаления")},
    };

    const std::optional<electroclean::InstalledProgram> program =
        electroclean::programFromUninstallValues(QStringLiteral("NoUninstall"), values,
                                                 QStringLiteral("x86"));

    QVERIFY(program.has_value());
    QCOMPARE(program->group, electroclean::ProgramGroup::Hidden);
    QVERIFY(!program->isSystemComponent);
}

void ProgramListTest::convertsEstimatedSizeToBytes()
{
    const QMap<QString, QString> values{
        {QStringLiteral("DisplayName"), QStringLiteral("Большая Программа")},
        {QStringLiteral("EstimatedSize"), QStringLiteral("2048")},
    };

    const std::optional<electroclean::InstalledProgram> program =
        electroclean::programFromUninstallValues(QStringLiteral("Big"), values,
                                                 QStringLiteral("x64"));

    QVERIFY(program.has_value());
    QCOMPARE(program->sizeBytes, static_cast<qint64>(2048) * 1024);
}

void ProgramListTest::filterNarrowsByTextAndGroup()
{
    electroclean::InstalledProgram editor;
    editor.name = QStringLiteral("Заметный Редактор");
    editor.publisher = QStringLiteral("Пример");
    editor.version = QStringLiteral("1.0");
    editor.group = electroclean::ProgramGroup::Applications;

    electroclean::InstalledProgram player;
    player.name = QStringLiteral("Проигрыватель");
    player.publisher = QStringLiteral("Другой");
    player.version = QStringLiteral("3.2");
    player.group = electroclean::ProgramGroup::Applications;

    electroclean::InstalledProgram update;
    update.name = QStringLiteral("Обновление Редактора");
    update.group = electroclean::ProgramGroup::System;

    electroclean::ProgramListModel model;
    model.setPrograms({editor, player, update});

    electroclean::ProgramFilterProxy proxy;
    proxy.setSourceModel(&model);

    QCOMPARE(proxy.rowCount(), 2);

    proxy.setFilterText(QStringLiteral("редактор"));
    QCOMPARE(proxy.rowCount(), 1);

    // Текст совпал бы и с обновлением, но оно в другой группе и не показывается.
    proxy.setGroup(electroclean::ProgramGroup::System);
    QCOMPARE(proxy.rowCount(), 1);
    const QModelIndex onlyRow = proxy.index(0, static_cast<int>(electroclean::ProgramColumn::Name));
    QCOMPARE(proxy.data(onlyRow).toString(), QStringLiteral("Обновление Редактора"));

    proxy.setFilterText(QString());
    proxy.setGroup(electroclean::ProgramGroup::Applications);
    QCOMPARE(proxy.rowCount(), 2);
}

void ProgramListTest::sortsSizeNumerically()
{
    electroclean::InstalledProgram small;
    small.name = QStringLiteral("Маленькая");
    small.sizeBytes = 2 * 1024;
    small.group = electroclean::ProgramGroup::Applications;

    electroclean::InstalledProgram large;
    large.name = QStringLiteral("Большая");
    large.sizeBytes = 20 * 1024 * 1024;
    large.group = electroclean::ProgramGroup::Applications;

    electroclean::ProgramListModel model;
    model.setPrograms({small, large});

    electroclean::ProgramFilterProxy proxy;
    proxy.setSourceModel(&model);
    proxy.sort(static_cast<int>(electroclean::ProgramColumn::Size), Qt::DescendingOrder);

    const QModelIndex firstName =
        proxy.index(0, static_cast<int>(electroclean::ProgramColumn::Name));
    QCOMPARE(proxy.data(firstName).toString(), QStringLiteral("Большая"));
}

QTEST_MAIN(ProgramListTest)
#include "tst_programlist.moc"
