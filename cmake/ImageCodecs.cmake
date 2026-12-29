# Build the two supplemental decoders from pinned sources in a separate CMake tree.
set(ENGINEER_CODEC_CACHE "${PROJECT_SOURCE_DIR}/build/codec-cache" CACHE PATH
    "Directory containing SHA-256 verified source archives for offline builds")
set(codec_root "${PROJECT_BINARY_DIR}/codecs")
set(codec_sdk "${codec_root}/sdk")
set(codec_libraries "${codec_sdk}/lib/heif.lib" "${codec_sdk}/lib/jxl_dec.lib")
set(codec_dlls heif.dll jxl_dec.dll brotlidec.dll brotlicommon.dll)
list(TRANSFORM codec_dlls PREPEND "${codec_sdk}/bin/")
get_filename_component(build_tool_dir "${CMAKE_MAKE_PROGRAM}" DIRECTORY)
find_program(codec_ninja NAMES ninja HINTS "${build_tool_dir}" REQUIRED)

add_custom_command(
    OUTPUT "${codec_root}/ready"
    BYPRODUCTS ${codec_libraries} ${codec_dlls}
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${codec_root}" "-DCACHE_DIR=${ENGINEER_CODEC_CACHE}"
        "-DNINJA=${codec_ninja}" -P "${CMAKE_CURRENT_LIST_DIR}/BuildImageCodecs.cmake"
    COMMAND "${CMAKE_COMMAND}" -E touch "${codec_root}/ready"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/BuildImageCodecs.cmake"
    COMMENT "Preparing HEIF, AVIF and JPEG XL decoders"
    VERBATIM
)
add_custom_target(engineer_codecs DEPENDS "${codec_root}/ready")

# The app loads these DLLs directly. CTest adds the same directory to its process PATH.
set(runtime_dir "${ENGINEER_APP_DIR}")
set(staging_stamp "${codec_root}/staged-$<CONFIG>")
set(staged_codecs)
foreach(dll IN LISTS codec_dlls)
    get_filename_component(name "${dll}" NAME)
    list(APPEND staged_codecs "${runtime_dir}/${name}")
endforeach()
add_custom_command(
    OUTPUT ${staged_codecs} "${staging_stamp}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${runtime_dir}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${codec_dlls} "${runtime_dir}"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${codec_root}/notices" "${runtime_dir}/notices"
    COMMAND "${CMAKE_COMMAND}" -E touch "${staging_stamp}"
    DEPENDS "${codec_root}/ready" ${codec_dlls}
    COMMENT "Staging image decoders and notices"
    VERBATIM
)
add_custom_target(engineer_codec_runtime DEPENDS ${staged_codecs} "${staging_stamp}")
add_dependencies(engineer_codec_runtime engineer_codecs)
