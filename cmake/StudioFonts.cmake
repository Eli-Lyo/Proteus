# Only build the optional font worker with Studio. The JPEG XL kit already
# supplies Brotli's runtime, headers and encoder sources. Import the same DLLs.
set(font_root "${PROJECT_BINARY_DIR}/studio-fonts")
set(font_woff_src table_tags.cc variable_length.cc woff2_common.cc woff2_dec.cc woff2_out.cc)
list(TRANSFORM font_woff_src PREPEND "${font_root}/woff2/src/")
set(font_brotli_src backward_references_hq.c backward_references.c bit_cost.c block_splitter.c
    brotli_bit_stream.c cluster.c command.c compound_dictionary.c compress_fragment_two_pass.c
    compress_fragment.c dictionary_hash.c encode.c encoder_dict.c entropy_encode.c fast_log.c
    histogram.c literal_cost.c memory.c metablock.c static_dict_lut.c static_dict.c static_init.c
    utf8_util.c)
list(TRANSFORM font_brotli_src PREPEND "${font_root}/brotli/enc/")
set(font_imports "${font_root}/brotlicommon.lib" "${font_root}/brotlidec.lib")
set(font_prepare "${PROJECT_SOURCE_DIR}/tools/fonts/Prepare.cmake")
add_custom_command(OUTPUT "${font_root}/ready"
    BYPRODUCTS ${font_woff_src} ${font_brotli_src} ${font_imports}
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${font_root}" "-DCACHE_DIR=${ENGINEER_CODEC_CACHE}"
        "-DCODECS=${codec_root}" -P "${font_prepare}"
    DEPENDS engineer_codecs "${codec_root}/ready" "${font_prepare}"
    COMMENT "Preparing WOFF2 and the Studio font encoder" VERBATIM)
add_custom_target(engineer_font_sources DEPENDS "${font_root}/ready")
add_library(engineer_font_codec STATIC EXCLUDE_FROM_ALL ${font_woff_src} ${font_brotli_src})
add_dependencies(engineer_font_codec engineer_font_sources)
target_include_directories(engineer_font_codec SYSTEM PUBLIC "${font_root}/woff2/include"
    "${font_root}/woff2/src" "${font_root}/brotli/include")
if(MSVC)
    target_compile_options(engineer_font_codec PRIVATE /W0
        "$<$<COMPILE_LANGUAGE:C>:/FI${PROJECT_SOURCE_DIR}/tools/fonts/BrotliLink.h>")
endif()
target_sources(engineer_import PRIVATE src/engines/fonts/Fonts.cpp src/engines/fonts/Fonts.h)
target_include_directories(engineer_import PRIVATE "${PROJECT_SOURCE_DIR}/tools")
add_executable(engineer_fonts EXCLUDE_FROM_ALL tools/fonts/Main.cpp tools/fonts/Protocol.h)
add_dependencies(engineer_fonts engineer_font_sources)
set_target_properties(engineer_fonts engineer_font_codec PROPERTIES AUTOMOC OFF AUTOUIC OFF
    RUNTIME_OUTPUT_DIRECTORY "${font_root}/$<CONFIG>")
target_link_libraries(engineer_fonts PRIVATE Qt6::Core engineer_font_codec engineer_zip ${font_imports})
if(MSVC)
    target_link_options(engineer_fonts PRIVATE /Brepro)
endif()
set(studio_font_files "$<TARGET_FILE:engineer_fonts>")
set(studio_font_notices "${PROJECT_SOURCE_DIR}/third_party/studio-fonts")
