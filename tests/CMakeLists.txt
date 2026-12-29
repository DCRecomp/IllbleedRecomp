# Testes unitarios: nunca dependem de dados do jogo.
add_executable(ib_smoke_tests unit/test_smoke.cpp)
target_compile_definitions(ib_smoke_tests PRIVATE IB_VERSION_STRING="${PROJECT_VERSION}")
add_test(NAME smoke COMMAND ib_smoke_tests)

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/local-file.txt" CONTENT "ABCD\r\n")
add_executable(ib_native_files_tests unit/native_files.cpp)
target_link_libraries(ib_native_files_tests PRIVATE ib_native_files)
add_test(NAME native_files COMMAND ib_native_files_tests)

# IB17-L0: language packs, with invented texts.
add_executable(ib_language_packs_tests unit/language_packs.cpp)
target_link_libraries(ib_language_packs_tests PRIVATE ib_native_files)
add_test(NAME language_packs COMMAND ib_language_packs_tests "${CMAKE_CURRENT_BINARY_DIR}/language-packs")
# IB17-L2: the letters, the messages and their size, with an invented disc; and the tool that measures a pack.
add_executable(ib_game_text_tests unit/game_text.cpp)
target_link_libraries(ib_game_text_tests PRIVATE ib_native_files)
add_test(NAME game_text COMMAND ib_game_text_tests "${CMAKE_CURRENT_BINARY_DIR}/game-text")
add_executable(ib-medir-textos "${CMAKE_SOURCE_DIR}/tools/idiomas/medir_textos.cpp")
target_link_libraries(ib-medir-textos PRIVATE ib_native_files)

add_executable(ib_native_events_tests unit/native_events.cpp)
target_link_libraries(ib_native_events_tests PRIVATE ib_native_events)
add_test(NAME native_events COMMAND ib_native_events_tests)

add_executable(ib_native_input_tests unit/native_input.cpp)
target_link_libraries(ib_native_input_tests PRIVATE ib_native_input)
add_test(NAME native_input COMMAND ib_native_input_tests)

add_executable(ib_native_save_tests unit/native_save.cpp)
target_link_libraries(ib_native_save_tests PRIVATE ib_native_files)
add_test(NAME native_save COMMAND ib_native_save_tests)

add_executable(ib_native_audio_tests unit/native_audio.cpp)
target_link_libraries(ib_native_audio_tests PRIVATE ib_native_audio)
add_test(NAME native_audio COMMAND ib_native_audio_tests)

add_executable(ib_native_video_tests unit/native_video.cpp)
target_link_libraries(ib_native_video_tests PRIVATE ib_native_video)
add_test(NAME native_video COMMAND ib_native_video_tests)

add_executable(ib_native_render_tests unit/native_render.cpp)
target_link_libraries(ib_native_render_tests PRIVATE ib_native_render)
add_test(NAME native_render COMMAND ib_native_render_tests)

# IB17.5: content identity, texture packs and fallback, without a GPU.
add_executable(ib_texture_tests unit/texture_packs.cpp)
target_link_libraries(ib_texture_tests PRIVATE ib_native_textures)
add_test(NAME texture_packs COMMAND ib_texture_tests)
add_executable(ib_texture_replacer_tests unit/texture_replacer.cpp)
target_link_libraries(ib_texture_replacer_tests PRIVATE ib_system)
add_test(NAME texture_replacer COMMAND ib_texture_replacer_tests)
if(TARGET ib-render-preview)
    add_test(NAME native_render_window COMMAND ib-render-preview --smoke)
endif()
get_property(_ib_prototype_vulkan GLOBAL PROPERTY IB_PROTOTYPE_VULKAN)
if(_ib_prototype_vulkan)
    add_test(NAME native_render_vulkan COMMAND ib_native_render_tests vulkan)
endif()
# IB17.4: smoothing, texture filter and contact shadow, each on made-up scenes.
if(TARGET ib_native_vulkan)
    add_executable(ib_picture_quality_tests unit/picture_quality.cpp)
    target_link_libraries(ib_picture_quality_tests PRIVATE ib_native_vulkan)
    add_test(NAME picture_quality_vulkan COMMAND ib_picture_quality_tests)
    if(WIN32) # why the card does not draw: a vulkan-1.dll that refuses every call, beside the test
        file(READ "${PROJECT_SOURCE_DIR}/native/include/ib/vk_loader.hpp" IB_VK_LIST)
        string(REGEX MATCHALL "vk[A-Z][A-Za-z0-9]+" IB_VK_LIST "${IB_VK_LIST}")
        list(REMOVE_DUPLICATES IB_VK_LIST)
        list(TRANSFORM IB_VK_LIST APPEND "=refuse")
        list(JOIN IB_VK_LIST "\n" IB_VK_LIST)
        file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/vulkan_refusing.def" CONTENT "EXPORTS\n@IB_VK_LIST@\n" @ONLY)
        add_library(ib_vulkan_refusing SHARED unit/vulkan_refusing.cpp "${CMAKE_CURRENT_BINARY_DIR}/vulkan_refusing.def")
        set_target_properties(ib_vulkan_refusing PROPERTIES PREFIX "" OUTPUT_NAME vulkan-1 ARCHIVE_OUTPUT_NAME ib_vulkan_refusing
                              RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/vulkan_missing")
        add_executable(ib_vulkan_missing_tests unit/vulkan_missing.cpp)
        target_link_libraries(ib_vulkan_missing_tests PRIVATE ib_native_vulkan)
        add_dependencies(ib_vulkan_missing_tests ib_vulkan_refusing)
        set_target_properties(ib_vulkan_missing_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/vulkan_missing")
        add_test(NAME vulkan_missing COMMAND ib_vulkan_missing_tests)
    endif()
endif()
# IB14: the SPIR-V kept in native/shaders/spirv matches the GLSL sources (needs glslc).
find_program(IB_GLSLC glslc HINTS "$ENV{VULKAN_SDK}/Bin")
if(IB_ENABLE_VULKAN AND IB_GLSLC)
    add_test(NAME spirv_current COMMAND "${CMAKE_COMMAND}" -DGLSLC=${IB_GLSLC} -DSOURCE=${PROJECT_SOURCE_DIR}
             -DWORK=${CMAKE_CURRENT_BINARY_DIR}/spirv-check -P "${PROJECT_SOURCE_DIR}/cmake/check_spirv.cmake")
endif()

add_executable(ib_legacy_devices_tests unit/legacy_devices.cpp)
target_link_libraries(ib_legacy_devices_tests PRIVATE ib_legacy_boot)
add_test(NAME legacy_devices COMMAND ib_legacy_devices_tests)
# IB17.3: the 16:9 picture.
add_executable(ib_wide_picture_tests unit/wide_picture.cpp)
target_link_libraries(ib_wide_picture_tests PRIVATE ib_legacy_boot)
add_test(NAME wide_picture COMMAND ib_wide_picture_tests)
# IB17.6: the picture between two of the game.
add_executable(ib_middle_picture_tests unit/middle_picture.cpp)
target_link_libraries(ib_middle_picture_tests PRIVATE ib_legacy_boot)
add_test(NAME middle_picture COMMAND ib_middle_picture_tests)

add_executable(ib_software_picture_tests unit/software_picture.cpp)
target_link_libraries(ib_software_picture_tests PRIVATE ib_legacy_boot)
add_test(NAME software_picture COMMAND ib_software_picture_tests)
# IB14: AICA voices and mix (start/end events, levels, mixing, loops, pitch, ADPCM, clock).
add_executable(ib_audio_synthesis_tests unit/audio_synthesis.cpp)
target_link_libraries(ib_audio_synthesis_tests PRIVATE ib_legacy_boot)
add_test(NAME audio_synthesis COMMAND ib_audio_synthesis_tests)

# IB15.5: the native services contract, and the translator's native sites (synthetic image).
add_executable(ib_system_contract_tests unit/system_contract.cpp)
target_link_libraries(ib_system_contract_tests PRIVATE ib_legacy_boot)
add_test(NAME system_contract COMMAND ib_system_contract_tests)
add_executable(ib_recomp_sites_tests unit/recomp_sites.cpp)
add_test(NAME recomp_sites COMMAND ib_recomp_sites_tests $<TARGET_FILE:ib-recomp> "${CMAKE_CURRENT_BINARY_DIR}/recomp-sites")
# IB17.0: what an installation over another keeps and changes.
if(WIN32)
    add_executable(ib_builder_choices_tests unit/builder_choices.cpp)
    target_link_libraries(ib_builder_choices_tests PRIVATE ib_builder_core)
    add_test(NAME builder_choices COMMAND ib_builder_choices_tests "${CMAKE_CURRENT_BINARY_DIR}/builder-choices")
    # What the player keeps in the game folder, over an update and over each way it can fail.
    add_executable(ib_install_package_tests unit/install_package.cpp)
    target_link_libraries(ib_install_package_tests PRIVATE ib_builder_core)
    add_test(NAME install_package COMMAND ib_install_package_tests "${CMAKE_CURRENT_BINARY_DIR}/install-package")
    # 0.15.2: the portable compiler's download. By hand, with "--online": the real files and servers with bad certificates.
    add_executable(ib_portable_download_tests unit/portable_download.cpp)
    target_link_libraries(ib_portable_download_tests PRIVATE ib_builder_core ws2_32)
    add_test(NAME portable_download COMMAND ib_portable_download_tests "${CMAKE_CURRENT_BINARY_DIR}/portable-download")
    set_tests_properties(portable_download PROPERTIES TIMEOUT 180)
    # What each program tells Windows about itself. The game is built only with IB_GENERATED_DIR.
    add_executable(ib_program_identity_tests unit/program_identity.cpp)
    target_compile_definitions(ib_program_identity_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(ib_program_identity_tests PRIVATE version)
    add_test(NAME program_identity COMMAND ib_program_identity_tests "${IB_VERSION}" "${PROJECT_SOURCE_DIR}"
             "$<TARGET_FILE:Illbleed-Recompiler>" "$<TARGET_FILE:ib-builder>" "$<TARGET_FILE:ib-recomp>"
             "$<$<BOOL:${IB_GENERATED_DIR}>:$<TARGET_FILE:Illbleed>>")
endif()
# IB16.3: the static search for device accesses, on an invented program.
find_package(Python3 3.11 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME device_sites COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/unit/device_sites.py"
             "${PROJECT_SOURCE_DIR}/tools/dev/find_device_sites.py")
    # IB16.4: the player's guide names buttons and answers that exist in the program.
    add_test(NAME campaign_guide COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/unit/campaign_guide.py"
             "${PROJECT_SOURCE_DIR}")
endif()

add_executable(ib_port_boundaries_tests unit/port_boundaries.cpp)
target_link_libraries(ib_port_boundaries_tests PRIVATE ib_legacy_boot ib_port)
add_test(NAME port_boundaries COMMAND ib_port_boundaries_tests)

if(TARGET ib_native_sdl)
    add_executable(ib_native_controls_tests unit/native_controls.cpp)
    target_link_libraries(ib_native_controls_tests PRIVATE ib_native_sdl SDL3::SDL3-static)
    add_test(NAME native_controls COMMAND ib_native_controls_tests)
    # IB14: SDL3 playback sink (skips when the machine has no playback device).
    add_executable(ib_native_audio_out_tests unit/native_audio_out.cpp)
    target_link_libraries(ib_native_audio_out_tests PRIVATE ib_native_sdl SDL3::SDL3-static)
    add_test(NAME native_audio_out COMMAND ib_native_audio_out_tests)
    # Both use SDL global state (virtual joysticks, audio): never in parallel.
    set_tests_properties(native_controls native_audio_out PROPERTIES RESOURCE_LOCK sdl)
    set_tests_properties(native_controls PROPERTIES RUN_SERIAL ON) # SDL device timing under load
endif()

add_executable(ib_native_saves_tests unit/native_saves.cpp)
target_link_libraries(ib_native_saves_tests PRIVATE ib_native_files ib_legacy_boot)
add_test(NAME native_saves COMMAND ib_native_saves_tests)

# Player settings, picture area, button layouts and the in-game menu.
add_executable(ib_game_settings_tests unit/game_settings.cpp)
target_link_libraries(ib_game_settings_tests PRIVATE ib_native_files ib_native_controls)
if(WIN32)
    target_sources(ib_game_settings_tests PRIVATE "${PROJECT_SOURCE_DIR}/app/settings_menu.cpp")
    target_include_directories(ib_game_settings_tests PRIVATE "${PROJECT_SOURCE_DIR}/app")
    target_link_libraries(ib_game_settings_tests PRIVATE user32 gdi32)
endif()
add_test(NAME game_settings COMMAND ib_game_settings_tests)

# The version in the main menu and the line that says when there is a newer one.
add_executable(ib_version_notice_tests unit/version_notice.cpp)
target_link_libraries(ib_version_notice_tests PRIVATE ib_native_version)
if(WIN32)
    target_compile_definitions(ib_version_notice_tests PRIVATE IB_VERSION_TEXT="${IB_VERSION}")
    target_link_libraries(ib_version_notice_tests PRIVATE ws2_32)
    add_test(NAME version_notice COMMAND ib_version_notice_tests "${CMAKE_CURRENT_BINARY_DIR}/version-notice" $<TARGET_FILE:ib-builder>)
else()
    add_test(NAME version_notice COMMAND ib_version_notice_tests "${CMAKE_CURRENT_BINARY_DIR}/version-notice")
endif()
set_tests_properties(version_notice PROPERTIES TIMEOUT 120)

# IB17.2: the PC SETTINGS line of the game's OPTIONS screen.
add_executable(ib_options_line_tests unit/options_line.cpp)
target_link_libraries(ib_options_line_tests PRIVATE ib_native_controls)
add_test(NAME options_line COMMAND ib_options_line_tests)

# Diagnostic recording (F5): history, limits, report, files and privacy.
add_executable(ib_diagnostic_recording_tests unit/diagnostic_recording.cpp)
target_link_libraries(ib_diagnostic_recording_tests PRIVATE ib_native_diagnostics)
add_test(NAME diagnostic_recording COMMAND ib_diagnostic_recording_tests)
# The log of the session: its numbers, the log of the session before and the notice of the software drawing.
add_executable(ib_play_log_tests unit/play_log.cpp)
target_link_libraries(ib_play_log_tests PRIVATE ib_native_diagnostics)
add_test(NAME play_log COMMAND ib_play_log_tests)

# IB16.0: the recorded session file (round trip, every cut, changes out of order).
add_executable(ib_session_tests unit/session.cpp)
target_link_libraries(ib_session_tests PRIVATE ib_port)
add_test(NAME session_file COMMAND ib_session_tests)

# IB16.1: the campaign (chain of sessions, seals, crashes, changed files), with sessions made by hand.
add_executable(ib_campaign_tests unit/campaign.cpp)
target_link_libraries(ib_campaign_tests PRIVATE ib_campaign)
add_test(NAME campaign_record COMMAND ib_campaign_tests)

# IB16.2: what a session went through: the union, the text, the kept file and the routines of an image.
add_executable(ib_coverage_tests unit/coverage.cpp)
target_link_libraries(ib_coverage_tests PRIVATE ib_campaign)
add_test(NAME coverage_record COMMAND ib_coverage_tests)

add_executable(ib_native_movie_tests unit/native_movie.cpp)
target_link_libraries(ib_native_movie_tests PRIVATE ib_native_movie)
add_test(NAME native_movie COMMAND ib_native_movie_tests)
