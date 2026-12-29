cmake_minimum_required(VERSION 3.25)

file(MAKE_DIRECTORY "${ROOT}" "${CACHE_DIR}")
file(LOCK "${ROOT}/build.lock" GUARD PROCESS TIMEOUT 900)
set(ENV{CL} "$ENV{CL} /utf-8")

function(fetch name url hash)
    set(archive "${CACHE_DIR}/${name}.tar.gz")
    if(NOT EXISTS "${archive}")
        message(STATUS "Fetching ${name}")
        file(DOWNLOAD "${url}" "${archive}.part" EXPECTED_HASH "SHA256=${hash}"
            TLS_VERIFY ON TIMEOUT 300)
        file(RENAME "${archive}.part" "${archive}")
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

if(LOCAL_RAW)
    file(REAL_PATH "${LOCAL_RAW}" raw_source)
else()
    fetch(LibRaw-0.22.3 "https://codeload.github.com/LibRaw/LibRaw/tar.gz/refs/tags/0.22.3"
        7edf96c5b70cff88980a02ab0fc8af125cb6a4a377985573c654439d9d02355c)
    set(raw_source "${ROOT}/LibRaw-0.22.3")
endif()
fetch(libjpeg-turbo-3.2.0 "https://codeload.github.com/libjpeg-turbo/libjpeg-turbo/tar.gz/refs/tags/3.2.0"
    980dd81f425082aa6d7c9e47fef27554ce7a9ffc8e2f6e863b97d263c5c50858)
fetch(zlib-1.4 "https://codeload.github.com/madler/zlib/tar.gz/refs/tags/v1.4"
    4331355048e286908260fdbeaa0b8cf75ceaf2907c75855a093a6487c7032aaa)

# The JPEG API and zlib inflate routines are private to this one DLL. No extra
# runtime DLLs or changes to Qt's own bundled codecs are required.
function(run)
    execute_process(COMMAND ${ARGV} WORKING_DIRECTORY "${ROOT}" COMMAND_ERROR_IS_FATAL ANY)
endfunction()
run("${CMAKE_COMMAND}" -S libjpeg-turbo-3.2.0 -B jpeg -G Ninja -DCMAKE_BUILD_TYPE=Release
    -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_CRT_DLL=ON -DWITH_TOOLS=OFF
    -DWITH_TESTS=OFF -DWITH_TURBOJPEG=OFF -DWITH_SIMD=OFF)
run("${CMAKE_COMMAND}" --build jpeg --parallel 6 --target jpeg-static)

# Mirror the upstream MSVC DLL source list. The three *_ph sources are stub
# implementations for development-only builds without the normal pipeline.
file(WRITE "${ROOT}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.25)
project(EngineerLibRaw C CXX)
file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${raw}/src/*.cpp")
list(FILTER sources EXCLUDE REGEX "_ph[.]cpp$")
add_library(libraw SHARED ${sources}
    zlib-1.4/adler32.c zlib-1.4/crc32.c zlib-1.4/inffast.c zlib-1.4/inflate.c
    zlib-1.4/inftrees.c zlib-1.4/uncompr.c zlib-1.4/zutil.c)
target_include_directories(libraw PRIVATE "${raw}" zlib-1.4 jpeg libjpeg-turbo-3.2.0/src)
target_compile_definitions(libraw PRIVATE LIBRAW_BUILDLIB USE_JPEG USE_ZLIB)
target_compile_options(libraw PRIVATE /w /Gy /Gw)
target_link_options(libraw PRIVATE /Brepro /OPT:REF /OPT:ICF)
target_link_libraries(libraw PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/jpeg/jpeg-static.lib" ws2_32)
]=])
run("${CMAKE_COMMAND}" -S . -B obj -G Ninja -DCMAKE_BUILD_TYPE=Release "-Draw:PATH=${raw_source}")
run("${CMAKE_COMMAND}" --build obj --parallel 6 --target libraw)
foreach(name libraw.dll libraw.lib)
    file(COPY_FILE "${ROOT}/obj/${name}" "${ROOT}/${name}" ONLY_IF_DIFFERENT)
endforeach()
file(COPY "${raw_source}/libraw" DESTINATION "${ROOT}/include")
file(TOUCH "${ROOT}/ready")
