# Keep only the application and its runtime dependencies at the existing launch path.
set(ENGINEER_APP_DIR "${PROJECT_BINARY_DIR}/$<CONFIG>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${ENGINEER_APP_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib/$<CONFIG>")
set(CMAKE_PDB_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/symbols/$<CONFIG>")

if(MSVC)
    # MSVC normally places its incremental link database beside each executable.
    add_link_options("$<$<CONFIG:Debug>:/ILK:${CMAKE_PDB_OUTPUT_DIRECTORY}/$<TARGET_PROPERTY:NAME>.ilk>")
endif()

function(engineer_group_autogen)
    foreach(target IN LISTS ARGN)
        set_target_properties(${target} PROPERTIES
            AUTOGEN_BUILD_DIR "${PROJECT_BINARY_DIR}/generated/qt/${target}")
    endforeach()
endfunction()
