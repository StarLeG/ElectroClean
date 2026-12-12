# Консольный режим electroclean-cli.

qt_add_executable(electroclean-cli
    main.cpp)

set_target_properties(electroclean-cli PROPERTIES
    OUTPUT_NAME electroclean-cli)

target_link_libraries(electroclean-cli
    PRIVATE
        ElectroClean::core
        Qt6::Core)

target_compile_definitions(electroclean-cli
    PRIVATE
        QT_NO_CAST_FROM_ASCII
        QT_NO_CAST_TO_ASCII)
