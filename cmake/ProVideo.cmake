# Build the optional package explicitly. Standard builds only need host integration.
target_sources(engineer_import PRIVATE src/engines/provideo/ProVideo.h src/engines/provideo/ProVideo.cpp)
set(pro_video_root "${PROJECT_BINARY_DIR}/studio/media")
set(pro_video_notices "${pro_video_root}/sdk/notices")
function(pro_video_inventory)
    include("${PROJECT_SOURCE_DIR}/tools/pro_video/Inventory.cmake")
    list(TRANSFORM ffmpeg_bins PREPEND "${pro_video_root}/sdk/")
    list(TRANSFORM ffmpeg_notices PREPEND "${pro_video_root}/sdk/")
    set(pro_video_files "${ffmpeg_bins}" PARENT_SCOPE)
    set(pro_video_license_files "${ffmpeg_notices}" PARENT_SCOPE)
endfunction()
pro_video_inventory()
set(pro_video_recipe "${PROJECT_SOURCE_DIR}/tools/pro_video/Build.cmake")
add_custom_command(OUTPUT "${pro_video_root}/sdk/ready"
    BYPRODUCTS ${pro_video_files} ${pro_video_license_files}
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${pro_video_root}"
        "-DCACHE_DIR=${ENGINEER_TOOL_CACHE}/ffmpeg"
        "-DVIDEO_CACHE=${ENGINEER_TOOL_CACHE}/pro-video" -P "${pro_video_recipe}"
    DEPENDS "${pro_video_recipe}" "${PROJECT_SOURCE_DIR}/third_party/redistribution/MediaRuntime.tsv"
        "${PROJECT_SOURCE_DIR}/cmake/BuildMediaIconv.cmake"
        "${PROJECT_SOURCE_DIR}/cmake/MediaCodecs.cmake" "${PROJECT_SOURCE_DIR}/third_party/redistribution/MediaPatches.tsv" "${PROJECT_SOURCE_DIR}/tools/pro_video/Inventory.cmake"
    COMMENT "Building Studio audio, video and animation codecs"
    VERBATIM)
add_custom_target(engineer_pro_video_sdk DEPENDS "${pro_video_root}/sdk/ready")
