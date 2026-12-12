# Консольный режим electroclean-cli.

qt_add_executable(electroclean-cli
    main.cpp)

set_target_properties(electroclean-cli PROPERTIES
    OUTPUT_NAME electroclean-cli)

target_link_libraries(electroclean-cli
    PRIVATE
        ElectroClean::core
        Qt6::Core)
