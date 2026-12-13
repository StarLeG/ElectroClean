# Модульные тесты на Qt Test.

find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

qt_add_executable(tst_projectinfo tst_projectinfo.cpp)

# Каталог тестов исключён из сбора переводимых строк: в тестах их нет.
set_directory_properties(PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)

target_link_libraries(tst_projectinfo PRIVATE ElectroClean::core ElectroClean::ui Qt6::Core
                                              Qt6::Gui Qt6::Widgets Qt6::Test)

add_test(NAME projectinfo COMMAND tst_projectinfo)

qt_add_executable(tst_programlist tst_programlist.cpp)

target_link_libraries(tst_programlist PRIVATE ElectroClean::core ElectroClean::platform Qt6::Core
                                              Qt6::Test)

# Тест проверяет разбор записей реестра Windows на фиктивных данных, поэтому
# заголовок нужен и при сборке под Linux, где каталог windows в пути не входит.
if(NOT WIN32)
    target_include_directories(tst_programlist PRIVATE ${CMAKE_SOURCE_DIR}/src/platform/windows
                                                       ${CMAKE_SOURCE_DIR}/src/core)
    target_sources(tst_programlist
                   PRIVATE ${CMAKE_SOURCE_DIR}/src/platform/windows/uninstallkeyreader.cpp)
endif()

add_test(NAME programlist COMMAND tst_programlist)

qt_add_executable(tst_mainwindow tst_mainwindow.cpp)

target_link_libraries(tst_mainwindow PRIVATE ElectroClean::core ElectroClean::ui Qt6::Core Qt6::Gui
                                             Qt6::Widgets Qt6::Test)

add_test(NAME mainwindow COMMAND tst_mainwindow)

qt_add_executable(tst_integration_catalog tst_integration_catalog.cpp)
target_link_libraries(tst_integration_catalog PRIVATE ElectroClean::ui Qt6::Test)
add_test(NAME integration_catalog COMMAND tst_integration_catalog)

qt_add_executable(tst_actionlogger tst_actionlogger.cpp)
target_link_libraries(tst_actionlogger PRIVATE ElectroClean::ui Qt6::Test)
add_test(NAME actionlogger COMMAND tst_actionlogger)

if(TARGET electroclean-cli)
    add_test(NAME cli_info COMMAND electroclean-cli)
    add_test(NAME cli_version COMMAND electroclean-cli --version)
    set_tests_properties(cli_info cli_version PROPERTIES PASS_REGULAR_EXPRESSION
                                                         "electroclean-cli ${PROJECT_VERSION}")
endif()

add_test(NAME gui_startup COMMAND electroclean --about --check-startup)
set_tests_properties(gui_startup PROPERTIES TIMEOUT 20)

if(WIN32)
    qt_add_executable(tst_appxcatalog tst_appxcatalog.cpp)
    target_link_libraries(tst_appxcatalog PRIVATE ElectroClean::platform Qt6::Test)
    add_test(NAME appxcatalog COMMAND tst_appxcatalog)

    qt_add_executable(tst_windowsbackend tst_windowsbackend.cpp)
    target_link_libraries(tst_windowsbackend PRIVATE ElectroClean::platform Qt6::Gui Qt6::Test)
    add_test(NAME windowsbackend COMMAND tst_windowsbackend)
endif()

# Не зависим от PATH терминала и набора плагинов рядом с развёрнутым exe.
get_property(
    catalogTests
    DIRECTORY
    PROPERTY TESTS)
set_tests_properties(${catalogTests} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
if(WIN32)
    string(REPLACE ";" "\\;" systemPath "$ENV{PATH}")
    set_property(
        TEST ${catalogTests}
        APPEND
        PROPERTY ENVIRONMENT "PATH=$<TARGET_FILE_DIR:Qt6::Core>\\;${systemPath}"
                 "QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::Core>/../plugins")
endif()
