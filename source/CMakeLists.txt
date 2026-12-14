cmake_minimum_required(VERSION 3.24)
project(WarDogsDistanceCalculator VERSION 2.17.0 LANGUAGES C CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Network)
qt_standard_project_setup()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(wardogs_i18n STATIC src/localization.cpp)
target_include_directories(wardogs_i18n PUBLIC include src)
target_link_libraries(wardogs_i18n PUBLIC Qt6::Widgets)
if(MSVC)
    target_compile_options(wardogs_i18n PRIVATE /W4 /permissive- /utf-8)
endif()
qt_add_resources(wardogs_i18n localization
    PREFIX "/i18n"
    BASE translations
    FILES translations/main.json translations/dialogs.json
          translations/errors.json translations/common.json translations/planning.json translations/helpers.json
          translations/helper_errors.json translations/helper_runtime.json translations/pinned_helpers.json translations/reload_helper.json translations/reload_runtime.json translations/sph2_first_shot.json translations/sph2_first_shot_runtime.json translations/qtbase_ru.json
)

add_library(wardogs_updates STATIC src/update_service.cpp src/update_ui.cpp)
target_include_directories(wardogs_updates PUBLIC src)
target_link_libraries(wardogs_updates PUBLIC wardogs_i18n Qt6::Widgets Qt6::Network)
target_compile_definitions(wardogs_updates PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(wardogs_updates PRIVATE /W4 /permissive- /utf-8)
endif()

add_library(wardogs_zstd STATIC
    third_party/zstd/common/debug.c
    third_party/zstd/common/entropy_common.c
    third_party/zstd/common/error_private.c
    third_party/zstd/common/fse_decompress.c
    third_party/zstd/common/xxhash.c
    third_party/zstd/common/zstd_common.c
    third_party/zstd/decompress/huf_decompress.c
    third_party/zstd/decompress/zstd_ddict.c
    third_party/zstd/decompress/zstd_decompress_block.c
    third_party/zstd/decompress/zstd_decompress.c
)
target_include_directories(wardogs_zstd PUBLIC third_party/zstd)
target_include_directories(wardogs_zstd PRIVATE third_party/zstd/common)
target_compile_definitions(wardogs_zstd PRIVATE ZSTD_DISABLE_ASM)

# Only the lossless WebP decoder is needed for compact numerical grids.
# Allow a local mirror via FETCHCONTENT_SOURCE_DIR_LIBWEBP for offline builds.
include(FetchContent)
FetchContent_Declare(libwebp
    URL https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.6.0.tar.gz
    URL_HASH SHA256=e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR no-auto-add)
FetchContent_MakeAvailable(libwebp)
foreach(tool ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO LIBWEBPMUX WEBPMUX EXTRAS)
    set(WEBP_BUILD_${tool} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${libwebp_SOURCE_DIR}" "${libwebp_BINARY_DIR}" EXCLUDE_FROM_ALL)
install(FILES "${libwebp_SOURCE_DIR}/COPYING" "${libwebp_SOURCE_DIR}/PATENTS" DESTINATION licenses/libwebp)

add_library(wardogs_terrain src/terrain_package.cpp src/terrain_grid.cpp)
target_include_directories(wardogs_terrain PUBLIC include)
target_compile_definitions(wardogs_terrain PUBLIC UNICODE _UNICODE NOMINMAX)
target_link_libraries(wardogs_terrain PRIVATE Qt6::Core wardogs_zstd webpdecoder bcrypt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/terrain-catalog.json")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/terrain-catalog.json" terrain_catalog_json)
configure_file(src/terrain_catalog.hpp.in terrain_catalog.hpp @ONLY)
target_include_directories(wardogs_terrain PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${libwebp_SOURCE_DIR}/src")

# One set of pins for local imports and built-in resources.
set(WARDOGS_TERRAIN_DIRECTORY "" CACHE PATH "Local directory of four licensed terrain packages to embed")
set(terrain_ids bakurani ozeti zestafona sabatulo)
set(terrain_sha256_bakurani "f57c50ff306be475ca87e563146af3dadc55813d5802ef4dac6e8b53a038f29f")
set(terrain_sha256_ozeti "f636225e89ffe19111da58466d4db60e4ccff285c3cfa11d8c30b959f544c400")
set(terrain_sha256_zestafona "e60f95a6e23791164342fe51b465ac04238f338f1f4293aef664b61513ecc048")
set(terrain_sha256_sabatulo "f0e408b9a3046ea76cb38567ad8ca26b6ddef9875c3541b76e0abd7adcafa443")
set(terrain_files)
foreach(id IN LISTS terrain_ids)
    string(TOUPPER "${id}" key)
    target_compile_definitions(wardogs_terrain PRIVATE WARDOGS_${key}_SHA256="${terrain_sha256_${id}}")
    if(WARDOGS_TERRAIN_DIRECTORY)
        set(pack "${WARDOGS_TERRAIN_DIRECTORY}/${id}.wdt")
        if(NOT EXISTS "${pack}" OR IS_DIRECTORY "${pack}" OR IS_SYMLINK "${pack}")
            message(FATAL_ERROR "Missing or invalid local terrain package: ${id}.wdt")
        endif()
        file(SHA256 "${pack}" digest)
        if(NOT digest STREQUAL terrain_sha256_${id})
            message(FATAL_ERROR "Unexpected SHA-256 for ${id}.wdt")
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${pack}")
        list(APPEND terrain_files "${pack}")
    endif()
endforeach()
if(MSVC)
    target_compile_options(wardogs_terrain PRIVATE /W4 /permissive- /utf-8)
endif()

add_library(wardogs_terrain_sync STATIC src/terrain_sync.cpp)
target_link_libraries(wardogs_terrain_sync PUBLIC wardogs_terrain Qt6::Network)
target_compile_options(wardogs_terrain_sync PRIVATE /W4 /permissive- /utf-8)

add_library(wardogs_terrain_tasks src/terrain_tasks.cpp)
target_include_directories(wardogs_terrain_tasks PUBLIC include)
target_link_libraries(wardogs_terrain_tasks PUBLIC wardogs_terrain wardogs_core Qt6::Core)
target_compile_options(wardogs_terrain_tasks PRIVATE /W4 /permissive- /utf-8)

add_executable(wardogs_calculation_benchmark tools/calculation_benchmark.cpp)
target_link_libraries(wardogs_calculation_benchmark PRIVATE wardogs_core wardogs_terrain Qt6::Core)
target_compile_options(wardogs_calculation_benchmark PRIVATE /W4 /permissive- /utf-8)

add_executable(ocr_preprocessing_benchmark tools/ocr_preprocessing_benchmark.cpp src/windows_ocr.cpp)
target_link_libraries(ocr_preprocessing_benchmark PRIVATE wardogs_core windowsapp)
target_compile_definitions(ocr_preprocessing_benchmark PRIVATE UNICODE _UNICODE NOMINMAX)
target_compile_options(ocr_preprocessing_benchmark PRIVATE /W4 /permissive- /utf-8)

add_library(wardogs_core
    src/aim_alignment.cpp
    src/calculator.cpp
    src/continuous_calibration.cpp
    src/firing_analysis.cpp
    src/coordinates.cpp
    src/ghost_reticle.cpp
    src/game_helpers.cpp
    src/reload_vision.cpp
    src/reload_helper.cpp
    src/reload_region.cpp
    src/hotkeys.cpp
    src/image.cpp
    src/logger.cpp
    src/mouse_trigger.cpp
    src/ocr.cpp
    src/sph_hud.cpp
    src/shot_observation.cpp
    src/pinned_placement.cpp
    src/presentation.cpp
    src/vehicle_ballistics.cpp
)
target_link_libraries(wardogs_updates PRIVATE wardogs_core)
target_include_directories(wardogs_core PUBLIC include)
target_compile_definitions(wardogs_core PUBLIC UNICODE _UNICODE NOMINMAX)
target_include_directories(wardogs_core PRIVATE third_party/onnxruntime/include)
target_link_libraries(wardogs_core PRIVATE
    windowscodecs
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/lib/x64/onnxruntime.lib"
)
if(MSVC)
    target_compile_options(wardogs_core PRIVATE /W4 /permissive- /utf-8)
endif()


add_library(wardogs_missions STATIC src/fire_missions.cpp src/accuracy_observations.cpp)
target_include_directories(wardogs_missions PUBLIC include)
target_link_libraries(wardogs_missions PUBLIC wardogs_core Qt6::Core PRIVATE shell32 ole32)
target_compile_definitions(wardogs_missions PRIVATE UNICODE _UNICODE NOMINMAX)
target_compile_options(wardogs_missions PRIVATE /W4 /permissive- /utf-8)

add_library(wardogs_planning_ui STATIC src/planning_dialog.cpp src/window_title_bar.cpp src/app_icon.cpp)
target_include_directories(wardogs_planning_ui PUBLIC include src)
target_link_libraries(wardogs_planning_ui PUBLIC wardogs_missions wardogs_i18n Qt6::Widgets PRIVATE dwmapi)
target_compile_definitions(wardogs_planning_ui PRIVATE UNICODE _UNICODE NOMINMAX)
target_compile_options(wardogs_planning_ui PRIVATE /W4 /permissive- /utf-8)

if(WIN32)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/src/version.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
        @ONLY
    )
    qt_add_executable(WarDogsDistanceCalculator WIN32
        src/terrain_sync_ui.cpp
        src/app_icon.cpp
        src/app.cpp
        src/capture.cpp
        src/direction_plot.cpp
        src/ghost_reticle_window.cpp
        src/game_helpers_dialog.cpp
        src/hotkey_capture_edit.cpp
        src/reload_diagnostics.cpp
        src/main_window.cpp
        src/pinned_result_window.cpp
        src/selection_overlay.cpp
        src/settings.cpp
        src/settings_dialog.cpp
        src/vehicle_solution_widget.cpp
        src/window_title_bar.cpp
        src/windows_taskbar.cpp
        src/windows_ocr.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
    )
    target_include_directories(WarDogsDistanceCalculator PRIVATE include)
    target_link_libraries(WarDogsDistanceCalculator PRIVATE wardogs_terrain_tasks wardogs_terrain_sync)
    if(terrain_files)
        # WDT blocks already use Zstandard. Keep them directly seekable.
        qt_add_resources(WarDogsDistanceCalculator "embedded_terrain"
            BIG_RESOURCES PREFIX "/terrain" BASE "${WARDOGS_TERRAIN_DIRECTORY}"
            FILES ${terrain_files} OPTIONS -no-compress)
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/embedded-terrain.local" "Local build with embedded maps.\n")
        install(FILES "${CMAKE_CURRENT_BINARY_DIR}/embedded-terrain.local" DESTINATION terrain-packs)
    endif()
    target_compile_definitions(WarDogsDistanceCalculator PRIVATE
        UNICODE _UNICODE NOMINMAX WARDOGS_VERSION="${PROJECT_VERSION}"
    )
    target_compile_options(WarDogsDistanceCalculator PRIVATE /W4 /permissive- /utf-8)
    target_link_libraries(WarDogsDistanceCalculator PRIVATE
        wardogs_core wardogs_terrain wardogs_i18n wardogs_updates wardogs_planning_ui Qt6::Widgets dwmapi gdi32 user32 windowsapp
        shell32 ole32 propsys
    )
    add_custom_command(TARGET WarDogsDistanceCalculator POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:Qt6::Core>"
            "$<TARGET_FILE:Qt6::Gui>"
            "$<TARGET_FILE:Qt6::Widgets>"
            "$<TARGET_FILE:Qt6::Network>"
            "$<TARGET_FILE_DIR:WarDogsDistanceCalculator>"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:WarDogsDistanceCalculator>/tls"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:Qt6::QSchannelBackendPlugin>"
            "$<TARGET_FILE_DIR:WarDogsDistanceCalculator>/tls"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:WarDogsDistanceCalculator>/platforms"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:Qt6::QWindowsIntegrationPlugin>"
            "$<TARGET_FILE_DIR:WarDogsDistanceCalculator>/platforms"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/lib/x64/onnxruntime.dll"
            "$<TARGET_FILE_DIR:WarDogsDistanceCalculator>/onnxruntime.dll"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:WarDogsDistanceCalculator>/models"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/PP-OCRv6_rec_small.onnx"
            "$<TARGET_FILE_DIR:WarDogsDistanceCalculator>/models/PP-OCRv6_rec_small.onnx"
    )
endif()

install(TARGETS WarDogsDistanceCalculator RUNTIME DESTINATION .)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/tools/Update.ps1" DESTINATION .)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/lib/x64/onnxruntime.dll"
    "${CMAKE_CURRENT_SOURCE_DIR}/README.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/README-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/TERRAIN_DATA_NOTICE.md"
    DESTINATION .
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/QUICKSTART-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/QUICKSTART-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/USAGE-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/USAGE-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/GAME-HELPERS-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/GAME-HELPERS-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/AUTOMATIC-LEARNING-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/AUTOMATIC-LEARNING-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/SPH2-VALIDATION-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/SPH2-VALIDATION-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/continuous-calibration.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/LOCALIZATION.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/CALCULATIONS-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/RELEASE-NOTES-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/ARCHITECTURE-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/ANTICHEAT-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/RELEASE-NOTES-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/ARCHITECTURE-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/ANTICHEAT-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/HUD-OBSERVATION-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/HUD-OBSERVATION-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/OCR-MODEL-EVALUATION-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/OCR-MODEL-EVALUATION-EN.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/SUPPORT-APPROVAL-DRAFT-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/CALCULATIONS-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/COORDINATE-WORKFLOW-RESEARCH-RU.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/COORDINATE-SOURCES-INVESTIGATION-RU.md"
    DESTINATION . OPTIONAL
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/TERRAIN_DATA_NOTICE.md"
    DESTINATION terrain-packs
)
# Community-hosted game data is retained locally for provenance/verification,
# but is not licensed for bundling into this fork's redistributable package.
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/zstd/LICENSE.txt"
    DESTINATION licenses/zstd
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/PP-OCRv6_rec_small.onnx"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/LICENSE.PaddleOCR.txt"
    DESTINATION models
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/LICENSE.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/ThirdPartyNotices.txt"
    DESTINATION licenses/onnxruntime
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/translations/QT-TRANSLATIONS-NOTICE.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/translations/qtbase_ru.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qt/qtbase_ru-6.8.3.ts"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qt/LGPL-3.0.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qt/GPL-3.0.txt"
    DESTINATION licenses/qt-translations
)

enable_testing()

add_executable(wardogs_game_helpers_tests tests/game_helpers_tests.cpp)
target_link_libraries(wardogs_game_helpers_tests PRIVATE wardogs_core user32)
target_compile_options(wardogs_game_helpers_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_game_helpers_tests COMMAND wardogs_game_helpers_tests)
set_tests_properties(wardogs_game_helpers_tests PROPERTIES TIMEOUT 20)

add_executable(wardogs_reload_vision_tests tests/reload_vision_tests.cpp)
target_link_libraries(wardogs_reload_vision_tests PRIVATE wardogs_core user32 ole32)
target_compile_definitions(wardogs_reload_vision_tests PRIVATE WARDOGS_TEST_SOURCE_DIR=L"${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(wardogs_reload_vision_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_reload_vision_tests COMMAND wardogs_reload_vision_tests)
set_tests_properties(wardogs_reload_vision_tests PROPERTIES TIMEOUT 90)

add_executable(wardogs_reload_vision_probe tools/reload_vision_probe.cpp src/capture.cpp)
target_link_libraries(wardogs_reload_vision_probe PRIVATE wardogs_core Qt6::Gui user32 gdi32 ole32)
target_compile_options(wardogs_reload_vision_probe PRIVATE /W4 /permissive- /utf-8)
add_custom_command(TARGET wardogs_reload_vision_probe POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:Qt6::Core>" "$<TARGET_FILE:Qt6::Gui>"
        "$<TARGET_FILE_DIR:wardogs_reload_vision_probe>")

add_executable(wardogs_reload_helper_tests tests/reload_helper_tests.cpp)
target_link_libraries(wardogs_reload_helper_tests PRIVATE wardogs_core user32)
target_compile_options(wardogs_reload_helper_tests PRIVATE /W4 /permissive- /utf-8)

add_executable(wardogs_reload_trigger_tests tests/reload_trigger_tests.cpp)
target_include_directories(wardogs_reload_trigger_tests PRIVATE include)
target_compile_options(wardogs_reload_trigger_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_reload_trigger_tests COMMAND wardogs_reload_trigger_tests)
set_tests_properties(wardogs_reload_trigger_tests PROPERTIES TIMEOUT 10)
add_test(NAME wardogs_reload_helper_tests COMMAND wardogs_reload_helper_tests)
set_tests_properties(wardogs_reload_helper_tests PROPERTIES TIMEOUT 30)

add_executable(wardogs_reload_region_tests tests/reload_region_tests.cpp)
target_link_libraries(wardogs_reload_region_tests PRIVATE wardogs_core)
target_compile_options(wardogs_reload_region_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_reload_region_tests COMMAND wardogs_reload_region_tests)
set_tests_properties(wardogs_reload_region_tests PROPERTIES TIMEOUT 10)

add_executable(wardogs_reload_tracking_tests tests/reload_tracking_tests.cpp)
target_include_directories(wardogs_reload_tracking_tests PRIVATE src include)
target_compile_options(wardogs_reload_tracking_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_reload_tracking_tests COMMAND wardogs_reload_tracking_tests)
set_tests_properties(wardogs_reload_tracking_tests PROPERTIES TIMEOUT 10)

add_executable(wardogs_reload_pixel_mask_tests tests/reload_pixel_mask_tests.cpp)
target_include_directories(wardogs_reload_pixel_mask_tests PRIVATE src)
target_compile_definitions(wardogs_reload_pixel_mask_tests PRIVATE UNICODE _UNICODE NOMINMAX)
target_compile_options(wardogs_reload_pixel_mask_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_reload_pixel_mask_tests COMMAND wardogs_reload_pixel_mask_tests)
set_tests_properties(wardogs_reload_pixel_mask_tests PROPERTIES TIMEOUT 20)

add_executable(wardogs_reload_capture_tests tests/reload_capture_tests.cpp src/capture.cpp)
target_link_libraries(wardogs_reload_capture_tests PRIVATE wardogs_core user32 gdi32)
target_compile_definitions(wardogs_reload_capture_tests PRIVATE WARDOGS_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(wardogs_reload_capture_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_reload_capture_tests COMMAND wardogs_reload_capture_tests)
set_tests_properties(wardogs_reload_capture_tests PROPERTIES TIMEOUT 20 RUN_SERIAL TRUE)

add_executable(wardogs_reload_diagnostics_tests
    tests/reload_diagnostics_tests.cpp src/reload_diagnostics.cpp)
target_include_directories(wardogs_reload_diagnostics_tests PRIVATE src include)
target_link_libraries(wardogs_reload_diagnostics_tests PRIVATE wardogs_core Qt6::Gui)
target_compile_definitions(wardogs_reload_diagnostics_tests PRIVATE UNICODE _UNICODE NOMINMAX)
target_compile_options(wardogs_reload_diagnostics_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_reload_diagnostics_tests COMMAND wardogs_reload_diagnostics_tests)
set_tests_properties(wardogs_reload_diagnostics_tests PROPERTIES TIMEOUT 20)

add_executable(wardogs_game_helpers_dialog_tests
    tests/game_helpers_dialog_tests.cpp src/game_helpers_dialog.cpp src/hotkey_capture_edit.cpp)
target_include_directories(wardogs_game_helpers_dialog_tests PRIVATE src include)
target_link_libraries(wardogs_game_helpers_dialog_tests PRIVATE
    wardogs_planning_ui wardogs_i18n wardogs_core Qt6::Widgets)
target_compile_definitions(wardogs_game_helpers_dialog_tests PRIVATE UNICODE _UNICODE NOMINMAX)
target_compile_options(wardogs_game_helpers_dialog_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_game_helpers_dialog_tests COMMAND wardogs_game_helpers_dialog_tests -platform offscreen)
set_tests_properties(wardogs_game_helpers_dialog_tests PROPERTIES TIMEOUT 20)

add_executable(wardogs_hotkey_capture_tests
    tests/hotkey_capture_edit_tests.cpp src/hotkey_capture_edit.cpp)
target_include_directories(wardogs_hotkey_capture_tests PRIVATE src include)
target_link_libraries(wardogs_hotkey_capture_tests PRIVATE wardogs_i18n wardogs_core Qt6::Widgets user32)
target_compile_definitions(wardogs_hotkey_capture_tests PRIVATE UNICODE _UNICODE NOMINMAX)
target_compile_options(wardogs_hotkey_capture_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_hotkey_capture_tests COMMAND wardogs_hotkey_capture_tests -platform offscreen)
set_tests_properties(wardogs_hotkey_capture_tests PROPERTIES TIMEOUT 20)

foreach(hud_test IN ITEMS sph_hud shot_observation aim_alignment)
    add_executable(wardogs_${hud_test}_tests tests/${hud_test}_tests.cpp)
    target_link_libraries(wardogs_${hud_test}_tests PRIVATE wardogs_core)
    if(MSVC)
        target_compile_options(wardogs_${hud_test}_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME wardogs_${hud_test}_tests COMMAND wardogs_${hud_test}_tests)
endforeach()

add_executable(wardogs_terrain_tasks_tests tests/terrain_tasks_tests.cpp)
target_link_libraries(wardogs_terrain_tasks_tests PRIVATE wardogs_terrain_tasks)
target_compile_options(wardogs_terrain_tasks_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_terrain_tasks_tests COMMAND wardogs_terrain_tasks_tests)
set_tests_properties(wardogs_terrain_tasks_tests PROPERTIES TIMEOUT 15)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME wardogs_shot_accuracy_tests
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover
            -s "${CMAKE_CURRENT_SOURCE_DIR}/tests" -p test_shot_accuracy.py -v)
endif()

add_executable(wardogs_presentation_tests tests/presentation_tests.cpp)
target_link_libraries(wardogs_presentation_tests PRIVATE wardogs_core)
if(MSVC)
    target_compile_options(wardogs_presentation_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_presentation_tests COMMAND wardogs_presentation_tests)

add_executable(wardogs_impact_feedback_tests tests/impact_feedback_tests.cpp)
target_link_libraries(wardogs_impact_feedback_tests PRIVATE wardogs_core)
target_compile_options(wardogs_impact_feedback_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_impact_feedback_tests COMMAND wardogs_impact_feedback_tests)

add_executable(wardogs_firing_analysis_tests tests/firing_analysis_tests.cpp)
target_link_libraries(wardogs_firing_analysis_tests PRIVATE wardogs_core)
target_compile_options(wardogs_firing_analysis_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_firing_analysis_tests COMMAND wardogs_firing_analysis_tests)

add_executable(wardogs_sph2_first_shot_tests tests/sph2_first_shot_tests.cpp)
target_link_libraries(wardogs_sph2_first_shot_tests PRIVATE wardogs_core)
target_compile_options(wardogs_sph2_first_shot_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_sph2_first_shot_tests COMMAND wardogs_sph2_first_shot_tests)
set_tests_properties(wardogs_sph2_first_shot_tests PROPERTIES TIMEOUT 20)

add_executable(wardogs_fire_missions_tests tests/fire_missions_tests.cpp)
target_link_libraries(wardogs_fire_missions_tests PRIVATE wardogs_missions)
target_compile_options(wardogs_fire_missions_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_fire_missions_tests COMMAND wardogs_fire_missions_tests)

add_executable(wardogs_accuracy_observations_tests tests/accuracy_observations_tests.cpp)
target_link_libraries(wardogs_accuracy_observations_tests PRIVATE wardogs_missions)
target_compile_options(wardogs_accuracy_observations_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_accuracy_observations_tests COMMAND wardogs_accuracy_observations_tests)
set_tests_properties(wardogs_accuracy_observations_tests PROPERTIES TIMEOUT 60)

add_executable(wardogs_planning_ui_tests tests/planning_dialog_tests.cpp)
target_link_libraries(wardogs_planning_ui_tests PRIVATE wardogs_planning_ui)
target_compile_options(wardogs_planning_ui_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_planning_ui_tests COMMAND wardogs_planning_ui_tests
    --evidence-dir "${CMAKE_CURRENT_BINARY_DIR}/Testing/planning")
set_tests_properties(wardogs_planning_ui_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=windows" SKIP_RETURN_CODE 77 TIMEOUT 120)
add_executable(wardogs_update_tests tests/update_service_tests.cpp)
target_link_libraries(wardogs_update_tests PRIVATE wardogs_updates)
target_compile_options(wardogs_update_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_update_tests COMMAND wardogs_update_tests)
add_executable(wardogs_update_probe tools/update_probe.cpp)
target_link_libraries(wardogs_update_probe PRIVATE wardogs_updates)
target_compile_options(wardogs_update_probe PRIVATE /W4 /permissive- /utf-8)
add_executable(wardogs_update_ui_tests tests/update_ui_tests.cpp)
target_link_libraries(wardogs_update_ui_tests PRIVATE wardogs_updates)
target_compile_options(wardogs_update_ui_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_update_ui_tests COMMAND wardogs_update_ui_tests)
set_tests_properties(wardogs_update_ui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
add_test(NAME wardogs_update_installer_tests COMMAND powershell.exe
    -NoProfile -NonInteractive -ExecutionPolicy Bypass
    -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/update_installer_tests.ps1"
    -ExecutablePath "$<TARGET_FILE:WarDogsDistanceCalculator>")
set_tests_properties(wardogs_update_installer_tests PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
add_executable(wardogs_tests tests/core_tests.cpp)
target_link_libraries(wardogs_tests PRIVATE wardogs_core)
if(MSVC)
    target_compile_options(wardogs_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_core_tests COMMAND wardogs_tests)

add_executable(wardogs_pinned_placement_tests tests/pinned_placement_tests.cpp)
target_link_libraries(wardogs_pinned_placement_tests PRIVATE wardogs_core)
if(MSVC)
    target_compile_options(wardogs_pinned_placement_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_pinned_placement_tests COMMAND wardogs_pinned_placement_tests)
set_tests_properties(wardogs_pinned_placement_tests PROPERTIES TIMEOUT 15)

add_executable(wardogs_mouse_trigger_tests tests/mouse_trigger_tests.cpp)
target_link_libraries(wardogs_mouse_trigger_tests PRIVATE wardogs_core user32)
if(MSVC)
    target_compile_options(wardogs_mouse_trigger_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_mouse_trigger_tests COMMAND wardogs_mouse_trigger_tests)

add_executable(wardogs_hotkeys_tests tests/hotkeys_tests.cpp)
target_link_libraries(wardogs_hotkeys_tests PRIVATE wardogs_core user32)
if(MSVC)
    target_compile_options(wardogs_hotkeys_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_hotkeys_tests COMMAND wardogs_hotkeys_tests)

add_executable(wardogs_capture_tests tests/capture_tests.cpp src/capture.cpp)
target_include_directories(wardogs_capture_tests PRIVATE include)
target_compile_definitions(wardogs_capture_tests PRIVATE UNICODE _UNICODE NOMINMAX)
target_compile_options(wardogs_capture_tests PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(wardogs_capture_tests PRIVATE user32 gdi32)
add_test(NAME wardogs_capture_tests COMMAND wardogs_capture_tests)

add_executable(capture_fixture_window tools/capture_fixture_window.cpp)
target_link_libraries(capture_fixture_window PRIVATE wardogs_core user32 gdi32)
target_compile_options(capture_fixture_window PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_native_chat_capture_tests COMMAND capture_fixture_window
    "$<TARGET_FILE:WarDogsDistanceCalculator>"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/coordinate.png"
    "${CMAKE_CURRENT_BINARY_DIR}/Testing/native-chat-capture.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/chat_draft_live_1.png")
set_tests_properties(wardogs_native_chat_capture_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=windows" TIMEOUT 40 RUN_SERIAL TRUE)

add_executable(wardogs_logger_tests tests/logger_tests.cpp)
target_link_libraries(wardogs_logger_tests PRIVATE wardogs_core)
target_compile_options(wardogs_logger_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_logger_tests COMMAND wardogs_logger_tests)

add_executable(wardogs_map_capture_consensus_tests tests/map_capture_consensus_tests.cpp)
target_link_libraries(wardogs_map_capture_consensus_tests PRIVATE wardogs_core)
target_compile_options(wardogs_map_capture_consensus_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_map_capture_consensus_tests COMMAND wardogs_map_capture_consensus_tests)

add_executable(wardogs_vehicle_ballistics_tests tests/vehicle_ballistics_tests.cpp)
target_link_libraries(wardogs_vehicle_ballistics_tests PRIVATE wardogs_core)
if(MSVC)
    target_compile_options(wardogs_vehicle_ballistics_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_vehicle_ballistics_tests COMMAND wardogs_vehicle_ballistics_tests)

add_executable(wardogs_continuous_calibration_tests
    tests/continuous_calibration_tests.cpp)
target_link_libraries(wardogs_continuous_calibration_tests PRIVATE wardogs_core)
if(MSVC)
    target_compile_options(wardogs_continuous_calibration_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_continuous_calibration_tests
    COMMAND wardogs_continuous_calibration_tests)

add_executable(wardogs_ghost_reticle_tests tests/ghost_reticle_tests.cpp)
target_link_libraries(wardogs_ghost_reticle_tests PRIVATE wardogs_core)
if(MSVC)
    target_compile_options(wardogs_ghost_reticle_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_ghost_reticle_tests COMMAND wardogs_ghost_reticle_tests)

add_executable(wardogs_terrain_tests tests/terrain_package_tests.cpp)
qt_add_resources(wardogs_terrain_tests "test_terrain"
    PREFIX "/terrain" BASE "${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/terrain_test.wdt" OPTIONS -no-compress)
target_link_libraries(wardogs_terrain_tests PRIVATE wardogs_terrain Qt6::Core)
target_compile_definitions(wardogs_terrain_tests PRIVATE
    WARDOGS_TERRAIN_TEST_PACKAGE=L"${CMAKE_CURRENT_SOURCE_DIR}/tests/data/terrain_test.wdt"
)
if(MSVC)
    target_compile_options(wardogs_terrain_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_terrain_tests COMMAND wardogs_terrain_tests)
add_executable(wardogs_terrain_sync_tests tests/terrain_sync_tests.cpp)
target_link_libraries(wardogs_terrain_sync_tests PRIVATE wardogs_terrain_sync)
target_compile_options(wardogs_terrain_sync_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_terrain_sync_tests COMMAND wardogs_terrain_sync_tests)
add_custom_command(TARGET wardogs_terrain_sync_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:Qt6::Core>" "$<TARGET_FILE:Qt6::Network>"
        "$<TARGET_FILE_DIR:wardogs_terrain_sync_tests>")
add_custom_command(TARGET wardogs_terrain_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:Qt6::Core>"
        "$<TARGET_FILE_DIR:wardogs_terrain_tests>"
)

add_executable(wardogs_vehicle_ui_tests
    tests/vehicle_ui_tests.cpp
    src/app_icon.cpp
    src/capture.cpp
    src/ghost_reticle_window.cpp
    src/pinned_result_window.cpp
    src/settings_dialog.cpp
    src/selection_overlay.cpp
    src/vehicle_solution_widget.cpp
    src/window_title_bar.cpp
)
target_include_directories(wardogs_vehicle_ui_tests PRIVATE include src)
target_link_libraries(wardogs_vehicle_ui_tests PRIVATE
    wardogs_core wardogs_i18n Qt6::Widgets dwmapi user32 gdi32
)
if(MSVC)
    target_compile_options(wardogs_vehicle_ui_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_vehicle_ui_tests COMMAND wardogs_vehicle_ui_tests)
add_test(NAME wardogs_solution_geometry_native_tests COMMAND wardogs_vehicle_ui_tests --solution-geometry-native)
set_tests_properties(wardogs_solution_geometry_native_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=windows" SKIP_RETURN_CODE 77 TIMEOUT 120)
add_custom_command(TARGET wardogs_vehicle_ui_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:Qt6::Core>"
        "$<TARGET_FILE:Qt6::Gui>"
        "$<TARGET_FILE:Qt6::Widgets>"
        "$<TARGET_FILE_DIR:wardogs_vehicle_ui_tests>"
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "$<TARGET_FILE_DIR:wardogs_vehicle_ui_tests>/platforms"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>"
        "$<TARGET_FILE_DIR:wardogs_vehicle_ui_tests>/platforms"
)

add_executable(wardogs_localization_tests
    tests/localization_tests.cpp
    src/app_icon.cpp
    src/capture.cpp
    src/ghost_reticle_window.cpp
    src/pinned_result_window.cpp
    src/settings_dialog.cpp
    src/selection_overlay.cpp
    src/vehicle_solution_widget.cpp
    src/window_title_bar.cpp
)
target_include_directories(wardogs_localization_tests PRIVATE include src)
target_link_libraries(wardogs_localization_tests PRIVATE
    wardogs_core wardogs_i18n Qt6::Widgets dwmapi user32 gdi32)
if(MSVC)
    target_compile_options(wardogs_localization_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_localization_tests COMMAND wardogs_localization_tests)

add_executable(wardogs_settings_tests
    tests/settings_tests.cpp
    src/settings.cpp
)
target_include_directories(wardogs_settings_tests PRIVATE include)
target_compile_definitions(wardogs_settings_tests PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(wardogs_settings_tests PRIVATE wardogs_core shell32 ole32)
if(MSVC)
    target_compile_options(wardogs_settings_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME wardogs_settings_tests COMMAND wardogs_settings_tests)

add_executable(wardogs_settings_dialog_tests tests/settings_dialog_tests.cpp src/settings_dialog.cpp)
target_include_directories(wardogs_settings_dialog_tests PRIVATE src include)
target_link_libraries(wardogs_settings_dialog_tests PRIVATE
    wardogs_planning_ui wardogs_i18n wardogs_core Qt6::Widgets)
target_compile_definitions(wardogs_settings_dialog_tests PRIVATE UNICODE _UNICODE NOMINMAX)
target_compile_options(wardogs_settings_dialog_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_settings_dialog_tests COMMAND wardogs_settings_dialog_tests -platform offscreen)
set_tests_properties(wardogs_settings_dialog_tests PROPERTIES TIMEOUT 20)

add_executable(wardogs_ocr_tests tests/ocr_tests.cpp)
target_link_libraries(wardogs_ocr_tests PRIVATE wardogs_core)
target_compile_definitions(wardogs_ocr_tests PRIVATE
    WARDOGS_TEST_MODEL=L"${CMAKE_CURRENT_SOURCE_DIR}/assets/models/PP-OCRv6_rec_small.onnx"
    WARDOGS_TEST_IMAGE=L"${CMAKE_CURRENT_SOURCE_DIR}/tests/data/coordinate.png"
    WARDOGS_TEST_EXTRA_TEXT_IMAGE=L"${CMAKE_CURRENT_SOURCE_DIR}/tests/data/coordinate_with_extra_text.png"
    WARDOGS_TEST_REPEATED_IMAGE=L"${CMAKE_CURRENT_SOURCE_DIR}/tests/data/coordinate_repeated_digit.png"
)
if(MSVC)
    target_compile_options(wardogs_ocr_tests PRIVATE /W4 /permissive- /utf-8)
endif()
add_custom_command(TARGET wardogs_ocr_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/lib/x64/onnxruntime.dll"
        "$<TARGET_FILE_DIR:wardogs_ocr_tests>/onnxruntime.dll"
)
add_test(NAME wardogs_ocr_tests COMMAND wardogs_ocr_tests)

add_executable(wardogs_map_ocr_tests tests/map_ocr_tests.cpp)
target_link_libraries(wardogs_map_ocr_tests PRIVATE wardogs_core)
target_compile_options(wardogs_map_ocr_tests PRIVATE /W4 /permissive- /utf-8)
add_test(NAME wardogs_map_ocr_tests COMMAND wardogs_map_ocr_tests
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/PP-OCRv6_rec_small.onnx"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/map_live_axis_x.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/map_live_axis_y.png")

add_executable(ocr_benchmark tools/ocr_benchmark.cpp)
target_link_libraries(ocr_benchmark PRIVATE wardogs_core psapi)
target_compile_options(ocr_benchmark PRIVATE /W4 /permissive- /utf-8)
add_custom_command(TARGET ocr_benchmark POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/lib/x64/onnxruntime.dll"
        "$<TARGET_FILE_DIR:ocr_benchmark>/onnxruntime.dll"
)

add_executable(map_ocr_benchmark tools/map_ocr_benchmark.cpp)
target_link_libraries(map_ocr_benchmark PRIVATE wardogs_core psapi)
target_compile_options(map_ocr_benchmark PRIVATE /W4 /permissive- /utf-8)
add_custom_command(TARGET map_ocr_benchmark POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/lib/x64/onnxruntime.dll"
        "$<TARGET_FILE_DIR:map_ocr_benchmark>/onnxruntime.dll"
)

if(WIN32)
    add_executable(sph_hud_probe tools/sph_hud_probe.cpp src/sph_hud_ocr.cpp src/windows_ocr.cpp)
    target_compile_definitions(sph_hud_probe PRIVATE UNICODE _UNICODE NOMINMAX)
    target_compile_options(sph_hud_probe PRIVATE /W4 /permissive- /utf-8)
    target_link_libraries(sph_hud_probe PRIVATE wardogs_core windowsapp)
    add_custom_command(TARGET sph_hud_probe POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/lib/x64/onnxruntime.dll"
        "$<TARGET_FILE_DIR:sph_hud_probe>/onnxruntime.dll")
    add_executable(windows_ocr_probe
        tools/windows_ocr_probe.cpp
        src/windows_ocr.cpp
    )
    target_include_directories(windows_ocr_probe PRIVATE include)
    target_compile_definitions(windows_ocr_probe PRIVATE UNICODE _UNICODE NOMINMAX)
    target_compile_options(windows_ocr_probe PRIVATE /W4 /permissive- /utf-8)
    target_link_libraries(windows_ocr_probe PRIVATE wardogs_core windowsapp psapi)

    add_executable(wardogs_windows_ocr_tests tests/windows_ocr_tests.cpp src/windows_ocr.cpp)
    target_include_directories(wardogs_windows_ocr_tests PRIVATE include)
    target_compile_definitions(wardogs_windows_ocr_tests PRIVATE UNICODE _UNICODE NOMINMAX
        WARDOGS_TEST_IMAGE=L"${CMAKE_CURRENT_SOURCE_DIR}/tests/data/coordinate.png")
    target_compile_options(wardogs_windows_ocr_tests PRIVATE /W4 /permissive- /utf-8)
    target_link_libraries(wardogs_windows_ocr_tests PRIVATE wardogs_core windowsapp)
    add_test(NAME wardogs_windows_ocr_tests COMMAND wardogs_windows_ocr_tests)
    set_tests_properties(wardogs_windows_ocr_tests PROPERTIES SKIP_RETURN_CODE 77)
endif()

add_test(NAME wardogs_app_workflow_tests
    COMMAND WarDogsDistanceCalculator
        "--self-test=${CMAKE_CURRENT_BINARY_DIR}/Testing/app-workflow.json"
        "--test-image=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/coordinate.png")
set_tests_properties(wardogs_app_workflow_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 30)

add_test(NAME wardogs_app_native_workflow_tests
    COMMAND WarDogsDistanceCalculator
        "--self-test=${CMAKE_CURRENT_BINARY_DIR}/Testing/app-native-workflow.json"
        "--test-image=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/coordinate.png")
set_tests_properties(wardogs_app_native_workflow_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=windows"
    TIMEOUT 30)

add_test(NAME wardogs_app_english_workflow_tests
    COMMAND WarDogsDistanceCalculator --language=en
        "--self-test=${CMAKE_CURRENT_BINARY_DIR}/Testing/app-english-workflow.json"
        "--test-image=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/coordinate.png")
set_tests_properties(wardogs_app_english_workflow_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 40)
add_test(NAME wardogs_app_english_native_workflow_tests
    COMMAND WarDogsDistanceCalculator --language=en
        "--self-test=${CMAKE_CURRENT_BINARY_DIR}/Testing/app-english-native-workflow.json"
        "--test-image=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/coordinate.png")
set_tests_properties(wardogs_app_english_native_workflow_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=windows" TIMEOUT 40 RUN_SERIAL TRUE)

add_executable(terrain_probe tools/terrain_probe.cpp)
target_compile_options(terrain_probe PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(terrain_probe PRIVATE wardogs_terrain_sync Qt6::Core)

# Native HUD qualification is opt-in: personal and third-party game frames
# remain in a private dataset, and absent positives are never counted as PASS.
set(WARDOGS_HUD_REPLAY_MANIFEST "" CACHE FILEPATH "Private hash-pinned HUD replay manifest")
if(Python3_Interpreter_FOUND)
    add_test(NAME wardogs_hud_replay_contract_tests
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_hud_replay.py" --self-test)
    if(WARDOGS_HUD_REPLAY_MANIFEST)
        if(NOT WIN32 OR NOT EXISTS "${WARDOGS_HUD_REPLAY_MANIFEST}")
            message(FATAL_ERROR "Native HUD replay requires Windows and an existing private manifest")
        endif()
        add_test(NAME wardogs_hud_native_replay_tests
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_hud_replay.py"
                --probe "$<TARGET_FILE:sph_hud_probe>"
                --model "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/PP-OCRv6_rec_small.onnx"
                --manifest "${WARDOGS_HUD_REPLAY_MANIFEST}"
                --report "${CMAKE_CURRENT_BINARY_DIR}/Testing/hud-native-replay.json")
        set_tests_properties(wardogs_hud_native_replay_tests PROPERTIES RUN_SERIAL TRUE TIMEOUT 1200)
    endif()
elseif(WARDOGS_HUD_REPLAY_MANIFEST)
    message(FATAL_ERROR "Native HUD replay requires a Python 3 interpreter")
endif()
