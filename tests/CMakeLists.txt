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

qt_add_executable(tst_processmatching tst_processmatching.cpp)
target_link_libraries(tst_processmatching PRIVATE ElectroClean::core Qt6::Test)
add_test(NAME processmatching COMMAND tst_processmatching)

qt_add_executable(tst_uninstallrunner tst_uninstallrunner.cpp)
target_link_libraries(tst_uninstallrunner PRIVATE ElectroClean::core Qt6::Test)
add_test(NAME uninstallrunner COMMAND tst_uninstallrunner)

qt_add_executable(tst_removalexport tst_removalexport.cpp)
target_link_libraries(tst_removalexport PRIVATE ElectroClean::core Qt6::Test)
add_test(NAME removalexport COMMAND tst_removalexport)

qt_add_executable(tst_leftovertreemodel tst_leftovertreemodel.cpp)
target_link_libraries(tst_leftovertreemodel PRIVATE ElectroClean::core Qt6::Test)
add_test(NAME leftovertreemodel COMMAND tst_leftovertreemodel)

qt_add_executable(tst_leftovercategory tst_leftovercategory.cpp)
target_link_libraries(tst_leftovercategory PRIVATE ElectroClean::core Qt6::Test)
add_test(NAME leftovercategory COMMAND tst_leftovercategory)

if(WIN32 OR UNIX)
    qt_add_executable(tst_processmanager tst_processmanager.cpp)
    target_link_libraries(tst_processmanager PRIVATE ElectroClean::platform Qt6::Test)
    add_test(NAME processmanager COMMAND tst_processmanager)
endif()

qt_add_executable(tst_protectedlocations tst_protectedlocations.cpp)
target_link_libraries(tst_protectedlocations PRIVATE ElectroClean::core Qt6::Test)
add_test(NAME protectedlocations COMMAND tst_protectedlocations)

qt_add_executable(tst_leftovermatcher tst_leftovermatcher.cpp)
target_link_libraries(tst_leftovermatcher PRIVATE ElectroClean::core Qt6::Test)
add_test(NAME leftovermatcher COMMAND tst_leftovermatcher)

qt_add_executable(tst_integration_leftovermatching tst_integration_leftovermatching.cpp)
target_link_libraries(tst_integration_leftovermatching PRIVATE ElectroClean::core Qt6::Test)
add_test(NAME integration_leftovermatching COMMAND tst_integration_leftovermatching)

qt_add_executable(tst_leftoverremover tst_leftoverremover.cpp)
target_link_libraries(tst_leftoverremover PRIVATE ElectroClean::core Qt6::Test)
add_test(NAME leftoverremover COMMAND tst_leftoverremover)

qt_add_executable(tst_batchremoval tst_batchremoval.cpp)
target_link_libraries(tst_batchremoval PRIVATE ElectroClean::core Qt6::Test)
add_test(NAME batchremoval COMMAND tst_batchremoval)

qt_add_executable(tst_integration_batchremoval tst_integration_batchremoval.cpp)
target_link_libraries(tst_integration_batchremoval PRIVATE ElectroClean::ui Qt6::Test)
add_test(NAME integration_batchremoval COMMAND tst_integration_batchremoval)

qt_add_executable(tst_integration_removalwizard tst_integration_removalwizard.cpp)
target_link_libraries(tst_integration_removalwizard PRIVATE ElectroClean::ui Qt6::Test)
add_test(NAME integration_removalwizard COMMAND tst_integration_removalwizard)

qt_add_executable(tst_quarantinedialog tst_quarantinedialog.cpp)
target_link_libraries(tst_quarantinedialog PRIVATE ElectroClean::ui Qt6::Test)
add_test(NAME quarantinedialog COMMAND tst_quarantinedialog)

qt_add_executable(tst_startupdialog tst_startupdialog.cpp)
target_link_libraries(tst_startupdialog PRIVATE ElectroClean::ui Qt6::Test)
add_test(NAME startupdialog COMMAND tst_startupdialog)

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

    qt_add_executable(tst_windowsstartupmanager tst_windowsstartupmanager.cpp)
    target_link_libraries(tst_windowsstartupmanager PRIVATE ElectroClean::platform Qt6::Test)
    add_test(NAME windowsstartupmanager COMMAND tst_windowsstartupmanager)

    qt_add_executable(tst_windowsscheduledstartup tst_windowsscheduledstartup.cpp)
    target_link_libraries(tst_windowsscheduledstartup PRIVATE ElectroClean::platform Qt6::Test)
    add_test(NAME windowsscheduledstartup COMMAND tst_windowsscheduledstartup)

    qt_add_executable(tst_systemstartuprequest tst_systemstartuprequest.cpp)
    target_link_libraries(tst_systemstartuprequest PRIVATE ElectroClean::platform Qt6::Test)
    add_dependencies(tst_systemstartuprequest electroclean-startup-helper)
    add_test(NAME systemstartuprequest COMMAND tst_systemstartuprequest)

    qt_add_executable(tst_leftoverscanner tst_leftoverscanner.cpp)
    target_link_libraries(tst_leftoverscanner PRIVATE ElectroClean::platform Qt6::Test)
    add_test(NAME leftoverscanner COMMAND tst_leftoverscanner)

    qt_add_executable(tst_removalbackends tst_removalbackends.cpp)
    target_link_libraries(tst_removalbackends PRIVATE ElectroClean::platform Qt6::Test)
    add_test(NAME removalbackends COMMAND tst_removalbackends)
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
