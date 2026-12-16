# Окна и диалоги интерфейса, отделённые от точки входа.

qt_add_library(
    electroclean_ui
    STATIC
    mainwindow.h
    mainwindow.cpp
    programactions.h
    programactions.cpp
    aboutdialog.h
    aboutdialog.cpp
    programlistloader.h
    programlistloader.cpp
    actionlogger.h
    actionlogger.cpp
    removalwizarddialog.h
    removalwizarddialog.cpp
    batchwizard.cpp
    quarantinedialog.h
    quarantinedialog.cpp
    startupdialog.h
    startupdialog.cpp)

add_library(ElectroClean::ui ALIAS electroclean_ui)

target_include_directories(electroclean_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(
    electroclean_ui
    PUBLIC ElectroClean::core
           ElectroClean::platform
           Qt6::Core
           Qt6::Gui
           Qt6::Widgets
           Qt6::Network
           Qt6::Concurrent)

qt_add_executable(electroclean main.cpp)

set_target_properties(
    electroclean
    PROPERTIES WIN32_EXECUTABLE TRUE
               OUTPUT_NAME electroclean
               MACOSX_BUNDLE FALSE)

target_link_libraries(electroclean PRIVATE ElectroClean::ui)
