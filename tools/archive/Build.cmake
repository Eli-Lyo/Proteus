cmake_minimum_required(VERSION 3.25)
file(MAKE_DIRECTORY "${ROOT}" "${CACHE_DIR}")
file(LOCK "${ROOT}/build.lock" GUARD PROCESS TIMEOUT 900)
set(ENV{CL} "$ENV{CL} /utf-8 /Gy /Gw")

function(fetch name url hash)
    set(archive "${CACHE_DIR}/${name}.tar.gz")
    if(NOT EXISTS "${archive}")
        file(DOWNLOAD "${url}" "${archive}.part" EXPECTED_HASH "SHA256=${hash}"
            TLS_VERIFY ON TIMEOUT 300)
        file(RENAME "${archive}.part" "${archive}")
    endif()
    file(SHA256 "${archive}" actual)
    if(NOT actual STREQUAL hash)
        message(FATAL_ERROR "Unexpected archive SDK checksum for ${name}")
    endif()
    if(NOT EXISTS "${ROOT}/${name}/.${hash}")
        file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${ROOT}")
        file(TOUCH "${ROOT}/${name}/.${hash}")
    endif()
endfunction()

fetch(libarchive-3.8.12 "https://github.com/libarchive/libarchive/releases/download/v3.8.12/libarchive-3.8.12.tar.gz"
    6f7a14d9988277aa115ef9b6c83a4aaae8e0ff0aa5861ed1e743dbd81f4d7454)
fetch(xz-5.8.5 "https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.gz"
    7393bd41ebac79c9817547f27b599a55db5574978f5902453f5a9e6665fec789)
fetch(zlib-1.4 "https://codeload.github.com/madler/zlib/tar.gz/refs/tags/v1.4"
    4331355048e286908260fdbeaa0b8cf75ceaf2907c75855a093a6487c7032aaa)

function(run)
    execute_process(COMMAND "${CMAKE_COMMAND}" ${ARGV} WORKING_DIRECTORY "${ROOT}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Archive SDK build failed: ${output}")
    endif()
endfunction()

# The pinned dependency builds are independent of the tools on PATH. Deploy only
# libarchive's DLL, with deflate and LZMA built into it for ZIP, 7z and tar streams.
set(prefix "${ROOT}/sdk")
set(base -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=${prefix}")
run(-S zlib-1.4 -B zlib ${base} -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_TESTING=OFF)
run(--build zlib --parallel 4 --target install)
run(-S xz-5.8.5 -B xz ${base} -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF
    -DXZ_NLS=OFF -DXZ_DOC=OFF -DXZ_TOOL_XZ=OFF -DXZ_TOOL_XZDEC=OFF -DXZ_TOOL_LZMADEC=OFF
    -DXZ_TOOL_LZMAINFO=OFF)
run(--build xz --parallel 4 --target install)

run(-S libarchive-3.8.12 -B obj ${base} "-DCMAKE_PREFIX_PATH=${prefix}"
    "-DZLIB_LIBRARY_RELEASE=${prefix}/lib/libzs.lib" "-DZLIB_INCLUDE_DIR=${prefix}/include"
    "-DLIBLZMA_LIBRARY_RELEASE=${prefix}/lib/lzma.lib" "-DLIBLZMA_INCLUDE_DIR=${prefix}/include"
    -DBUILD_SHARED_LIBS=ON -DENABLE_ZLIB=ON -DENABLE_LZMA=ON
    -DENABLE_OPENSSL=OFF -DENABLE_MD=OFF -DENABLE_LIBB2=OFF -DENABLE_CNG=OFF
    -DENABLE_LZ4=OFF -DENABLE_ZSTD=OFF -DENABLE_BZip2=OFF -DENABLE_ICONV=OFF
    -DENABLE_LIBXML2=OFF -DENABLE_BSDXML=OFF -DENABLE_EXPAT=OFF -DENABLE_WIN32_XMLLITE=OFF
    -DENABLE_PCREPOSIX=OFF -DENABLE_PCRE2POSIX=OFF -DENABLE_TEST=OFF -DENABLE_TAR=OFF
    -DENABLE_CAT=OFF -DENABLE_UNZIP=OFF -DENABLE_CPIO=OFF -DENABLE_WERROR=OFF)
file(READ "${ROOT}/obj/config.h" config)
if(NOT config MATCHES "define HAVE_LIBLZMA 1" OR NOT config MATCHES "define HAVE_LIBZ 1")
    message(FATAL_ERROR "Missing deflate or LZMA support in archive SDK")
endif()
run(--build obj --parallel 4 --target archive)
file(COPY "${ROOT}/libarchive-3.8.12/libarchive/archive.h"
    "${ROOT}/libarchive-3.8.12/libarchive/archive_entry.h" DESTINATION "${prefix}/include")
file(COPY_FILE "${ROOT}/obj/bin/archive.dll" "${ROOT}/archive.dll" ONLY_IF_DIFFERENT)
file(COPY_FILE "${ROOT}/obj/libarchive/archive.lib" "${ROOT}/archive.lib" ONLY_IF_DIFFERENT)
file(TOUCH "${ROOT}/ready")
