# Only the optional Pro Imaging worker links this library. A regular application
# build does not download, compile or deploy any photographic RAW dependencies.
set(pro_raw_root "${PROJECT_BINARY_DIR}/pro-raw")
if(PROTEUS_LIBRAW_SOURCE)
    if(NOT EXISTS "${PROTEUS_LIBRAW_SOURCE}/libraw/libraw.h"
       OR NOT EXISTS "${PROTEUS_LIBRAW_SOURCE}/src/libraw_c_api.cpp")
        message(FATAL_ERROR "PROTEUS_LIBRAW_SOURCE must contain a compatible LibRaw source tree")
    endif()
    set(pro_raw_root "${PROJECT_BINARY_DIR}/pro-raw-local")
    file(GLOB_RECURSE raw_inputs CONFIGURE_DEPENDS
        "${PROTEUS_LIBRAW_SOURCE}/src/*" "${PROTEUS_LIBRAW_SOURCE}/libraw/*"
        "${PROTEUS_LIBRAW_SOURCE}/internal/*")
endif()
set(pro_raw_files "${pro_raw_root}/libraw.dll")
set(pro_jpeg "${pro_raw_root}/jpeg/jpeg-static.lib")
set(pro_raw_import "${pro_raw_root}/libraw.lib")
add_custom_command(
    OUTPUT "${pro_raw_root}/ready"
    BYPRODUCTS ${pro_raw_files} "${pro_jpeg}" "${pro_raw_root}/jpeg/jconfig.h" "${pro_raw_import}" "${pro_raw_root}/include/libraw/libraw.h"
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${pro_raw_root}"
        "-DLOCAL_RAW=${PROTEUS_LIBRAW_SOURCE}"
        "-DCACHE_DIR=${ENGINEER_TOOL_CACHE}/pro-imaging"
        -P "${CMAKE_CURRENT_LIST_DIR}/BuildProRaw.cmake"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/BuildProRaw.cmake" ${raw_inputs}
    COMMENT "Building the optional LibRaw photographic decoder"
    VERBATIM
)
add_custom_target(engineer_pro_raw_sdk DEPENDS "${pro_raw_root}/ready")
add_library(pro_raw INTERFACE)
add_dependencies(pro_raw engineer_pro_raw_sdk)
target_include_directories(pro_raw SYSTEM INTERFACE "${pro_raw_root}/include")
target_link_libraries(pro_raw INTERFACE "${pro_raw_import}")
