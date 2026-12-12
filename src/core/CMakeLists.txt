# Библиотека ядра: модели данных и бизнес-логика без интерфейса.

qt_add_library(electroclean_core STATIC
    projectinfo.h
    projectinfo.cpp
    platforminterfaces.h
    programlistmodel.h
    programlistmodel.cpp
    programfilterproxy.h
    programfilterproxy.cpp)

add_library(ElectroClean::core ALIAS electroclean_core)

# Версия берётся из цели, чтобы не расходиться с project() в корневом файле.
set_target_properties(electroclean_core PROPERTIES
    VERSION ${PROJECT_VERSION}
    OUTPUT_NAME electroclean_core)

target_include_directories(electroclean_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE
        ${CMAKE_BINARY_DIR}/generated)

target_link_libraries(electroclean_core
    PUBLIC
        Qt6::Core)

target_compile_definitions(electroclean_core
    PRIVATE
        QT_NO_CAST_FROM_ASCII
        QT_NO_CAST_TO_ASCII)
