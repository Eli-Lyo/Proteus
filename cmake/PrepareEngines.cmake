cmake_minimum_required(VERSION 3.25)
file(MAKE_DIRECTORY "${CACHE_DIR}" "${ROOT}" "${ROOT}/sdk")

# Share the extracted SDK between configurations.
file(LOCK "${ROOT}/prepare.lock" GUARD PROCESS TIMEOUT 1500)
file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" key)
if(EXISTS "${ROOT}/ready")
    file(READ "${ROOT}/ready" previous)
    foreach(required IN LISTS REQUIRED_FILES)
        if(NOT EXISTS "${required}")
            set(previous "")
            break()
        endif()
    endforeach()
    if(previous STREQUAL key)
        return()
    endif()
endif()

# Only the build downloads tools. A populated cache supports a completely offline rebuild.
function(verified_archive filename url sha)
    set(path "${CACHE_DIR}/${filename}")
    if(NOT EXISTS "${path}")
        message(STATUS "Fetching ${filename}")
        file(DOWNLOAD "${url}" "${path}.part" TLS_VERIFY ON
             EXPECTED_HASH "SHA256=${sha}" TIMEOUT 1200)
        file(RENAME "${path}.part" "${path}")
    endif()
    file(SHA256 "${path}" actual)
    if(NOT actual STREQUAL sha)
        message(FATAL_ERROR "SHA-256 mismatch for ${path}")
    endif()
    set(archive "${path}" PARENT_SCOPE)
endfunction()

verified_archive("miniz-3.1.2.zip"
    "https://github.com/richgel999/miniz/releases/download/3.1.2/miniz-3.1.2.zip"
    "f0446d863f9c19926ad9483c523fdc42e42b8d4a6a431d27e09d49c79a140d9a")
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${ROOT}/sdk/miniz"
     PATTERNS miniz.c miniz.h LICENSE)

verified_archive("pdfium-win-x64-8230.tgz"
    "https://github.com/bblanchon/pdfium-binaries/releases/download/chromium/8230/pdfium-win-x64.tgz"
    "87e9e231c61305fb571cd18e2fa19f9d95a2f3604bd2214a82153da9bfaebdfa")
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${ROOT}/sdk/pdfium")

foreach(required IN LISTS REQUIRED_FILES)
    if(NOT EXISTS "${required}")
        message(FATAL_ERROR "Missing conversion component after extraction: ${required}")
    endif()
endforeach()
file(WRITE "${ROOT}/ready" "${key}")
