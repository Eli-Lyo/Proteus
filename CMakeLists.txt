cmake_minimum_required(VERSION 3.25)
project(Proteus VERSION 0.1.0 LANGUAGES C CXX)
set(PROTEUS_VERSION "${PROJECT_VERSION}-rc.7" CACHE INTERNAL "Display and distribution version")
set(PROTEUS_LIBRAW_SOURCE "" CACHE PATH "Trusted modified LibRaw sources for a private Studio build")
if(PROTEUS_LIBRAW_SOURCE)
    set(PROTEUS_VERSION "${PROJECT_VERSION}-rc.7-local" CACHE INTERNAL "Private build")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTORCC ON)

include(CTest)
find_package(Qt6 6.12 REQUIRED COMPONENTS Widgets Concurrent LinguistTools)
qt_standard_project_setup(REQUIRES 6.12)
include(cmake/BuildLayout.cmake)
include(cmake/ImageCodecs.cmake)

if(MSVC)
    add_compile_options(/utf-8 "$<$<COMPILE_LANGUAGE:CXX>:/W4>" "$<$<COMPILE_LANGUAGE:CXX>:/permissive->")
endif()

include(cmake/ConversionEngines.cmake)

add_library(engineer_core STATIC src/core/FileSource.cpp src/core/FileSource.h src/core/Conversion.h)
target_include_directories(engineer_core PUBLIC src)
target_link_libraries(engineer_core PUBLIC Qt6::Core)

add_library(engineer_image STATIC
    src/engines/image/Codecs.h
    src/engines/image/ImageReader.cpp
    src/engines/image/ImageReader.h
    src/engines/image/ImageEncoder.cpp
    src/engines/image/ImageEncoder.h
    src/engines/image/HeifReader.cpp
    src/engines/image/JpegXLReader.cpp
    src/platform/FileIdentity.cpp
    src/platform/FileIdentity.h
    src/platform/FilePublish.cpp
    src/platform/FilePublish.h
)
add_dependencies(engineer_image engineer_codecs)
target_include_directories(engineer_image SYSTEM PRIVATE "${codec_sdk}/include")
target_link_libraries(engineer_image PUBLIC engineer_core Qt6::Gui PRIVATE ${codec_libraries})

add_library(engineer_import STATIC
    src/engines/data/DataEngine.cpp src/engines/data/DataEngine.h
    src/engines/data/RecordFormats.cpp src/engines/data/RecordFormats.h
    src/engines/data/RecordStream.cpp src/engines/data/RecordStream.h
    src/engines/data/XmlFormat.cpp src/engines/data/XmlFormat.h
    src/engines/PageTools.cpp src/engines/PageTools.h
    src/engines/Subtitle.cpp src/engines/Subtitle.h
    src/engines/FileEngine.cpp
    src/engines/FileEngine.h
    src/engines/document/DocumentEngine.cpp
    src/engines/document/DocumentEngine.h
    src/engines/document/OfficePackage.cpp
    src/engines/document/OfficePackage.h
    src/platform/ExtensionInstaller.h
    src/platform/ExtensionInstaller.cpp
    src/engines/image/ProImaging.h
    src/engines/image/ProImaging.cpp
    src/platform/OfficeTools.cpp
    src/platform/OfficeTools.h
    src/engines/media/MediaEngine.cpp
    src/engines/media/MediaEngine.h
    src/platform/ToolProcess.cpp
    src/platform/ToolProcess.h
    src/app/ConversionRunner.cpp
    src/app/ConversionRunner.h
    src/app/ImageSchedule.h
    src/app/OutputManager.cpp
    src/app/OutputManager.h
    src/app/FileImporter.cpp
    src/app/FileImporter.h
)
add_dependencies(engineer_import engineer_office_digest)
target_include_directories(engineer_import PRIVATE "${PROJECT_BINARY_DIR}/generated" "${PROJECT_BINARY_DIR}/generated/$<CONFIG>")
target_link_libraries(engineer_import PUBLIC engineer_core PRIVATE engineer_image engineer_zip Qt6::Concurrent ole32 bcrypt)

include(cmake/DataFormats.cmake)
include(cmake/ProImaging.cmake)
include(cmake/Archive.cmake)
include(cmake/OptionalExtensions.cmake)

function(proteus_version_info target filename description version)
    if(WIN32)
        string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)" release_number "${version}")
        if(NOT release_number)
            message(FATAL_ERROR "Expected a version number for ${target}")
        endif()
        set(version_tuple "${CMAKE_MATCH_1},${CMAKE_MATCH_2},${CMAKE_MATCH_3},0")
        set(resource "${PROJECT_BINARY_DIR}/generated/${target}_version.rc")
        configure_file(resources/Version.rc.in "${resource}" @ONLY)
        target_sources(${target} PRIVATE "${resource}")
    endif()
endfunction()

proteus_version_info(engineer_office "engineer_office" "Office conversion" "${PROTEUS_VERSION}")

# Include product and release identity in the workers, even on notice-only updates.
foreach(worker IN ITEMS engineer_pro_imaging engineer_vector engineer_fonts engineer_color engineer_subtitle)
    proteus_version_info(${worker} "${worker}" "Studio" "${studio_version}")
endforeach()

add_library(engineer_ui STATIC
    src/ui/LanguageManager.cpp
    src/ui/LanguageManager.h
    src/ui/models/FileTableModel.cpp
    src/ui/models/FileTableModel.h
    src/ui/windows/CategoryDialog.h
    src/ui/windows/LicenseDialog.cpp
    src/ui/windows/LicenseDialog.h
    src/ui/windows/CategoryDialog.cpp
    src/ui/windows/MainWindow.cpp
    src/ui/windows/MainWindow.h
    src/ui/windows/MainWindow.ui
    src/ui/windows/ExtensionDialog.cpp
    src/ui/windows/ExtensionDialog.h
)
target_include_directories(engineer_ui PUBLIC src)
target_compile_definitions(engineer_ui PRIVATE ENGINEER_VERSION="${PROTEUS_VERSION}")
target_link_libraries(engineer_ui PUBLIC Qt6::Widgets engineer_core PRIVATE engineer_import engineer_image Qt6::Concurrent)
# Ninja can otherwise defer recompiling the form's consumer until a second build.
set_property(SOURCE src/ui/windows/MainWindow.cpp APPEND PROPERTY
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/windows/MainWindow.ui"
)

qt_add_executable(engineer_app WIN32 src/app/main.cpp)
set_target_properties(engineer_app PROPERTIES OUTPUT_NAME "${PROJECT_NAME}")
proteus_version_info(engineer_app "${PROJECT_NAME}" "File Converter" "${PROTEUS_VERSION}")
if(WIN32)
    target_sources(engineer_app PRIVATE resources/Proteus.rc)
    set_source_files_properties(resources/Proteus.rc PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/resources"
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/proteus.ico")
endif()
add_dependencies(engineer_app engineer_codec_runtime engineer_tools)
engineer_group_autogen(engineer_core engineer_image engineer_import engineer_ui engineer_app)
target_link_libraries(engineer_app PRIVATE engineer_ui)
target_compile_definitions(engineer_app PRIVATE ENGINEER_VERSION="${PROTEUS_VERSION}")

# Both the app and the tests use the same embedded translations and icons.
set(app_catalogs translations/app_zh_CN.ts translations/app_zh_TW.ts)
set(catalog_dir "${PROJECT_BINARY_DIR}/generated/translations")
qt_add_translations(
    TARGETS engineer_ui
    SOURCE_TARGETS engineer_ui engineer_app
    TS_FILES ${app_catalogs}
    QM_OUTPUT_DIRECTORY "${catalog_dir}"
    QM_FILES_OUTPUT_VARIABLE compiled_catalogs
    LUPDATE_OPTIONS -source-language en -locations none -no-obsolete -warnings-are-errors
    LRELEASE_OPTIONS -fail-on-unfinished -fail-on-invalid
    MERGE_QT_TRANSLATIONS
    QT_TRANSLATION_CATALOGS qtbase
)
# Keep the runtime paths at :/i18n/<name>.qm regardless of the build layout.
qt_add_resources(engineer_ui engineer_ui_translations
    PREFIX "/i18n"
    BASE "${catalog_dir}"
    FILES ${compiled_catalogs}
)

qt_add_resources(engineer_ui legal
    PREFIX "/legal"
    FILES AUTHORS.md LICENSE THIRD_PARTY_NOTICES.md docs/LICENSING.zh-CN.md
        third_party/ffmpeg/FFmpeg-COPYING.LGPLv3.txt
        third_party/ffmpeg/FFmpeg-COPYING.LGPLv2.1.txt
        third_party/ffmpeg/lame-COPYING.txt
        third_party/ffmpeg/GCC-COPYING.RUNTIME.txt
        third_party/ffmpeg/FFmpeg-LICENSE.md
        third_party/ffmpeg/libvpx-PATENTS.txt
        third_party/ffmpeg/dav1d-PATENTS.txt
        third_party/ffmpeg/libiconv-COPYING.LIB.txt
        third_party/pro-raw/LibRaw-COPYRIGHT.txt
        third_party/pro-raw/LibRaw-LICENSE.LGPL.txt
)

qt_add_resources(engineer_ui icons
    PREFIX "/"
    BASE resources
    FILES
        resources/icons/images.svg
        resources/icons/proteus.ico
        resources/icons/language.svg
        resources/icons/add.svg
        resources/icons/remove.svg
        resources/icons/clear.svg
)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
