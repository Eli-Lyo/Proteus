# Windows helpers run from a fixed directory next to the application.
set(ENGINEER_TOOL_CACHE "${PROJECT_SOURCE_DIR}/build/tool-cache" CACHE PATH
    "Verified archives for media and PDF support")
set(engine_root "${PROJECT_BINARY_DIR}/engines")
set(engine_sdk "${engine_root}/sdk")
set(engine_runtime "${ENGINEER_APP_DIR}/tools")
include("${CMAKE_CURRENT_LIST_DIR}/FFmpeg.cmake")
set(ffmpeg_dir "${engine_sdk}/${ffmpeg_sdk_name}")
set(ffmpeg_files ${ffmpeg_bins} ${ffmpeg_notices})
set(ffmpeg_sdk_files ${ffmpeg_files})
list(TRANSFORM ffmpeg_sdk_files PREPEND "${ffmpeg_dir}/")
set(ffmpeg_runtime_files ${ffmpeg_files})
list(TRANSFORM ffmpeg_runtime_files PREPEND "${engine_runtime}/ffmpeg/")
set(ffmpeg_notice_dir "${PROJECT_SOURCE_DIR}/third_party/ffmpeg")
file(GLOB ffmpeg_notice_files CONFIGURE_DEPENDS "${ffmpeg_notice_dir}/*.txt" "${ffmpeg_notice_dir}/*.md")
foreach(notice IN LISTS ffmpeg_notice_files)
    get_filename_component(filename "${notice}" NAME)
    list(APPEND ffmpeg_runtime_files "${engine_runtime}/ffmpeg/notices/${filename}")
endforeach()
list(JOIN ffmpeg_dlls "\", \"" ffmpeg_dll_literals)
file(CONFIGURE OUTPUT "${PROJECT_BINARY_DIR}/generated/FFmpegLibraries.h"
    CONTENT [=[#pragma once
namespace engineer {
inline constexpr const char *ffmpegLibraries[] = { "@ffmpeg_dll_literals@" };
}
]=] @ONLY)
add_custom_command(
    OUTPUT "${ffmpeg_dir}/ready"
    BYPRODUCTS ${ffmpeg_sdk_files}
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${engine_root}" "-DCACHE_DIR=${ENGINEER_TOOL_CACHE}/ffmpeg"
        -P "${CMAKE_CURRENT_LIST_DIR}/BuildFFmpeg.cmake"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/BuildFFmpeg.cmake" "${PROJECT_SOURCE_DIR}/third_party/redistribution/MediaRuntime.tsv"
        "${PROJECT_SOURCE_DIR}/cmake/BuildMediaIconv.cmake"
        "${PROJECT_SOURCE_DIR}/cmake/MediaCodecs.cmake" "${PROJECT_SOURCE_DIR}/third_party/redistribution/MediaPatches.tsv" "${CMAKE_CURRENT_LIST_DIR}/FFmpeg.cmake"
    COMMENT "Preparing shared FFmpeg and FFprobe for both configurations"
    VERBATIM
)
add_custom_target(engineer_ffmpeg_sdk DEPENDS "${ffmpeg_dir}/ready")
set(pdfium_dir "${engine_sdk}/pdfium")
set(miniz_dir "${engine_sdk}/miniz")

set(engine_files
    "${miniz_dir}/miniz.c" "${miniz_dir}/miniz.h" "${miniz_dir}/LICENSE"
    "${pdfium_dir}/lib/pdfium.dll.lib" "${pdfium_dir}/bin/pdfium.dll"
    "${pdfium_dir}/include/fpdfview.h" "${pdfium_dir}/include/fpdf_text.h"
    "${pdfium_dir}/include/fpdf_edit.h" "${pdfium_dir}/include/fpdf_ppo.h" "${pdfium_dir}/include/fpdf_save.h")
add_custom_command(
    OUTPUT "${engine_root}/ready"
    BYPRODUCTS ${engine_files}
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${engine_root}" "-DCACHE_DIR=${ENGINEER_TOOL_CACHE}"
        "-DREQUIRED_FILES=${engine_files}"
        -P "${CMAKE_CURRENT_LIST_DIR}/PrepareEngines.cmake"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/PrepareEngines.cmake"
    COMMENT "Checking shared conversion tools"
    VERBATIM
)
add_custom_target(engineer_engine_sdk DEPENDS "${engine_root}/ready")

add_library(engineer_zip STATIC "${miniz_dir}/miniz.c")
set_target_properties(engineer_zip PROPERTIES AUTOMOC OFF AUTOUIC OFF)
add_dependencies(engineer_zip engineer_engine_sdk)
target_include_directories(engineer_zip SYSTEM PUBLIC "${miniz_dir}")
target_compile_definitions(engineer_zip PUBLIC MINIZ_NO_ZLIB_COMPATIBLE_NAMES MINIZ_NO_STDIO)
if(MSVC)
    target_compile_options(engineer_zip PRIVATE /W0)
endif()

# The Microsoft automation worker is part of the core. Pin the exact build used
# for each configuration so a stale or replaced worker cannot be launched.
add_executable(engineer_office tools/OfficeWorker.cpp)
set_target_properties(engineer_office PROPERTIES AUTOMOC OFF AUTOUIC OFF
    RUNTIME_OUTPUT_DIRECTORY "${engine_runtime}/office")
target_compile_definitions(engineer_office PRIVATE UNICODE _UNICODE)
target_link_libraries(engineer_office PRIVATE ole32 oleaut32 uuid user32 advapi32)
if(MSVC)
    target_link_options(engineer_office PRIVATE /Brepro)
endif()
set(office_digest "${PROJECT_BINARY_DIR}/generated/$<CONFIG>/OfficeWorkerDigest.h")
add_custom_command(
    OUTPUT "${office_digest}"
    COMMAND "${CMAKE_COMMAND}" "-DWORKER=$<TARGET_FILE:engineer_office>" "-DOUTPUT=${office_digest}"
        -P "${CMAKE_CURRENT_LIST_DIR}/OfficeWorkerDigest.cmake"
    DEPENDS engineer_office "${CMAKE_CURRENT_LIST_DIR}/OfficeWorkerDigest.cmake"
    VERBATIM)
add_custom_target(engineer_office_digest DEPENDS "${office_digest}")

add_executable(engineer_pdf tools/PdfWorker.cpp tools/pdf/PdfTools.cpp)
set_target_properties(engineer_pdf PROPERTIES AUTOMOC OFF AUTOUIC OFF
    RUNTIME_OUTPUT_DIRECTORY "${engine_runtime}/pdf")
add_dependencies(engineer_pdf engineer_engine_sdk)
target_include_directories(engineer_pdf SYSTEM PRIVATE "${pdfium_dir}/include")
target_link_libraries(engineer_pdf PRIVATE Qt6::Gui "${pdfium_dir}/lib/pdfium.dll.lib")

# Keep helper DLL search paths independent of Qt and the image codecs.
set(deployed_engines
    ${ffmpeg_runtime_files}
    "${engine_runtime}/pdf/pdfium.dll"
    "${ENGINEER_APP_DIR}/notices/miniz-LICENSE.txt")
add_custom_command(
    OUTPUT ${deployed_engines} "${engine_root}/staged-$<CONFIG>"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${engine_runtime}/pdf" "${engine_runtime}/ffmpeg"
        "${ENGINEER_APP_DIR}/notices"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${ffmpeg_sdk_files} "${engine_runtime}/ffmpeg"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${ffmpeg_notice_dir}" "${engine_runtime}/ffmpeg/notices"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${pdfium_dir}/bin/pdfium.dll"
        "${pdfium_dir}/LICENSE" "${pdfium_dir}/VERSION" "${engine_runtime}/pdf"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${pdfium_dir}/licenses" "${engine_runtime}/pdf/licenses"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${miniz_dir}/LICENSE"
        "${ENGINEER_APP_DIR}/notices/miniz-LICENSE.txt"
    COMMAND "${CMAKE_COMMAND}" -E touch "${engine_root}/staged-$<CONFIG>"
    DEPENDS "${engine_root}/ready" "${ffmpeg_dir}/ready" ${ffmpeg_notice_files}
    COMMENT "Staging media and PDF tools"
    VERBATIM
)
add_custom_target(engineer_tools DEPENDS ${deployed_engines} "${engine_root}/staged-$<CONFIG>")
add_dependencies(engineer_tools engineer_engine_sdk engineer_ffmpeg_sdk engineer_pdf engineer_office)
