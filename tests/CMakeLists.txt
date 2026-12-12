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
