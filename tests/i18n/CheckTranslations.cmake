cmake_minimum_required(VERSION 3.25)

# Extract into private copies so CTest never writes to the source tree.
file(MAKE_DIRECTORY "${CHECK_DIR}")
foreach(catalog IN LISTS CATALOGS)
    get_filename_component(name "${catalog}" NAME_WE)
    set(copy "${CHECK_DIR}/${name}.ts")
    file(COPY_FILE "${SOURCE_DIR}/${catalog}" "${copy}")
    execute_process(
        COMMAND "${LUPDATE}" "${SOURCE_DIR}/src"
            -locations none -source-language en -no-obsolete -warnings-are-errors
            -disable-heuristic similartext -disable-heuristic sametext -ts "${copy}"
        COMMAND_ERROR_IS_FATAL ANY
    )
    execute_process(
        COMMAND "${LRELEASE}" -fail-on-unfinished -fail-on-invalid "${copy}"
            -qm "${CHECK_DIR}/${name}.qm"
        COMMAND_ERROR_IS_FATAL ANY
    )
endforeach()
