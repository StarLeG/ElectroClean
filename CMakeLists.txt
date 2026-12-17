cmake_minimum_required(VERSION 3.21)

# Единственное место, где задаётся версия проекта. Код и скрипты упаковки
# берут её отсюда через target-свойства и configure_file, не хардкодят.
project(
    ElectroClean
    VERSION 0.1.0
    DESCRIPTION "Деинсталлятор с глубокой очисткой остатков"
    HOMEPAGE_URL "https://github.com/StarLeG/ElectroClean"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Опции объявлены до find_package, чтобы пресеты и командная строка могли
# отключить тесты на конфигурации без Qt6::Test.
option(ELECTROCLEAN_BUILD_TESTS "Собрать модульные тесты (Qt Test)" ON)
option(ELECTROCLEAN_BUILD_CLI "Собрать консольный режим electroclean-cli" ON)

find_package(
    Qt6 6.5 REQUIRED
    COMPONENTS Core
               Gui
               Widgets
               Network
               Concurrent
               Sql
               LinguistTools)

qt_standard_project_setup(REQUIRES 6.5)

# Аргументы I18N у qt_standard_project_setup появились в Qt 6.7. На более
# ранних версиях они отвергаются как неизвестные, поэтому языки задаются
# переменными напрямую: qt_add_translations читает их в обеих версиях.
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.7)
    qt_standard_project_setup(I18N_SOURCE_LANGUAGE ru I18N_TRANSLATED_LANGUAGES en)
else()
    set(QT_I18N_SOURCE_LANGUAGE ru)
    set(QT_I18N_TRANSLATED_LANGUAGES en)
endif()

# Ресурсы (.qrc) проект описывает через qt_add_resources, а не через .qrc,
# поэтому AUTORCC не включается.
set(CMAKE_AUTORCC OFF)

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()

# В CI предупреждение роняет сборку. Локально остаётся предупреждением, чтобы
# не мешать незаконченной правке.
if(DEFINED ENV{CI})
    set(CMAKE_COMPILE_WARNING_AS_ERROR ON)
endif()

add_compile_definitions(QT_DISABLE_DEPRECATED_UP_TO=0x060500 QT_NO_CAST_FROM_ASCII
                        QT_NO_CAST_TO_ASCII QT_NO_FOREACH QT_USE_QSTRINGBUILDER)

# Общие сведения о проекте, доступные всем целям через include.
set(ELECTROCLEAN_PROJECT_INFO_HEADER
    "${CMAKE_CURRENT_BINARY_DIR}/generated/electroclean_projectinfo.h")
configure_file(cmake/electroclean_projectinfo.h.in "${ELECTROCLEAN_PROJECT_INFO_HEADER}" @ONLY)

add_subdirectory(src/core)
add_subdirectory(src/platform)
add_subdirectory(src/ui)

if(TARGET electroclean-startup-helper)
    add_dependencies(electroclean electroclean-startup-helper)
endif()

if(ELECTROCLEAN_BUILD_CLI)
    add_subdirectory(src/cli)
endif()

if(ELECTROCLEAN_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# .ts лежат в translations/ и ведутся вручную (lupdate их обновляет, но не
# пересоздаёт), поэтому пути заданы явно, а не вычисляются по имени проекта.
qt_add_translations(
    electroclean
    SOURCE_TARGETS
    electroclean_core
    electroclean_platform
    electroclean_ui
    electroclean
    TS_FILES
    translations/electroclean_ru.ts
    translations/electroclean_en.ts
    RESOURCE_PREFIX
    "/i18n")

include(GNUInstallDirs)

install(
    TARGETS electroclean
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(ELECTROCLEAN_BUILD_CLI)
    install(TARGETS electroclean-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(TARGET electroclean-startup-helper)
    install(TARGETS electroclean-startup-helper RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

# Скрипт развёртывания копирует Qt-библиотеки рядом с exe (динамическая
# линковка, требование LGPLv3). На платформах без windeployqt молчит.
qt_generate_deploy_app_script(TARGET electroclean OUTPUT_SCRIPT electroclean_deploy_script
                              NO_UNSUPPORTED_PLATFORM_ERROR)
install(SCRIPT ${electroclean_deploy_script})
