// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_programlist.cpp
 * @brief Проверка разбора записей реестра, модели списка и фильтра.
 */

#include "programfilterproxy.h"
#include "programlistmodel.h"
#include "uninstallkeyreader.h"

#include <QAbstractItemModelTester>
#include <QLocale>
#include <QtTest>

/** @brief Проверяет разбор записей и контракт табличной модели с прокси-фильтром. */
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

    /** @brief Заголовки, формат отображения и исходные значения для сортировки. */
    void model_allColumnsExposeExpectedValues();

    /** @brief У пустой строки нет выдуманных дат и размеров; модель плоская. */
    void model_boundariesAndUnknownFields();

    /** @brief Повтор эквивалентного фильтра не меняет число строк и не сбрасывает модель. */
    void filter_matchesVersionAndIgnoresRedundantChanges();

    /** @brief Набор столбцов с разными типами сравнения. */
    void sort_usesColumnType_data();
    /** @brief Прямая и обратная сортировка меняют порядок строк только в прокси. */
    void sort_usesColumnType();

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

void ProgramListTest::model_allColumnsExposeExpectedValues()
{
    using electroclean::ProgramColumn;
    electroclean::InstalledProgram program;
    program.name = QStringLiteral("Редактор");
    program.publisher = QStringLiteral("Издательство");
    program.version = QStringLiteral("2.8");
    program.sizeBytes = 5LL * 1024 * 1024 * 1024;
    program.installDate = QDate(2024, 2, 29);
    program.installLocation = QStringLiteral("C:/Tools");
    program.architecture = QStringLiteral("x64");
    program.isTracked = true;

    electroclean::ProgramListModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    QVERIFY(reset.isValid());
    model.setPrograms({program});
    QCOMPARE(reset.count(), 1);
    const QStringList headers{QStringLiteral("Имя"),         QStringLiteral("Издатель"),
                              QStringLiteral("Версия"),      QStringLiteral("Размер"),
                              QStringLiteral("Установлена"), QStringLiteral("Путь установки"),
                              QStringLiteral("Разрядность"), QStringLiteral("Отслежено")};
    const QStringList visible{program.name,
                              program.publisher,
                              program.version,
                              QLocale().formattedDataSize(program.sizeBytes),
                              QStringLiteral("2024-02-29"),
                              program.installLocation,
                              program.architecture,
                              QStringLiteral("Да")};
    QCOMPARE(model.columnCount(), headers.size());
    QCOMPARE(model.columnCount(), visible.size());
    for (int column = 0; column < model.columnCount(); ++column) {
        QCOMPARE(model.headerData(column, Qt::Horizontal).toString(), headers.at(column));
        QCOMPARE(model.index(0, column).data().toString(), visible.at(column));
    }
    const auto raw = [&model](ProgramColumn column) {
        return model.index(0, static_cast<int>(column)).data(Qt::UserRole);
    };
    QCOMPARE(raw(ProgramColumn::Size), QVariant::fromValue(program.sizeBytes));
    QCOMPARE(raw(ProgramColumn::InstallDate), QVariant::fromValue(program.installDate));
    QCOMPARE(raw(ProgramColumn::Tracked), QVariant::fromValue(true));
    QVERIFY(!raw(ProgramColumn::Publisher).isValid());
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    QVERIFY(changed.isValid());
    model.setDefaultIcons(QStringLiteral("default"), QStringLiteral("tracked"));
    QCOMPARE(changed.count(), 1);
    const auto arguments = changed.first();
    QCOMPARE(arguments.at(0).toModelIndex(), model.index(0, 0));
    QCOMPARE(arguments.at(1).toModelIndex(), model.index(0, model.columnCount() - 1));
    QCOMPARE(arguments.at(2).value<QList<int>>(), QList<int>{Qt::DecorationRole});
}

void ProgramListTest::model_boundariesAndUnknownFields()
{
    using electroclean::ProgramColumn;
    electroclean::ProgramListModel model;
    QVERIFY(!model.programAt(0).has_value());
    QVERIFY(!model.data(QModelIndex()).isValid());
    QVERIFY(!model.headerData(0, Qt::Vertical).isValid());
    QVERIFY(!model.headerData(0, Qt::Horizontal, Qt::EditRole).isValid());
    QVERIFY(!model.headerData(model.columnCount(), Qt::Horizontal).isValid());
    model.setPrograms({electroclean::InstalledProgram{}});
    const auto rootCell = model.index(0, 0);
    QCOMPARE(model.rowCount(rootCell), 0);
    QCOMPARE(model.columnCount(rootCell), 0);
    QVERIFY(!model.programAt(-1).has_value());
    QVERIFY(model.programAt(0).has_value());
    QVERIFY(!model.programAt(model.rowCount()).has_value());
    QVERIFY(!rootCell.data(Qt::EditRole).isValid());
    for (const auto column :
         {ProgramColumn::Size, ProgramColumn::InstallDate, ProgramColumn::Tracked}) {
        const auto cell = model.index(0, static_cast<int>(column));
        QVERIFY(cell.data().toString().isEmpty());
        QVERIFY(!cell.data(Qt::DecorationRole).isValid());
    }
    const QPersistentModelIndex persistent(rootCell);
    model.setPrograms({});
    QVERIFY(!persistent.isValid());
    QCOMPARE(model.rowCount(), 0);
}

void ProgramListTest::filter_matchesVersionAndIgnoresRedundantChanges()
{
    electroclean::InstalledProgram editor;
    editor.name = QStringLiteral("Редактор");
    editor.version = QStringLiteral("2.1 Beta");
    electroclean::InstalledProgram other;
    other.name = QStringLiteral("Проигрыватель");
    electroclean::ProgramListModel model;
    model.setPrograms({other, editor});
    electroclean::ProgramFilterProxy proxy;
    proxy.setSourceModel(&model);
    QCOMPARE(proxy.rowCount(), 2);
    proxy.setFilterText(QStringLiteral("  BETA  "));
    QCOMPARE(proxy.rowCount(), 1);
    QCOMPARE(proxy.mapToSource(proxy.index(0, 0)), model.index(1, 0));
    QSignalSpy removed(&proxy, &QAbstractItemModel::rowsRemoved);
    QSignalSpy reset(&proxy, &QAbstractItemModel::modelReset);
    QVERIFY(removed.isValid() && reset.isValid());
    proxy.setFilterText(QStringLiteral("beta"));
    proxy.setGroup(electroclean::ProgramGroup::Applications);
    QCOMPARE(removed.count(), 0);
    QCOMPARE(reset.count(), 0);
    proxy.setFilterText(QStringLiteral("missing"));
    QCOMPARE(removed.count(), 1);
    QCOMPARE(proxy.rowCount(), 0);
}

void ProgramListTest::sort_usesColumnType_data()
{
    using electroclean::ProgramColumn;
    QTest::addColumn<int>("column");
    QTest::addColumn<QString>("firstName");
    QTest::addColumn<QString>("lastName");
    QTest::newRow("name") << static_cast<int>(ProgramColumn::Name) << QStringLiteral("Alpha")
                          << QStringLiteral("Zulu");
    QTest::newRow("date") << static_cast<int>(ProgramColumn::InstallDate) << QStringLiteral("Zulu")
                          << QStringLiteral("Alpha");
    QTest::newRow("tracked") << static_cast<int>(ProgramColumn::Tracked) << QStringLiteral("Zulu")
                             << QStringLiteral("Alpha");
}

void ProgramListTest::sort_usesColumnType()
{
    QFETCH(int, column);
    QFETCH(QString, firstName);
    QFETCH(QString, lastName);
    electroclean::InstalledProgram first;
    first.name = QStringLiteral("Alpha");
    first.installDate = QDate(2025, 4, 1);
    first.isTracked = true;
    electroclean::InstalledProgram second;
    second.name = QStringLiteral("Zulu");
    second.installDate = QDate(2025, 1, 3);
    electroclean::ProgramListModel model;
    model.setPrograms({second, first});
    electroclean::ProgramFilterProxy proxy;
    proxy.setSourceModel(&model);
    proxy.sort(column, Qt::AscendingOrder);
    QCOMPARE(proxy.index(0, 0).data().toString(), firstName);
    proxy.sort(column, Qt::DescendingOrder);
    QCOMPARE(proxy.index(0, 0).data().toString(), lastName);
    QCOMPARE(model.index(0, 0).data().toString(), second.name);
}

QTEST_MAIN(ProgramListTest)
#include "tst_programlist.moc"
