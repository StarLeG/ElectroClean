# Платформенная библиотека: выбирает реализацию по целевой системе.

set(ELECTROCLEAN_PLATFORM_SOURCES)

if(WIN32)
    list(
        APPEND
        ELECTROCLEAN_PLATFORM_SOURCES
        windows/appxcatalog.h
        windows/appxcatalog.cpp
        windows/windowsbackend.h
        windows/windowsbackend.cpp
        windows/uninstallkeyreader.h
        windows/uninstallkeyreader.cpp
        windows/registrypaths.h
        windows/registrypaths.cpp
        windows/leftoverscanner.h
        windows/leftoverscanner.cpp
        windows/removalbackends.h
        windows/removalbackends.cpp
        windows/processmanager.h
        windows/processmanager.cpp
        windows/registrysoftwarecatalog.h
        windows/registrysoftwarecatalog.cpp
        windows/windowsstartupmanager.h
        windows/windowsstartupmanager.cpp
        windows/windowsscheduledstartup.h
        windows/windowsscheduledstartup.cpp
        windows/systemstartuprequest.h
        windows/systemstartuprequest.cpp
        windows/systemstartupoperations.h
        windows/systemstartupoperations.cpp
        windows/systemstartupadd.h
        windows/systemstartupadd.cpp)
elseif(UNIX)
    list(APPEND ELECTROCLEAN_PLATFORM_SOURCES linux/linuxbackend.h linux/linuxbackend.cpp
         linux/processmanager.h linux/processmanager.cpp)
endif()

qt_add_library(electroclean_platform STATIC ${ELECTROCLEAN_PLATFORM_SOURCES})

add_library(ElectroClean::platform ALIAS electroclean_platform)

set_target_properties(electroclean_platform PROPERTIES OUTPUT_NAME electroclean_platform)

target_include_directories(
    electroclean_platform
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} $<$<BOOL:${WIN32}>:${CMAKE_CURRENT_SOURCE_DIR}/windows>
           $<$<BOOL:${UNIX}>:${CMAKE_CURRENT_SOURCE_DIR}/linux>)

target_link_libraries(electroclean_platform PUBLIC ElectroClean::core Qt6::Core)

if(WIN32)
    target_link_libraries(electroclean_platform PRIVATE Qt6::Gui windowsapp shell32 user32)
    target_link_libraries(electroclean_platform PRIVATE ole32 oleaut32 advapi32 taskschd bcrypt)
    target_link_libraries(electroclean_platform PRIVATE ktmw32)

    # Помощник запускается через UAC и не загружает Qt, плагины или пользовательские настройки.
    add_executable(electroclean-startup-helper WIN32 windows/systemstartuphelper.cpp)
    target_sources(electroclean-startup-helper PRIVATE windows/systemstartuprequest.cpp)
    target_sources(electroclean-startup-helper PRIVATE windows/systemstartupoperations.cpp)
    target_sources(electroclean-startup-helper PRIVATE windows/systemstartupadd.cpp)
    set_target_properties(electroclean-startup-helper PROPERTIES AUTOMOC OFF AUTOUIC OFF)
    target_link_libraries(electroclean-startup-helper PRIVATE advapi32 bcrypt ktmw32 ole32 shell32
                                                              uuid)
    if(MSVC)
        set(runtime "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        set_property(TARGET electroclean-startup-helper PROPERTY MSVC_RUNTIME_LIBRARY ${runtime})
        target_link_options(electroclean-startup-helper PRIVATE /DEPENDENTLOADFLAG:0x800)
    elseif(MINGW)
        target_link_options(electroclean-startup-helper PRIVATE -municode -static)
    endif()

    set(helperHashDir "${CMAKE_CURRENT_BINARY_DIR}/generated/$<CONFIG>")
    set(helperHashHeader "${helperHashDir}/systemstartuphelperhash.h")
    set(helperHashScript "${CMAKE_CURRENT_SOURCE_DIR}/windows/systemstartuphelperhash.cmake")
    set(helperHashTemplate "${CMAKE_CURRENT_SOURCE_DIR}/windows/systemstartuphelperhash.h.in")
    add_custom_command(
        OUTPUT "${helperHashHeader}"
        COMMAND "${CMAKE_COMMAND}" "-DHELPER=$<TARGET_FILE:electroclean-startup-helper>"
                "-DOUTPUT=${helperHashHeader}" -P "${helperHashScript}"
        DEPENDS electroclean-startup-helper "${helperHashScript}" "${helperHashTemplate}"
        VERBATIM)
    target_sources(electroclean_platform PRIVATE "${helperHashHeader}")
    target_include_directories(electroclean_platform PRIVATE "${helperHashDir}")

    if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        # В режиме C++17 заголовкам C++/WinRT нужен стандартный <coroutine>
        # вместо устаревшего <experimental/coroutine> (MSVC STL1011).
        set_property(
            SOURCE windows/appxcatalog.cpp
            APPEND
            PROPERTY COMPILE_OPTIONS /await:strict)
    endif()
endif()
