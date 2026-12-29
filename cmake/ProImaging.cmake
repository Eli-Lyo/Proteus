# The main application only needs the package receipt. Rebuilding the optional
# worker refreshes the local receipt on the next normal application build.
include("${CMAKE_CURRENT_LIST_DIR}/ProRaw.cmake")
set(pro_build "${PROJECT_BINARY_DIR}/pro-imaging")
target_include_directories(engineer_import PRIVATE "${PROJECT_SOURCE_DIR}/tools/pro_imaging")
target_compile_definitions(engineer_import PRIVATE
    "$<$<CONFIG:Debug>:ENGINEER_QT_RELEASE_BIN=\"$<TARGET_FILE_DIR:Qt6::Core>\">")

add_executable(engineer_pro_imaging EXCLUDE_FROM_ALL
    tools/pro_imaging/Main.cpp tools/pro_imaging/ProImage.h tools/pro_imaging/ProProtocol.h
    tools/pro_imaging/Raw.cpp tools/pro_imaging/Layers.cpp tools/pro_imaging/Precision.cpp
    tools/pro_imaging/Dng.h tools/pro_imaging/Dng.cpp tools/pro_imaging/DngCompression.cpp
    tools/pro_imaging/VerifyDng.cpp tools/pro_imaging/IconFormats.cpp tools/pro_imaging/IconFormats.h)
include("${CMAKE_CURRENT_LIST_DIR}/Studio.cmake")
set_target_properties(engineer_pro_imaging PROPERTIES AUTOMOC OFF AUTOUIC OFF
    RUNTIME_OUTPUT_DIRECTORY "${pro_build}/$<CONFIG>")
target_link_libraries(engineer_pro_imaging PRIVATE engineer_image engineer_zip pro_raw Qt6::Gui "${pro_jpeg}")
target_compile_definitions(engineer_pro_imaging PRIVATE ENGINEER_DNG_LOSSLESS)
target_include_directories(engineer_pro_imaging SYSTEM PRIVATE
    "${pro_raw_root}/jpeg" "${pro_raw_root}/libjpeg-turbo-3.2.0/src")
if(MSVC)
    target_link_options(engineer_pro_imaging PRIVATE /Brepro)
endif()
