# Библиотека ядра: модели данных и бизнес-логика без интерфейса.

qt_add_library(
    electroclean_core
    STATIC
    projectinfo.h
    projectinfo.cpp
    platforminterfaces.h
    batchremoval.h
    batchremoval.cpp
    programlistmodel.h
    programlistmodel.cpp
    programfilterproxy.h
    programfilterproxy.cpp
    protectedlocations.h
    protectedlocations.cpp
    leftovermatcher.h
    leftovermatcher.cpp
    leftoverremover.h
    leftoverremover.cpp
    leftovercategory.h
    leftovercategory.cpp
    leftovertreemodel.h
    leftovertreemodel.cpp
    removalexport.h
    removalexport.cpp
    processmatching.h
    processmatching.cpp
    uninstallrunner.h
    uninstallrunner.cpp)

add_library(ElectroClean::core ALIAS electroclean_core)

# Версия берётся из цели, чтобы не расходиться с project() в корневом файле.
set_target_properties(electroclean_core PROPERTIES VERSION ${PROJECT_VERSION} OUTPUT_NAME
                                                                              electroclean_core)

target_include_directories(
    electroclean_core
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${CMAKE_BINARY_DIR}/generated)

target_link_libraries(electroclean_core PUBLIC Qt6::Core)
