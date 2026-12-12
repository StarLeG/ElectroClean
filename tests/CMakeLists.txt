# Модульные тесты на Qt Test.

find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

qt_add_executable(tst_projectinfo
    tst_projectinfo.cpp)

# Каталог тестов исключён из сбора переводимых строк: в тестах их нет.
set_directory_properties(PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)

target_link_libraries(tst_projectinfo
    PRIVATE
        ElectroClean::core
        ElectroClean::ui
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test)

target_compile_definitions(tst_projectinfo
    PRIVATE
        QT_NO_CAST_FROM_ASCII
        QT_NO_CAST_TO_ASCII)

add_test(NAME projectinfo COMMAND tst_projectinfo)

qt_add_executable(tst_programlist
    tst_programlist.cpp)

target_link_libraries(tst_programlist
    PRIVATE
        ElectroClean::core
        ElectroClean::platform
        Qt6::Core
        Qt6::Test)

target_compile_definitions(tst_programlist
    PRIVATE
        QT_NO_CAST_FROM_ASCII
        QT_NO_CAST_TO_ASCII)

add_test(NAME programlist COMMAND tst_programlist)

qt_add_executable(tst_mainwindow
    tst_mainwindow.cpp)

target_link_libraries(tst_mainwindow
    PRIVATE
        ElectroClean::core
        ElectroClean::ui
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test)

target_compile_definitions(tst_mainwindow
    PRIVATE
        QT_NO_CAST_FROM_ASCII
        QT_NO_CAST_TO_ASCII)

add_test(NAME mainwindow COMMAND tst_mainwindow)
