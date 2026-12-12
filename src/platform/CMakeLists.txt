# Платформенная библиотека: выбирает реализацию по целевой системе.

set(ELECTROCLEAN_PLATFORM_SOURCES)

if(WIN32)
    list(APPEND ELECTROCLEAN_PLATFORM_SOURCES
        windows/windowsbackend.h
        windows/windowsbackend.cpp)
elseif(UNIX)
    list(APPEND ELECTROCLEAN_PLATFORM_SOURCES
        linux/linuxbackend.h
        linux/linuxbackend.cpp)
endif()

qt_add_library(electroclean_platform STATIC
    ${ELECTROCLEAN_PLATFORM_SOURCES})

add_library(ElectroClean::platform ALIAS electroclean_platform)

set_target_properties(electroclean_platform PROPERTIES
    OUTPUT_NAME electroclean_platform)

target_include_directories(electroclean_platform
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(electroclean_platform
    PUBLIC
        ElectroClean::core
        Qt6::Core)

target_compile_definitions(electroclean_platform
    PRIVATE
        QT_NO_CAST_FROM_ASCII
        QT_NO_CAST_TO_ASCII)
