find_package(Qt6 6.12 REQUIRED COMPONENTS Test)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")

add_executable(engineer_tests ui/tst_MainWindow.cpp)
target_compile_definitions(engineer_tests PRIVATE EXPECTED_VERSION="${PROTEUS_VERSION}")
target_link_libraries(engineer_tests PRIVATE engineer_ui Qt6::Test)

add_executable(engineer_import_tests ui/tst_Import.cpp)
target_link_libraries(engineer_import_tests PRIVATE engineer_ui engineer_import Qt6::Test)

add_executable(engineer_image_tests image/tst_ImageReader.cpp)
target_link_libraries(engineer_image_tests PRIVATE engineer_image Qt6::Test)

add_executable(engineer_conversion_tests image/tst_Conversion.cpp)
target_link_libraries(engineer_conversion_tests PRIVATE engineer_import engineer_image Qt6::Test)

add_executable(engineer_category_tests ui/tst_Categories.cpp)
target_link_libraries(engineer_category_tests PRIVATE engineer_ui engineer_import Qt6::Test)
set(image_test_targets engineer_import_tests engineer_image_tests engineer_conversion_tests engineer_category_tests)
foreach(target IN LISTS image_test_targets)
    target_sources(${target} PRIVATE fixtures/TestImages.h)
    target_include_directories(${target} PRIVATE fixtures)
    target_compile_definitions(${target} PRIVATE
        HEIF_TEST_DATA="${codec_root}/src/heif/tests/data"
        LOCAL_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
endforeach()

add_executable(engineer_pro_tests image/tst_ProImaging.cpp image/ProLayerFixtures.h)
target_link_libraries(engineer_pro_tests PRIVATE engineer_import engineer_image engineer_zip Qt6::Test)
target_include_directories(engineer_pro_tests PRIVATE fixtures)
target_compile_definitions(engineer_pro_tests PRIVATE HEIF_TEST_DATA="${codec_root}/src/heif/tests/data"
    LOCAL_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

add_executable(engineer_media_tests media/tst_Media.cpp)
target_link_libraries(engineer_media_tests PRIVATE engineer_import Qt6::Test)
add_executable(engineer_page_tests documents/tst_PageTools.cpp)
target_link_libraries(engineer_page_tests PRIVATE engineer_import Qt6::Gui Qt6::Test)
add_executable(engineer_document_tests documents/tst_Documents.cpp)
target_link_libraries(engineer_document_tests PRIVATE engineer_import engineer_zip Qt6::Test)
add_executable(engineer_installer_tests documents/tst_OfficeInstaller.cpp)
target_link_libraries(engineer_installer_tests PRIVATE engineer_import engineer_zip Qt6::Test)
add_executable(engineer_audio_pack_tests proaudio/tst_ProAudio.cpp)
target_link_libraries(engineer_audio_pack_tests PRIVATE engineer_import Qt6::Test)
add_executable(engineer_vector_tests vector/tst_Vector.cpp)
target_link_libraries(engineer_vector_tests PRIVATE engineer_import Qt6::Gui Qt6::Test)
add_executable(engineer_subtitle_tests provideo/tst_Subtitle.cpp)
target_link_libraries(engineer_subtitle_tests PRIVATE engineer_import Qt6::Test)
add_executable(engineer_video_pack_tests provideo/tst_ProVideo.cpp)
target_link_libraries(engineer_video_pack_tests PRIVATE engineer_import Qt6::Test)
add_executable(engineer_hdr_tests image/tst_StudioHdr.cpp)
target_link_libraries(engineer_hdr_tests PRIVATE engineer_import Qt6::Gui Qt6::Test)
add_executable(engineer_color_tests color/tst_Color.cpp)
target_link_libraries(engineer_color_tests PRIVATE engineer_import Qt6::Gui Qt6::Test)
add_executable(engineer_font_tests fonts/tst_Fonts.cpp)
target_link_libraries(engineer_font_tests PRIVATE engineer_import Qt6::Test)
add_executable(engineer_data_tests data/tst_Data.cpp)
target_link_libraries(engineer_data_tests PRIVATE engineer_import Qt6::Test)
set(test_targets engineer_data_tests engineer_font_tests engineer_color_tests engineer_hdr_tests engineer_video_pack_tests engineer_subtitle_tests engineer_audio_pack_tests engineer_vector_tests engineer_page_tests engineer_tests engineer_pro_tests ${image_test_targets} engineer_media_tests engineer_document_tests engineer_installer_tests)
engineer_group_autogen(${test_targets})
foreach(target IN LISTS test_targets)
    add_dependencies(${target} engineer_codec_runtime engineer_tools)
    target_sources(${target} PRIVATE fixtures/TestTools.cpp)
    target_compile_definitions(${target} PRIVATE ENGINEER_TEST_TOOLS="${engine_runtime}")
endforeach()

add_test(NAME data.convert COMMAND engineer_data_tests)
add_test(NAME ui.smoke COMMAND engineer_tests)
add_test(NAME image.reader COMMAND engineer_image_tests)
add_test(NAME ui.import COMMAND engineer_import_tests)
add_test(NAME image.convert COMMAND engineer_conversion_tests)
add_test(NAME image.pro COMMAND engineer_pro_tests)
add_test(NAME media.convert COMMAND engineer_media_tests)
add_test(NAME studio.fonts COMMAND engineer_font_tests)
add_test(NAME studio.color COMMAND engineer_color_tests)
add_test(NAME studio.hdr COMMAND engineer_hdr_tests)
add_test(NAME extensions.subtitles COMMAND engineer_subtitle_tests)
add_test(NAME extensions.video COMMAND engineer_video_pack_tests)
add_test(NAME extensions.audio COMMAND engineer_audio_pack_tests)
add_test(NAME extensions.vector COMMAND engineer_vector_tests)
add_test(NAME pdf.tools COMMAND engineer_page_tests)
add_test(NAME document.convert COMMAND engineer_document_tests)
add_test(NAME document.install COMMAND engineer_installer_tests)
add_test(NAME ui.categories COMMAND engineer_category_tests)
# Prefer the deployed Qt and image codecs. The kit supplies Qt Test and is also
# the fallback for a local build that has not run windeployqt yet.
set(test_environment
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    "PATH=path_list_prepend:${ENGINEER_APP_DIR}"
    "QT_PLUGIN_PATH=path_list_prepend:${ENGINEER_APP_DIR}")
set_tests_properties(data.convert studio.fonts studio.color studio.hdr extensions.video extensions.subtitles extensions.audio extensions.vector pdf.tools ui.smoke image.reader ui.import image.convert image.pro media.convert document.convert document.install ui.categories PROPERTIES
    ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1"
    ENVIRONMENT_MODIFICATION "${test_environment}"
    TIMEOUT 30
)
set_tests_properties(studio.fonts studio.color studio.hdr extensions.video extensions.subtitles extensions.audio extensions.vector PROPERTIES TIMEOUT 300)
set_tests_properties(image.pro PROPERTIES TIMEOUT 420)
set_tests_properties(media.convert PROPERTIES TIMEOUT 180)
set_tests_properties(pdf.tools document.convert document.install PROPERTIES TIMEOUT 300)
set_tests_properties(ui.categories PROPERTIES TIMEOUT 180)

add_test(NAME i18n.catalogs COMMAND "${CMAKE_COMMAND}"
    "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DCATALOGS=${app_catalogs}"
    "-DCHECK_DIR=${CMAKE_CURRENT_BINARY_DIR}/catalog-check/$<CONFIG>"
    "-DLUPDATE=$<TARGET_FILE:Qt6::lupdate>"
    "-DLRELEASE=$<TARGET_FILE:Qt6::lrelease>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/i18n/CheckTranslations.cmake"
)
