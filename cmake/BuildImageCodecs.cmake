cmake_minimum_required(VERSION 3.25)
# This script runs once in a separate, project-local build tree. No runtime downloads.
set(ENV{CL} "$ENV{CL} /utf-8")
find_program(ARCHIVER tar REQUIRED)
find_program(GIT_EXECUTABLE git)
get_filename_component(git_bin "${GIT_EXECUTABLE}" DIRECTORY)
find_program(PERL_EXECUTABLE perl HINTS "${git_bin}/../usr/bin" REQUIRED)
file(MAKE_DIRECTORY "${CACHE_DIR}" "${ROOT}/src" "${ROOT}/notices")
set(sdk "${ROOT}/sdk")

function(source name url sha destination)
    set(archive "${CACHE_DIR}/${name}.tar.gz")
    if(NOT EXISTS "${archive}")
        message(STATUS "Fetching ${name}")
        file(DOWNLOAD "${url}" "${archive}.part" TLS_VERIFY ON
            EXPECTED_HASH "SHA256=${sha}" TIMEOUT 240)
        file(RENAME "${archive}.part" "${archive}")
    endif()
    file(SHA256 "${archive}" actual)
    if(NOT actual STREQUAL sha)
        message(FATAL_ERROR "SHA-256 mismatch for ${archive}")
    endif()
    set(folder "${ROOT}/src/${destination}")
    if(NOT EXISTS "${folder}/.${sha}")
        file(MAKE_DIRECTORY "${folder}")
        execute_process(COMMAND "${ARCHIVER}" -xzf "${archive}" --strip-components 1
            -C "${folder}" COMMAND_ERROR_IS_FATAL ANY)
        file(TOUCH "${folder}/.${sha}")
    endif()
    foreach(notice COPYING LICENSE LICENSE-BSD3 PATENTS AUTHORS)
        if(EXISTS "${folder}/${notice}")
            file(COPY_FILE "${folder}/${notice}" "${ROOT}/notices/${name}-${notice}.txt"
                ONLY_IF_DIFFERENT)
        endif()
    endforeach()
endfunction()

source(libaom-3.15.3 "https://storage.googleapis.com/aom-releases/libaom-3.15.3.tar.gz"
    12c01dc731ed7b5a999e28120b45bf58a002ba3435a4ba2cfbc1e084a27c9c04 aom)
source(libheif-1.23.7 "https://codeload.github.com/strukturag/libheif/tar.gz/refs/tags/v1.23.7"
    90e389caad285ca4946461d56d1c115e56bcbb5141d9038050282af91064fbc7 heif)
source(libjxl-0.13.0 "https://codeload.github.com/libjxl/libjxl/tar.gz/refs/tags/v0.13.0"
    24d18c9af2d1f5a17730b3f8d3f70a5c16e5ac303f5d9d5fe9dc00cf7ca82af2 jxl)
source(brotli-1.2.1 "https://codeload.github.com/google/brotli/tar.gz/refs/tags/v1.2.1"
    98d35d11a78dc453aebb7d10c3748f3f73ff78c8267c0dc697b8631f67bf7e8f jxl/third_party/brotli)
source(highway-1.2.0 "https://codeload.github.com/google/highway/tar.gz/refs/tags/1.2.0"
    7e0be78b8318e8bdbf6fa545d2ecb4c90f947df03f7aadc42c1967f019e63343 jxl/third_party/highway)
source(skcms-96d9171 "https://codeload.github.com/google/skcms/tar.gz/96d9171c94b937a1b5f0293de7309ac16311b722"
    9bb4b5bba0b7c04f6c2bce9ff713d61e23c9a20c4945161ae16290498ad74627 jxl/third_party/skcms)

function(build_codec name target)
    message(STATUS "Preparing ${name}")
    set(build "${ROOT}/obj/${name}")
    execute_process(COMMAND "${CMAKE_COMMAND}" -G Ninja -S "${ROOT}/src/${name}" -B "${build}"
        "-DCMAKE_MAKE_PROGRAM=${NINJA}" "-DCMAKE_INSTALL_PREFIX=${sdk}" "-DCMAKE_PREFIX_PATH=${sdk}"
        -DCMAKE_BUILD_TYPE=Release ${ARGN} COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" --target ${target}
        --parallel 6 COMMAND_ERROR_IS_FATAL ANY)
endfunction()

# Keep third-party release DLLs behind their C interfaces in both app configurations.
build_codec(aom install -DBUILD_SHARED_LIBS=OFF -DAOM_TARGET_CPU=generic -DCONFIG_AV1_ENCODER=0
    -DENABLE_TESTS=OFF -DENABLE_TOOLS=OFF -DENABLE_EXAMPLES=OFF -DENABLE_DOCS=OFF
    "-DPERL_EXECUTABLE=${PERL_EXECUTABLE}")
build_codec(heif install -DBUILD_SHARED_LIBS=ON -DBUILD_TESTING=OFF -DBUILD_DOCUMENTATION=OFF
    -DWITH_EXAMPLES=OFF -DWITH_GDK_PIXBUF=OFF -DENABLE_PLUGIN_LOADING=OFF -DWITH_LIBSHARPYUV=OFF
    -DWITH_X265=OFF -DWITH_X264=OFF -DWITH_OpenH264_DECODER=OFF -DWITH_AOM_ENCODER=OFF
    -DWITH_LIBDE265=OFF -DWITH_AOM_DECODER=ON -DENABLE_PARALLEL_TILE_DECODING=OFF
    -DWITH_UNCOMPRESSED_CODEC=ON -DCMAKE_DISABLE_FIND_PACKAGE_ZLIB=ON
    -DCMAKE_DISABLE_FIND_PACKAGE_Brotli=ON
    -DCMAKE_DISABLE_FIND_PACKAGE_PkgConfig=ON)
build_codec(jxl jxl_dec -DBUILD_SHARED_LIBS=ON -DBUILD_TESTING=OFF -DJPEGXL_ENABLE_SKCMS=ON
    -DJPEGXL_ENABLE_TOOLS=OFF -DJPEGXL_ENABLE_DOXYGEN=OFF -DJPEGXL_ENABLE_MANPAGES=OFF
    -DJPEGXL_ENABLE_BENCHMARK=OFF -DJPEGXL_ENABLE_EXAMPLES=OFF -DJPEGXL_ENABLE_JNI=OFF
    -DJPEGXL_ENABLE_SJPEG=OFF -DJPEGXL_ENABLE_OPENEXR=OFF -DJPEGXL_ENABLE_TCMALLOC=OFF
    -DJPEGXL_ENABLE_PLUGINS=OFF -DJPEGXL_BUNDLE_LIBPNG=OFF -DCMAKE_DISABLE_FIND_PACKAGE_PNG=ON)

# libjxl only installs the full encoder+decoder. Stage its decoder-only target instead.
file(COPY "${ROOT}/obj/jxl/lib/include/jxl" DESTINATION "${sdk}/include")
file(COPY "${ROOT}/obj/jxl/lib/jxl_dec.lib" DESTINATION "${sdk}/lib")
file(COPY "${ROOT}/obj/jxl/lib/jxl_dec.dll"
    "${ROOT}/obj/jxl/third_party/brotli/brotlidec.dll"
    "${ROOT}/obj/jxl/third_party/brotli/brotlicommon.dll"
    DESTINATION "${sdk}/bin")
