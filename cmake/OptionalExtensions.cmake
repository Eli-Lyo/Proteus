# Studio has one payload receipt and one install location. The regular build
# compiles adapters only. Codecs and workers belong to the explicit .prex target.
target_sources(engineer_import PRIVATE src/engines/proaudio/ProAudio.h src/engines/proaudio/ProAudio.cpp)
include("${CMAKE_CURRENT_LIST_DIR}/ProVideo.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/Vector.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/StudioFonts.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/StudioColor.cmake")

add_executable(engineer_subtitle EXCLUDE_FROM_ALL tools/subtitle/Main.cpp)
set_target_properties(engineer_subtitle PROPERTIES AUTOMOC OFF AUTOUIC OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/studio/subtitle/$<CONFIG>")
target_link_libraries(engineer_subtitle PRIVATE Qt6::Core)
if(MSVC)
    target_link_options(engineer_subtitle PRIVATE /Brepro)
endif()

set(studio_root "${PROJECT_BINARY_DIR}/studio")
set(studio_version "1.2.0")
if(PROTEUS_LIBRAW_SOURCE)
    set(studio_version "${studio_version}-local")
    set(studio_root "${PROJECT_BINARY_DIR}/studio-local")
endif()
set(studio_archive "${PROJECT_BINARY_DIR}/extensions/studio/Proteus-Studio-${studio_version}.prex")
file(GLOB studio_pin CONFIGURE_DEPENDS "${studio_root}/StudioRelease.h")
if(studio_pin)
    # A receipt from a previous version may still exist in an incremental build.
    file(READ "${studio_pin}" studio_local_receipt)
    string(FIND "${studio_local_receipt}" "inline constexpr auto version = \"${studio_version}\";" studio_version_pos)
    if(studio_version_pos EQUAL -1)
        set(studio_pin "")
    endif()
endif()
if(NOT studio_pin)
    set(studio_pin "${CMAKE_CURRENT_LIST_DIR}/StudioRelease.h")
endif()
configure_file("${studio_pin}" "${PROJECT_BINARY_DIR}/generated/StudioPackage.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/StudioLegacy.h" "${PROJECT_BINARY_DIR}/generated/StudioLegacy.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/StudioLegacy101.h" "${PROJECT_BINARY_DIR}/generated/StudioLegacy101.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/StudioLegacy102.h" "${PROJECT_BINARY_DIR}/generated/StudioLegacy102.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/StudioLegacy103.h" "${PROJECT_BINARY_DIR}/generated/StudioLegacy103.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/StudioLegacy104.h" "${PROJECT_BINARY_DIR}/generated/StudioLegacy104.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/StudioLegacy105.h" "${PROJECT_BINARY_DIR}/generated/StudioLegacy105.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/StudioLegacy110.h" "${PROJECT_BINARY_DIR}/generated/StudioLegacy110.h" COPYONLY)

set(studio_binaries $<TARGET_FILE:engineer_pro_imaging> ${pro_raw_files} ${pro_video_files}
    $<TARGET_FILE:engineer_subtitle> $<TARGET_FILE:engineer_vector> ${studio_font_files} ${studio_color_files})
add_custom_target(engineer_studio_extension
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG=$<CONFIG>" "-DROOT=${studio_root}"
        "-DVERSION=${studio_version}" "-DOUTPUT=${studio_archive}" "-DBINARIES=${studio_binaries}"
        "-DNOTICES=${pro_video_notices}" "-DRAW=${PROJECT_SOURCE_DIR}/third_party/pro-raw"
        "-DIMAGING=${pro_studio_notices}" "-DVECTOR=${PROJECT_SOURCE_DIR}/third_party/vector"
        "-DFONTS=${studio_font_notices}" "-DCOLOR=${studio_color_notices}"
        -P "${CMAKE_CURRENT_LIST_DIR}/PackageExtension.cmake"
    DEPENDS engineer_pro_video_sdk engineer_pro_imaging engineer_subtitle engineer_vector engineer_fonts engineer_color
    COMMENT "Packaging Studio ${studio_version} for Windows x64"
    VERBATIM)
