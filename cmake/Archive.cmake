# Build once for Debug and Release. Only the worker loads libarchive, so a
# normal application launch is independent of archive formats and dependencies.
set(archive_root "${engine_root}/archive")
set(archive_build "${PROJECT_SOURCE_DIR}/tools/archive/Build.cmake")
set(archive_sdk_files "${archive_root}/archive.dll" "${archive_root}/archive.lib"
    "${archive_root}/sdk/include/archive.h" "${archive_root}/sdk/include/archive_entry.h")
add_custom_command(
    OUTPUT "${archive_root}/ready"
    BYPRODUCTS ${archive_sdk_files}
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${archive_root}" "-DCACHE_DIR=${ENGINEER_TOOL_CACHE}/archive"
        -P "${archive_build}"
    DEPENDS "${archive_build}"
    COMMENT "Building libarchive with deflate and LZMA"
    VERBATIM)
add_custom_target(engineer_archive_sdk DEPENDS "${archive_root}/ready")

add_executable(engineer_archive tools/archive/Main.cpp src/engines/archive/Protocol.h)
set_target_properties(engineer_archive PROPERTIES AUTOMOC OFF AUTOUIC OFF
    RUNTIME_OUTPUT_DIRECTORY "${engine_runtime}/archive")
add_dependencies(engineer_archive engineer_archive_sdk)
target_include_directories(engineer_archive PRIVATE src)
target_include_directories(engineer_archive SYSTEM PRIVATE "${archive_root}/sdk/include")
target_link_libraries(engineer_archive PRIVATE Qt6::Core "${archive_root}/archive.lib")
target_sources(engineer_import PRIVATE src/engines/archive/Archive.h src/engines/archive/Archive.cpp
    src/engines/archive/Protocol.h)
set(archive_runtime "${engine_runtime}/archive")
set(archive_notices "${archive_runtime}/notices")
set(archive_sources "${PROJECT_SOURCE_DIR}/third_party/archive/SOURCES.txt")
add_custom_command(
    OUTPUT "${archive_runtime}/archive.dll" "${archive_notices}/SOURCES.txt"
        "${archive_notices}/libarchive-COPYING.txt" "${archive_notices}/xz-COPYING.txt"
        "${archive_notices}/xz-0BSD.txt" "${archive_notices}/zlib-LICENSE.txt"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${archive_notices}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${archive_root}/archive.dll" "${archive_runtime}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${archive_sources}" "${archive_notices}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${archive_root}/libarchive-3.8.12/COPYING"
        "${archive_notices}/libarchive-COPYING.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${archive_root}/xz-5.8.5/COPYING"
        "${archive_notices}/xz-COPYING.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${archive_root}/xz-5.8.5/COPYING.0BSD"
        "${archive_notices}/xz-0BSD.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${archive_root}/zlib-1.4/LICENSE"
        "${archive_notices}/zlib-LICENSE.txt"
    DEPENDS "${archive_root}/ready" "${archive_sources}"
    COMMENT "Staging archive library and notices"
    VERBATIM)
add_custom_target(engineer_archive_runtime DEPENDS "${archive_runtime}/archive.dll")
add_dependencies(engineer_archive_runtime engineer_archive_sdk)
add_dependencies(engineer_tools engineer_archive engineer_archive_runtime)

if(BUILD_TESTING)
    find_package(Qt6 6.12 REQUIRED COMPONENTS Test)
    add_executable(engineer_archive_tests tests/archive/tst_Archive.cpp tests/fixtures/TestTools.cpp)
    set_target_properties(engineer_archive_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/tests/$<CONFIG>")
    engineer_group_autogen(engineer_archive_tests)
    target_link_libraries(engineer_archive_tests PRIVATE engineer_import engineer_zip Qt6::Test)
    target_compile_definitions(engineer_archive_tests PRIVATE ENGINEER_TEST_TOOLS="${engine_runtime}")
    add_dependencies(engineer_archive_tests engineer_codec_runtime engineer_tools)
    add_test(NAME archive.convert COMMAND engineer_archive_tests)
    set_tests_properties(archive.convert PROPERTIES ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1"
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;PATH=path_list_prepend:${ENGINEER_APP_DIR}"
        TIMEOUT 90)
endif()
