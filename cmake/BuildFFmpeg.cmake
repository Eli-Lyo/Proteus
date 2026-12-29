cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/FFmpeg.cmake")
file(MAKE_DIRECTORY "${ROOT}/sdk" "${CACHE_DIR}")
file(LOCK "${ROOT}/ffmpeg.lock" GUARD PROCESS TIMEOUT 1800)
set(sdk "${ROOT}/sdk/${ffmpeg_sdk_name}")
file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" recipe)
file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/FFmpeg.cmake" inventory)
set(runtime_pins "${CMAKE_CURRENT_LIST_DIR}/../third_party/redistribution/MediaRuntime.tsv")
file(SHA256 "${runtime_pins}" pins)
set(iconv_recipe "${CMAKE_CURRENT_LIST_DIR}/BuildMediaIconv.cmake")
include("${iconv_recipe}")
file(SHA256 "${iconv_recipe}" iconv_hash)
file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/../third_party/redistribution/MediaPatches.tsv" patch_hash)
set(studio_media OFF)
include("${CMAKE_CURRENT_LIST_DIR}/MediaCodecs.cmake")
set(key "${media_key}-${recipe}-${inventory}-${pins}-${iconv_hash}-${patch_hash}")
if(EXISTS "${ROOT}/libiconv.sha256" AND EXISTS "${sdk}/ready" AND EXISTS "${ROOT}/runtime-verified.tsv" AND EXISTS "${ROOT}/link-maps/avcodec-63.dll.map")
    file(READ "${sdk}/ready" found)
    foreach(path IN LISTS ffmpeg_bins ffmpeg_notices)
        if(NOT EXISTS "${sdk}/${path}")
            set(found "")
        endif()
    endforeach()
    if(found STREQUAL key)
        file(TOUCH "${sdk}/ready")
        return()
    endif()
endif()

# Build once for both configurations. All tools and sources are local to the
# build or the verified archive cache. No MSYS2 installation or PATH changes.
find_program(GIT_EXECUTABLE git REQUIRED)
get_filename_component(git_bin "${GIT_EXECUTABLE}" DIRECTORY)
find_program(bash bash.exe PATHS "${git_bin}/../bin" "${git_bin}/../usr/bin" NO_DEFAULT_PATH REQUIRED)
get_filename_component(git_shell "${bash}" DIRECTORY)
get_filename_component(git_usr "${git_shell}/../usr/bin" ABSOLUTE)
if(NOT EXISTS "${git_usr}/msys-2.0.dll")
    set(git_usr "${git_shell}")
endif()
file(REAL_PATH "${ROOT}" parent)
string(RANDOM LENGTH 12 token)
set(work "${parent}/ffmpeg-build-${token}")
file(MAKE_DIRECTORY "${work}/obj" "${work}/deps/lib" "${work}/tmp" "${work}/sys" "${work}/tool")
message(STATUS "Building shared FFmpeg 9.1 in ${work}")

function(fetch name url sha)
    file(LOCK "${CACHE_DIR}/${name}.lock" GUARD FUNCTION TIMEOUT 1800)
    set(file "${CACHE_DIR}/${name}")
    if(NOT EXISTS "${file}")
        message(STATUS "Fetching ${name}")
        file(DOWNLOAD "${url}/${name}" "${file}.part" TLS_VERIFY ON
            EXPECTED_HASH "SHA256=${sha}" TIMEOUT 1200)
        file(RENAME "${file}.part" "${file}")
    endif()
    file(SHA256 "${file}" actual)
    if(NOT actual STREQUAL sha)
        message(FATAL_ERROR "SHA-256 mismatch for ${file}")
    endif()
    set(archive "${file}" PARENT_SCOPE)
endfunction()

# Pin the entire toolchain, including the libraries linked statically.
fetch("x86_64-15.2.0-release-win32-seh-msvcrt-rt_v13-rev1.7z"
    "https://github.com/niXman/mingw-builds-binaries/releases/download/15.2.0-rt_v13-rev1"
    "70b153eb861bfacfee07d2901c9c2382ffdfa0bd2a027a8c00d78db40fae4d7f")
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${work}/compiler")
set(mingw "${work}/compiler/mingw64")
file(STRINGS "${runtime_pins}" runtime_rows)
list(POP_FRONT runtime_rows)
foreach(row IN LISTS runtime_rows)
    string(REPLACE "\t" ";" fields "${row}")
    list(GET fields 0 name)
    list(GET fields 1 expected)
    file(SHA256 "${mingw}/${name}" actual)
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "Unexpected MinGW runtime input: ${name}")
    endif()
endforeach()
file(COPY_FILE "${runtime_pins}" "${ROOT}/runtime-verified.tsv")
fetch("ffmpeg-9.1.tar.xz" "https://ffmpeg.org/releases"
    "1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433")
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${work}")
fetch("make-4.4.1-3-x86_64.pkg.tar.zst" "https://repo.msys2.org/msys/x86_64"
    "af0bdba17f06fe037f0194069adaa31a8fe45f1a11381501896aea1fae37bd5d")
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${work}/tool" PATTERNS "usr/bin/make.exe")
function(mingw_package name sha)
    fetch("mingw-w64-x86_64-${name}-any.pkg.tar.zst" "https://repo.msys2.org/mingw/mingw64" "${sha}")
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${work}/sys" PATTERNS "mingw64/*")
endfunction()
mingw_package("lame-4.1-1"
    "b64c390c88d0d000970ba9380ee2ef2257b73b1de11690f7a2f0e5e88ca36e29")
mingw_package("libogg-1.3.6-1"
    "7ef9ec16403e1489a37c3a5ce58b083408ba694c6882e673639e2250df98bb8b")
mingw_package("libvorbis-1.3.7-3"
    "3d68dc3ccb32f0ea230a4bbc19c8fd440893058437c49864c4e26b12d6cb078a")
mingw_package("libvpx-1.17.0-1"
    "59801c4a1a8cc76211a16f355121632ebc52e2f7eefb592e9b6885d81833e476")
mingw_package("opus-1.6.1-2"
    "fae981c518ed1ff2c5264eb5a0d590ec1d2ebb222defb2253ca85b2154fd8c04")
mingw_package("nasm-3.02-1"
    "63493c3f1ee2ea71727acfc338c53a6f5a18d1c2c21cdb5d39dea227756e2fe4")
mingw_package("pkgconf-1~3.0.11-2"
    "f2beb7911203aa75d54ca48606a5d2bf3fa49b7c187b10a13f680cd8d2232139")
mingw_package("zlib-1.4-3"
    "5b9d8501886814d21a621635c28855737218c21dac97701a71b66e4ae8cd5e7e")
mingw_package("dav1d-1.5.5-1"
    "b0927f93430f792d9e53c1748023f238928ab01d7c16f20bc8026cad4d295bc4")
mingw_package("mpg123-1.34.1-1"
    "f9f725656a2557a186255f2143979990d210425d46eba06fd8593004a13e82fe")

# Use only the verified codec archives from the local SDK.
set(sys "${work}/sys/mingw64")
set(prefix "${work}/deps")
file(COPY "${sys}/include" DESTINATION "${prefix}")
file(COPY "${sys}/lib/pkgconfig"
    "${mingw}/x86_64-w64-mingw32/lib/libpthread.a"
    "${mingw}/x86_64-w64-mingw32/lib/libwinpthread.a" DESTINATION "${prefix}/lib")
foreach(lib dav1d mp3lame mpg123 ogg opus vorbis vorbisenc vpx z)
    file(COPY "${sys}/lib/lib${lib}.a" DESTINATION "${prefix}/lib")
endforeach()
set(ENV{PATH} "${work}/tool/usr/bin;${sys}/bin;${mingw}/bin;${git_usr};$ENV{SystemRoot}/System32;$ENV{SystemRoot}")
set(ENV{HOME} "${work}")
set(ENV{TMP} "${work}/tmp")
set(ENV{TEMP} "${work}/tmp")
set(ENV{LC_ALL} "C")
set(ENV{LANG} "C")
set(ENV{PKG_CONFIG_LIBDIR} "${prefix}/lib/pkgconfig")
unset(ENV{PKG_CONFIG_PATH})
set(ENV{MSYS2_ARG_CONV_EXCL} "--prefix=;--extra-cflags=;--extra-ldflags=;--extra-libs=")
# Only allow listed software codecs and the Windows Media Foundation bridges.
set(ENV{SOURCE_DATE_EPOCH} "1782864000")
build_media_iconv()
set(flags
    --disable-static
    --enable-shared
    --enable-gpl
    --enable-version3
    --disable-doc
    --disable-ffplay
    --disable-debug
    --disable-autodetect
    --disable-network
    --disable-hwaccels
    --disable-devices
    --enable-indev=lavfi
    --disable-protocols
    --enable-protocol=file,pipe,fd
    ${media_options}
    --disable-filters
    --enable-filter=abuffer,abuffersink,aformat,anull,anullsrc,aresample,atrim,buffer,buffersink,crop,format,fps,hflip,null,pad,pan,rotate,scale,setpts,setsar,sine,testsrc2,transpose,trim,vflip
    --enable-zlib
    --enable-libdav1d
    --enable-libmp3lame
    --enable-libopus
    --enable-libvorbis
    --enable-libvpx
    --enable-w32threads
    --pkg-config=pkg-config
    --pkg-config-flags=--static
    --disable-stripping
    "--extra-libs=-lmpg123 -lshlwapi"
    # FFmpeg embeds its configuration. Keep SDK paths relative to the obj directory.
    "--extra-cflags=-I../deps/include"
    "--extra-ldflags=-L../deps/lib -static-libgcc -Wl,--no-insert-timestamp,-Map=.")
function(run_build step)
    execute_process(COMMAND "${bash}" --noprofile --norc ${ARGN}
        WORKING_DIRECTORY "${work}/obj" RESULT_VARIABLE status
        OUTPUT_FILE "${work}/${step}.log" ERROR_FILE "${work}/${step}.log")
    if(NOT status STREQUAL "0")
        message(FATAL_ERROR "FFmpeg ${step} failed. See ${work}/${step}.log")
    endif()
endfunction()
string(JOIN "\n" options ${flags})
file(WRITE "${ROOT}/configure-options.txt" "${options}\n")
run_build(configure ../ffmpeg-9.1/configure ${flags})
cmake_host_system_information(RESULT threads QUERY NUMBER_OF_LOGICAL_CORES)
if(threads GREATER 12)
    set(threads 12)
endif()
run_build(make -c "make -j${threads} ffmpeg.exe ffprobe.exe")

file(MAKE_DIRECTORY "${sdk}")
foreach(name IN LISTS ffmpeg_bins)
    string(REGEX REPLACE "-[0-9]+\\.dll$" "" library "${name}")
    if(library STREQUAL name)
        set(input "${work}/obj/${name}")
    else()
        set(input "${work}/obj/lib${library}/${name}")
    endif()
    execute_process(COMMAND "${mingw}/bin/strip.exe" --strip-all -o "${sdk}/${name}" "${input}"
        COMMAND_ERROR_IS_FATAL ANY)
endforeach()
file(COPY_FILE "${work}/ffmpeg-9.1/COPYING.GPLv3" "${sdk}/LICENSE")
file(COPY "${work}/ffmpeg-9.1/LICENSE.md" DESTINATION "${sdk}")
list(JOIN flags " " options)
string(REPLACE "${prefix}" "<codec-sdk>" options "${options}")
file(WRITE "${sdk}/README.txt" "FFmpeg 9.1 for Windows x64, built from https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz\n"
    "See LICENSE, LICENSE.md and notices/ for the third-party components.\n"
    "Configure options: ${options}\n")
# Exercise the deployed set without the compiler or any build-time DLLs.
set(ENV{PATH} "$ENV{SystemRoot}/System32;$ENV{SystemRoot}")
foreach(frontend ffmpeg ffprobe)
    execute_process(COMMAND "${sdk}/${frontend}.exe" -version WORKING_DIRECTORY "${sdk}"
        OUTPUT_VARIABLE version RESULT_VARIABLE status TIMEOUT 15)
    if(NOT status STREQUAL "0" OR NOT version MATCHES "--enable-shared")
        message(FATAL_ERROR "Shared FFmpeg failed the standalone check for ${frontend}")
    endif()
endforeach()
# Keep private link maps outside the payload. Only a sanitized inventory is shipped.
file(GLOB link_maps "${work}/obj/*.dll.map" "${work}/obj/*.exe.map")
if(NOT link_maps)
    message(FATAL_ERROR "Missing FFmpeg linker maps")
endif()
file(MAKE_DIRECTORY "${ROOT}/link-maps")
file(COPY ${link_maps} DESTINATION "${ROOT}/link-maps")
file(WRITE "${sdk}/ready" "${key}")
file(REAL_PATH "${work}" resolved)
if(resolved STREQUAL work)
    file(REMOVE_RECURSE "${work}")
endif()
