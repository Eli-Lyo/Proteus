# Isolated static codecs for Pro Imaging. The normal application and its
# deployment directory do not depend on any of these SDKs.
cmake_minimum_required(VERSION 3.25)
if(NOT CMAKE_SCRIPT_MODE_FILE)
    set(studio "${PROJECT_BINARY_DIR}/pro-studio")
    set(libraries "${studio}/exr/exr.lib" "${studio}/exr/z.lib"
        "${studio}/tiff/libtiff/tiff.lib" "${studio}/jp2/bin/openjp2.lib")
    add_custom_command(OUTPUT "${studio}/ready"
        BYPRODUCTS ${libraries} "${studio}/tiff/libtiff/tiffconf.h"
            "${studio}/jp2/src/lib/openjp2/opj_config.h" "${studio}/tinyexr-1.0.13/tinyexr.h"
        COMMAND "${CMAKE_COMMAND}" "-DROOT=${studio}"
            "-DCACHE_DIR=${ENGINEER_TOOL_CACHE}/pro-imaging"
            -P "${CMAKE_CURRENT_LIST_FILE}"
        DEPENDS "${CMAKE_CURRENT_LIST_FILE}"
        COMMENT "Building optional EXR, TIFF and JPEG 2000 codecs"
        VERBATIM)
    add_custom_target(engineer_studio_sdk DEPENDS "${studio}/ready")
    add_dependencies(engineer_pro_imaging engineer_studio_sdk)
    target_include_directories(engineer_pro_imaging SYSTEM PRIVATE
        "${studio}/tinyexr-1.0.13" "${studio}/openjpeg-2.5.4/src/lib/openjp2"
        "${studio}/jp2/src/lib/openjp2" "${studio}/tiff-4.7.2/libtiff" "${studio}/tiff/libtiff")
    target_sources(engineer_pro_imaging PRIVATE tools/pro_imaging/Studio.h tools/pro_imaging/StudioInternal.h
        tools/pro_imaging/Studio.cpp tools/pro_imaging/StudioTiff.cpp
        tools/pro_imaging/StudioJpeg2000.cpp tools/pro_imaging/StudioHdr.cpp)
    target_compile_definitions(engineer_pro_imaging PRIVATE OPJ_STATIC TINYEXR_USE_MINIZ=0)
    target_link_libraries(engineer_pro_imaging PRIVATE ${libraries})
    set(pro_studio_notices "${PROJECT_SOURCE_DIR}/third_party/studio")
    return()
endif()

file(MAKE_DIRECTORY "${ROOT}" "${CACHE_DIR}")
file(LOCK "${ROOT}/build.lock" GUARD PROCESS TIMEOUT 900)
set(ENV{CL} "$ENV{CL} /utf-8 /Gy /Gw")

function(fetch name url hash)
    set(archive "${CACHE_DIR}/${name}.tar.gz")
    if(NOT EXISTS "${archive}")
        file(DOWNLOAD "${url}" "${archive}.studio.part" EXPECTED_HASH "SHA256=${hash}" TLS_VERIFY ON TIMEOUT 300)
        file(RENAME "${archive}.studio.part" "${archive}")
    endif()
    file(SHA256 "${archive}" actual)
    if(NOT actual STREQUAL hash)
        message(FATAL_ERROR "Unexpected SHA-256 for ${archive}")
    endif()
    if(NOT EXISTS "${ROOT}/${name}/.${hash}")
        file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${ROOT}")
        file(TOUCH "${ROOT}/${name}/.${hash}")
    endif()
endfunction()

fetch(tinyexr-1.0.13 "https://codeload.github.com/syoyo/tinyexr/tar.gz/refs/tags/v1.0.13"
    01edf1e18e32e5503fdd2a35d62bb593109daa392324cec0157b150e5fd68077)
fetch(openjpeg-2.5.4 "https://codeload.github.com/uclouvain/openjpeg/tar.gz/refs/tags/v2.5.4"
    a695fbe19c0165f295a8531b1e4e855cd94d0875d2f88ec4b61080677e27188a)
fetch(tiff-4.7.2 "https://download.osgeo.org/libtiff/tiff-4.7.2.tar.gz"
    672bd7d10aee4606171afb864f3570b83340f6a33e2c186dc0512f7145ffdf6a)
fetch(zlib-1.4 "https://codeload.github.com/madler/zlib/tar.gz/refs/tags/v1.4"
    4331355048e286908260fdbeaa0b8cf75ceaf2907c75855a093a6487c7032aaa)

function(run)
    execute_process(COMMAND ${ARGV} WORKING_DIRECTORY "${ROOT}" COMMAND_ERROR_IS_FATAL ANY)
endfunction()
file(WRITE "${ROOT}/tiny.cpp" "#define NOMINMAX\n#include <zlib.h>\n#define TINYEXR_IMPLEMENTATION\n#include <tinyexr.h>\n")
file(WRITE "${ROOT}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.25)
project(StudioExr C CXX)
add_library(z STATIC zlib-1.4/adler32.c zlib-1.4/crc32.c zlib-1.4/inffast.c zlib-1.4/inflate.c
    zlib-1.4/inftrees.c zlib-1.4/uncompr.c zlib-1.4/zutil.c zlib-1.4/compress.c
    zlib-1.4/deflate.c zlib-1.4/trees.c)
add_library(exr STATIC tiny.cpp)
target_compile_definitions(exr PRIVATE TINYEXR_USE_MINIZ=0)
target_include_directories(exr PRIVATE tinyexr-1.0.13 zlib-1.4)
]=])
set(flags -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF)
run("${CMAKE_COMMAND}" -S . -B exr ${flags})
run("${CMAKE_COMMAND}" --build exr --parallel 4)
run("${CMAKE_COMMAND}" -S openjpeg-2.5.4 -B jp2 ${flags} -DBUILD_CODEC=OFF -DOPJ_USE_THREAD=OFF)
run("${CMAKE_COMMAND}" --build jp2 --parallel 4 --target openjp2)
run("${CMAKE_COMMAND}" -S tiff-4.7.2 -B tiff ${flags}
    -Dtiff-tools=OFF -Dtiff-tests=OFF -Dtiff-contrib=OFF -Dtiff-docs=OFF -Dtiff-cxx=OFF
    -Djpeg=OFF -Dold-jpeg=OFF -Dlibdeflate=OFF -Dwebp=OFF -Djbig=OFF -Dzstd=OFF -Dlzma=OFF -Dlerc=OFF
    -Dzlib=ON "-DZLIB_LIBRARY=${ROOT}/exr/z.lib" "-DZLIB_INCLUDE_DIR=${ROOT}/zlib-1.4")
run("${CMAKE_COMMAND}" --build tiff --parallel 4 --target tiff)
file(TOUCH "${ROOT}/ready")
