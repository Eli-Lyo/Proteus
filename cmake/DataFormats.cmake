# Two small static readers for the core. Cache the checked archives separately
# from the SDK and stage the licenses even when packaging just engineer_app.
set(data_sdk "${PROJECT_BINARY_DIR}/engines/data")
function(engineer_config_reader name url hash)
    set(dir "${ENGINEER_TOOL_CACHE}/data")
    set(archive "${dir}/${name}.tar.gz")
    file(MAKE_DIRECTORY "${dir}" "${data_sdk}")
    if(NOT EXISTS "${archive}")
        file(DOWNLOAD "${url}" "${archive}.part" EXPECTED_HASH "SHA256=${hash}"
            TLS_VERIFY ON TIMEOUT 180)
        file(RENAME "${archive}.part" "${archive}")
    endif()
    file(SHA256 "${archive}" actual)
    if(NOT actual STREQUAL hash)
        message(FATAL_ERROR "Unexpected checksum for ${archive}")
    endif()
    if(NOT EXISTS "${data_sdk}/${name}/.${hash}")
        file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${data_sdk}")
        file(TOUCH "${data_sdk}/${name}/.${hash}")
    endif()
endfunction()

engineer_config_reader(libyaml-0.2.7
    "https://codeload.github.com/yaml/libyaml/tar.gz/refs/tags/0.2.7"
    7f76964485c67dc4e1537fdfd4ad5c8772bcef501c5451b617e43f831034994e)
engineer_config_reader(tomlplusplus-3.4.0
    "https://codeload.github.com/marzer/tomlplusplus/tar.gz/refs/tags/v3.4.0"
    8517f65938a4faae9ccf8ebb36631a38c1cadfb5efa85d9a72e15b9e97d25155)

set(yaml_sdk "${data_sdk}/libyaml-0.2.7")
set(toml_sdk "${data_sdk}/tomlplusplus-3.4.0")
add_library(engineer_yaml STATIC "${yaml_sdk}/src/api.c" "${yaml_sdk}/src/parser.c"
    "${yaml_sdk}/src/reader.c" "${yaml_sdk}/src/scanner.c")
set_target_properties(engineer_yaml PROPERTIES AUTOMOC OFF AUTOUIC OFF)
target_compile_definitions(engineer_yaml PUBLIC YAML_DECLARE_STATIC PRIVATE _CRT_SECURE_NO_WARNINGS
    YAML_VERSION_MAJOR=0 YAML_VERSION_MINOR=2 YAML_VERSION_PATCH=7 YAML_VERSION_STRING="0.2.7")
target_include_directories(engineer_yaml SYSTEM PUBLIC "${yaml_sdk}/include")
if(MSVC)
    target_compile_options(engineer_yaml PRIVATE /W0)
endif()

# toml++ limits nested values, but a single dotted key can create arbitrarily
# deep table trees before the adapter sees them. Bound these during parsing too.
file(READ "${toml_sdk}/toml.hpp" toml_header)
string(REPLACE "key_buffer.push_back(key_segment, key_begin, key_end);"
    "if (key_buffer.size() >= max_nested_values)
                    set_error_and_return_default(\"too many dotted key components\"sv);
                key_buffer.push_back(key_segment, key_begin, key_end);"
    toml_header "${toml_header}")
file(WRITE "${data_sdk}/toml.hpp.tmp" "${toml_header}")
unset(toml_header)
file(COPY_FILE "${data_sdk}/toml.hpp.tmp" "${data_sdk}/toml.hpp" ONLY_IF_DIFFERENT)
file(REMOVE "${data_sdk}/toml.hpp.tmp")
target_sources(engineer_import PRIVATE src/engines/data/ConfigFormats.cpp src/engines/data/ConfigFormats.h)
target_include_directories(engineer_import SYSTEM PRIVATE "${data_sdk}")
target_link_libraries(engineer_import PRIVATE engineer_yaml)

set(data_notices "${ENGINEER_APP_DIR}/notices/data")
set(data_sources "${PROJECT_SOURCE_DIR}/third_party/data/SOURCES.txt")
add_custom_command(OUTPUT "${data_notices}/libyaml-LICENSE.txt" "${data_notices}/tomlplusplus-LICENSE.txt"
        "${data_notices}/SOURCES.txt"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${data_notices}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${yaml_sdk}/License"
        "${data_notices}/libyaml-LICENSE.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${toml_sdk}/LICENSE"
        "${data_notices}/tomlplusplus-LICENSE.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${data_sources}" "${data_notices}/SOURCES.txt"
    DEPENDS "${yaml_sdk}/License" "${toml_sdk}/LICENSE" "${data_sources}" VERBATIM)
add_custom_target(engineer_data_notices DEPENDS "${data_notices}/SOURCES.txt")
add_dependencies(engineer_tools engineer_data_notices)
