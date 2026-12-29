# No additional Qt runtime DLLs are needed. QtSvg is already used for UI icons.
find_package(Qt6 6.12 REQUIRED COMPONENTS Svg)
target_sources(engineer_import PRIVATE src/engines/vector/Vector.cpp src/engines/vector/Vector.h)
target_include_directories(engineer_import PRIVATE "${PROJECT_SOURCE_DIR}/tools")
add_executable(engineer_vector EXCLUDE_FROM_ALL
    tools/vector/Protocol.h tools/vector/Drawing.h tools/vector/Main.cpp
    tools/vector/Eps.cpp tools/vector/Meta.cpp tools/vector/Svg.cpp)
set_target_properties(engineer_vector PROPERTIES AUTOMOC OFF AUTOUIC OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/vector-graphics/$<CONFIG>")
target_link_libraries(engineer_vector PRIVATE engineer_image Qt6::Svg Qt6::Gui)
if(MSVC)
    target_link_options(engineer_vector PRIVATE /Brepro)
endif()
