set(IB_US_TIMER_CAPTURE "" CACHE PATH "Flycast capture after timer setup")
set(IB_US_FIRST_FRAME_REFERENCE "" CACHE PATH "Captura do Flycast com a entrada, o log de eventos e os quadros de referência da IB05")
set(IB_US_ROUTE_REFERENCE "" CACHE PATH "Captura do Flycast com a entrada e os quadros do roteiro da IB06")
set(IB_US_GDI "" CACHE FILEPATH "GDI local da edição USA")
set(IB_US_FLASH "" CACHE FILEPATH "Cópia local de 128 KiB da flash usada na captura de referência")
set(IB_US_BOOT_CAPTURE "" CACHE PATH "Captura local pareada do Flycast para validar a RAM")
set(IB_US_ROUTINE_CAPTURE "" CACHE PATH "Captura da rotina USA e de seu retorno")
set(IB_US_CHAIN_CAPTURE "" CACHE PATH "Captura contínua da entrada USA até o retorno da rotina")
set(IB_US_STARTUP_CAPTURE "" CACHE PATH "Captura contínua da entrada até a primeira chamada em 8C02E394")
set(IB_US_STARTUP_RETURN_CAPTURE "" CACHE PATH "Captura contínua até o retorno em 8C02E398")
set(IB_US_IP_IMAGE "" CACHE FILEPATH "IP.BIN do disco USA")
if(IB_US_BOOT_IMAGE)
    include(boot_blocks.cmake)
endif()
# IB16.3: every device access the search finds in the two boot images is in the site tables.
function(ib_device_sites name image base)
    if(image AND Python3_Interpreter_FOUND)
        add_test(NAME us_device_sites_${name} COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/dev/find_device_sites.py"
                 "${image}" ${base} "${PROJECT_SOURCE_DIR}/config/ib15_sites_${name}_us.tsv")
        set_tests_properties(us_device_sites_${name} PROPERTIES TIMEOUT 120)
    endif()
endfunction()
ib_device_sites(main "${IB_US_BOOT_IMAGE}" 8c010000)
ib_device_sites(boot "${IB_US_IP_IMAGE}" 8c008000)
if(TARGET ib_game_image)
    # The replays stop inside a block; the product image has no such check.
    get_target_property(_image_sources ib_game_image SOURCES)
    get_target_property(_image_options ib_game_image COMPILE_OPTIONS)
    add_library(ib_game_image_stops STATIC ${_image_sources})
    target_compile_definitions(ib_game_image_stops PRIVATE IB_IMAGE_STOP_CHECKS)
    target_link_libraries(ib_game_image_stops PUBLIC ib_sh4_state)
    if(_image_options)
        target_compile_options(ib_game_image_stops PRIVATE ${_image_options})
    endif()
    add_executable(ib_us_full_replay us_cached_boot.cpp)
    target_compile_definitions(ib_us_full_replay PRIVATE IB_FULL_IMAGE IB_HAS_STARTUP IB_HAS_STARTUP_CALL)
    target_link_libraries(ib_us_full_replay PRIVATE ib_game_image_stops)
    function(ib_full_checkpoint label capture)
        if(${capture})
            add_test(NAME us_full_${label} COMMAND ib_us_full_replay ${ARGN})
            set_tests_properties(us_full_${label} PROPERTIES WORKING_DIRECTORY "${${capture}}" TIMEOUT 30)
        endif()
    endfunction()
    ib_full_checkpoint(boot IB_US_BOOT_CAPTURE)
    ib_full_checkpoint(routine IB_US_ROUTINE_CAPTURE routine)
    ib_full_checkpoint(chain IB_US_CHAIN_CAPTURE chained)
    ib_full_checkpoint(startup IB_US_STARTUP_CAPTURE startup)
    ib_full_checkpoint(startup_return IB_US_STARTUP_RETURN_CAPTURE startup-return)
    ib_full_checkpoint(timer_setup IB_US_TIMER_CAPTURE timer-setup)
endif()
if(TARGET ib_game_image)
    add_executable(ib_us_first_frame us_first_frame.cpp)
    target_link_libraries(ib_us_first_frame PRIVATE ib_game_image ib_legacy_boot ib_legacy_sh4_interpreter)
    if(IB_US_FIRST_FRAME_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
        add_test(NAME us_first_frame
                 COMMAND ib_us_first_frame "${IB_US_FIRST_FRAME_REFERENCE}" "${IB_US_GDI}" "${IB_US_FLASH}"
                         "${CMAKE_CURRENT_BINARY_DIR}/us_first_frame")
        set_tests_properties(us_first_frame PROPERTIES TIMEOUT 120)
    endif()
endif()
# IB07: a second, independent extraction of the disc compared sector by sector.
set(IB_US_SHADOW_GDI "" CACHE FILEPATH "Segunda extração GDI do disco USA para o comparador em sombra")
set(IB_US_SHADOW_FILES "" CACHE PATH "Pasta com files/ e disc.index do provedor nativo (IB08) para o comparador em sombra")
set(_ib_shadow)
if(IB_US_SHADOW_FILES)
    set(_ib_shadow --shadow-files "${IB_US_SHADOW_FILES}")
elseif(IB_US_SHADOW_GDI)
    set(_ib_shadow --shadow-gdi "${IB_US_SHADOW_GDI}")
endif()
if(TARGET ib_game_image)
    add_executable(ib_us_input_route us_input_route.cpp)
    target_link_libraries(ib_us_input_route PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid)
    if(TARGET ib_native_vulkan)
        target_link_libraries(ib_us_input_route PRIVATE ib_native_vulkan)
        target_compile_definitions(ib_us_input_route PRIVATE IB_HAS_VULKAN)
    endif()
    if(IB_US_ROUTE_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
        add_test(NAME us_input_route
                 COMMAND ib_us_input_route "${IB_US_ROUTE_REFERENCE}" "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt"
                         "${IB_US_GDI}" "${IB_US_FLASH}" "${CMAKE_CURRENT_BINARY_DIR}/us_input_route" ${_ib_shadow})
        set_tests_properties(us_input_route PROPERTIES TIMEOUT 600)
    endif()
endif()
if(TARGET ib_game_image)
    # Performance host (not a test): host time per field on a route, and a state hash.
    add_executable(ib_us_perf_route us_perf_route.cpp)
    target_link_libraries(ib_us_perf_route PRIVATE ib_game_image ib_legacy_hybrid)
    if(TARGET ib_native_vulkan)
        target_link_libraries(ib_us_perf_route PRIVATE ib_native_vulkan)
        target_compile_definitions(ib_us_perf_route PRIVATE IB_HAS_VULKAN)
    endif()
    add_executable(ib_us_disc_entry us_disc_entry.cpp)
    target_link_libraries(ib_us_disc_entry PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid)
    if(IB_US_FIRST_FRAME_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
        add_test(NAME us_disc_entry
                 COMMAND ib_us_disc_entry "${IB_US_FIRST_FRAME_REFERENCE}" "${IB_US_GDI}" "${IB_US_FLASH}")
        set_tests_properties(us_disc_entry PROPERTIES TIMEOUT 120)
    endif()
endif()
# IB06: the Builder installs from the user's disc image (long: recompiles and compiles the game).
set(IB_US_DISC_IMAGE "" CACHE FILEPATH "Imagem local do disco USA (GDI ou CHD) para o teste do Builder")
set(IB_CHDMAN "" CACHE FILEPATH "chdman.exe para imagens CHD")
if(WIN32 AND IB_US_DISC_IMAGE AND TARGET ib-builder)
    set(_builder_args --disc "${IB_US_DISC_IMAGE}" --out "${CMAKE_CURRENT_BINARY_DIR}/builder-install"
                      --kit "${PROJECT_SOURCE_DIR}" --recomp "$<TARGET_FILE:ib-recomp>")
    if(IB_CHDMAN)
        list(APPEND _builder_args --chdman "${IB_CHDMAN}")
    endif()
    add_test(NAME builder_install COMMAND ib-builder ${_builder_args})
    set_tests_properties(builder_install PROPERTIES TIMEOUT 7200 PASS_REGULAR_EXPRESSION "verify ok")
endif()
# IB08: native file provider against the raw tracks, every sector of every data track.
if(IB_US_GDI)
    add_executable(ib_us_file_disc us_file_disc.cpp)
    target_link_libraries(ib_us_file_disc PRIVATE ib_legacy_boot ib_port)
    add_test(NAME us_file_disc COMMAND ib_us_file_disc "${IB_US_GDI}" "${CMAKE_CURRENT_BINARY_DIR}/us_file_disc")
    set_tests_properties(us_file_disc PROPERTIES TIMEOUT 1800)
endif()
# IB09: repeated runs keep the device events in the same order and time.
if(TARGET ib_game_image)
    add_executable(ib_us_event_order us_event_order.cpp)
    target_link_libraries(ib_us_event_order PRIVATE ib_game_image ib_legacy_hybrid)
    if(IB_US_FIRST_FRAME_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
        add_test(NAME us_event_order COMMAND ib_us_event_order "${IB_US_FIRST_FRAME_REFERENCE}" "${IB_US_GDI}" "${IB_US_FLASH}" 1600)
        set_tests_properties(us_event_order PROPERTIES TIMEOUT 600)
    endif()
endif()
# IB15.1: references of the whole route with a fixed console clock, to compare each later cut of IB15.
set(IB_US_IB15_REFS "" CACHE FILEPATH "Referencias da IB15 (ib15_refs capture), arquivo privado")
if(TARGET ib_game_image)
    add_executable(ib15_refs ib15_refs.cpp)
    target_link_libraries(ib15_refs PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid)
    if(IB_US_GDI AND IB_US_FLASH)
        # Without a file: two runs are equal and a press one poll later is detected.
        add_test(NAME ib15_references_repeat
                 COMMAND ib15_refs repeat "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" "${IB_US_FLASH}" 600 60)
        set_tests_properties(ib15_references_repeat PROPERTIES TIMEOUT 600)
        # IB15.4: the devices run at the next event; running them after every block gives the same game.
        add_test(NAME ib15_events_every_block
                 COMMAND ib15_refs everyblock "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" "${IB_US_FLASH}" 1200 60)
        set_tests_properties(ib15_events_every_block PROPERTIES TIMEOUT 900 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "events ok")
        if(IB_US_IB15_REFS)
            add_test(NAME ib15_references
                     COMMAND ib15_refs check "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" "${IB_US_FLASH}"
                             2400 60 "${IB_US_IB15_REFS}")
            set_tests_properties(ib15_references PROPERTIES TIMEOUT 900)
            # IB15.2: the same reference with the bootstrap, copied routines and sound driver compiled.
            add_test(NAME ib15_references_compiled
                     COMMAND ib15_refs check "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" "${IB_US_FLASH}"
                             2400 60 "${IB_US_IB15_REFS}")
            set_tests_properties(ib15_references_compiled PROPERTIES TIMEOUT 900 ENVIRONMENT "IB_COMPILED=1"
                                 PASS_REGULAR_EXPRESSION "native_sdk_calls=[1-9].*outside_services=0.*references ok")
            # IB15.5: and with the SDK's hardware functions as the disc has them, not the C++ ones.
            add_test(NAME ib15_references_disc_sdk
                     COMMAND ib15_refs check "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" "${IB_US_FLASH}"
                             2400 60 "${IB_US_IB15_REFS}")
            set_tests_properties(ib15_references_disc_sdk PROPERTIES TIMEOUT 900 ENVIRONMENT "IB_COMPILED=1;IB15_SDK_SKIP=all"
                                 PASS_REGULAR_EXPRESSION "native_sdk_calls=0 .*references ok")
        endif()
    endif()
endif()
# IB15.5b: distinct pictures per second of game time on the park route; the old cost per block must fail.
if(TARGET ib_game_image)
    add_executable(ib15_rate ib15_rate.cpp)
    target_link_libraries(ib15_rate PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid)
    if(IB_US_GDI AND IB_US_FLASH)
        add_test(NAME ib15_park_rate
                 COMMAND ib15_rate check "${PROJECT_SOURCE_DIR}/config/ib15_route_park_us.txt" "${IB_US_GDI}" "${IB_US_FLASH}" 48 27 60)
        set_tests_properties(ib15_park_rate PROPERTIES TIMEOUT 900 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "rate ok")
        # The loop in which the game waits for a field: counting its passes gives the same machine as running them.
        add_test(NAME ib15_flag_wait
                 COMMAND ib15_rate waits "${PROJECT_SOURCE_DIR}/config/ib15_route_park_us.txt" "${IB_US_GDI}" "${IB_US_FLASH}" 48)
        set_tests_properties(ib15_flag_wait PROPERTIES TIMEOUT 900 PROCESSORS 2 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "waits ok")
    endif()
endif()
# Internal resolution: the window gets the large picture of the buffer on the screen.
if(TARGET ib_game_image)
    add_executable(ib16_high_picture ib16_high_picture.cpp)
    target_link_libraries(ib16_high_picture PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid)
    if(IB_US_GDI)
        add_test(NAME ib16_high_picture COMMAND ib16_high_picture "${PROJECT_SOURCE_DIR}/config/ib15_route_park_us.txt" "${IB_US_GDI}" 2900)
        set_tests_properties(ib16_high_picture PROPERTIES TIMEOUT 900 PROCESSORS 2 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "high picture ok" FAIL_REGULAR_EXPRESSION "FAILED")
    endif()
endif()
# IB17.2: the PC SETTINGS line in the game's OPTIONS screen; without the option nothing changes.
if(TARGET ib_game_image)
    add_executable(ib17_options_line ib17_options_line.cpp)
    target_link_libraries(ib17_options_line PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid ib_native_controls)
    if(IB_US_GDI)
        add_test(NAME ib17_options_line COMMAND ib17_options_line "${PROJECT_SOURCE_DIR}/config/ib17_route_options_us.txt" "${IB_US_GDI}")
        set_tests_properties(ib17_options_line PROPERTIES TIMEOUT 900 PROCESSORS 3 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "options line ok" FAIL_REGULAR_EXPRESSION "FAILED")
    endif()
endif()
# The sign that the main menu is on the screen: only there, and reading it changes nothing.
if(TARGET ib_game_image)
    add_executable(version_menu version_menu.cpp)
    target_link_libraries(version_menu PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid ib_native_version)
    if(IB_US_GDI)
        add_test(NAME version_menu COMMAND version_menu "${PROJECT_SOURCE_DIR}/config/ib17_route_options_us.txt"
                 "${PROJECT_SOURCE_DIR}/config/ib16_route_pilot_1_us.txt" "${IB_US_GDI}")
        set_tests_properties(version_menu PROPERTIES TIMEOUT 900 PROCESSORS 4 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "version menu ok" FAIL_REGULAR_EXPRESSION "FAILED")
    endif()
endif()
# IB17.3: the 16:9 picture shows more of the world and does not change the game.
if(TARGET ib_game_image)
    add_executable(ib17_wide ib17_wide.cpp)
    target_link_libraries(ib17_wide PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid)
    if(IB_US_GDI)
        add_test(NAME ib17_wide COMMAND ib17_wide "${PROJECT_SOURCE_DIR}/config/ib15_route_park_us.txt" "${IB_US_GDI}" 2900)
        set_tests_properties(ib17_wide PROPERTIES TIMEOUT 900 PROCESSORS 2 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "wide picture ok" FAIL_REGULAR_EXPRESSION "FAILED")
    endif()
endif()
# IB17.6: the pictures between two of the game, with the game unchanged.
if(TARGET ib_game_image)
    add_executable(ib17_smooth ib17_smooth.cpp)
    target_link_libraries(ib17_smooth PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid)
    if(TARGET ib_native_vulkan)
        target_link_libraries(ib17_smooth PRIVATE ib_native_vulkan)
        target_compile_definitions(ib17_smooth PRIVATE IB_HAS_VULKAN)
    endif()
    if(IB_US_GDI)
        add_test(NAME ib17_smooth COMMAND ib17_smooth check "${PROJECT_SOURCE_DIR}/config/ib17_route_options_us.txt" "${IB_US_GDI}" 1000 552 912)
        set_tests_properties(ib17_smooth PROPERTIES TIMEOUT 900 PROCESSORS 2 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "smooth pictures ok" FAIL_REGULAR_EXPRESSION "FAILED")
    endif()
endif()
# IB16.0: a recorded session plays again as the same game, and a changed one is reported where it changed.
if(TARGET ib_game_image)
    add_executable(ib16_session ib16_session.cpp)
    target_link_libraries(ib16_session PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid ib_native_files ib_campaign)
    add_executable(ib16_coverage ib16_coverage.cpp)
    target_link_libraries(ib16_coverage PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid ib_native_files ib_campaign)
    if(IB_US_GDI)
        add_test(NAME ib16_session_replay
                 COMMAND ib16_session check "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" 1500
                         "${CMAKE_CURRENT_BINARY_DIR}/ib16-session")
        set_tests_properties(ib16_session_replay PROPERTIES TIMEOUT 900 PROCESSORS 4 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "session ok" FAIL_REGULAR_EXPRESSION "WRONG;FAILED")
        # IB16.1: linked sessions, one of them cut, checked as a campaign.
        add_test(NAME ib16_campaign_check
                 COMMAND ib16_session campaign "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" 600
                         "${CMAKE_CURRENT_BINARY_DIR}/ib16-campaign")
        set_tests_properties(ib16_campaign_check PROPERTIES TIMEOUT 900 PROCESSORS 3 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "campaign ok" FAIL_REGULAR_EXPRESSION "FAILED")
        # IB16.3: a new game, two saves made by the game itself, a cut and two loads.
        add_test(NAME ib16_pilot
                 COMMAND ib16_session pilot "${PROJECT_SOURCE_DIR}/config/ib16_route_pilot_1_us.txt" "${IB_US_GDI}" 9000
                         "${CMAKE_CURRENT_BINARY_DIR}/ib16-pilot")
        set_tests_properties(ib16_pilot PROPERTIES TIMEOUT 1200 PROCESSORS 3 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "pilot ok" FAIL_REGULAR_EXPRESSION "FAILED")
        # IB16.2: the watcher of a session against the machine, and the credits of both endings run to their end.
        add_test(NAME ib16_coverage_route
                 COMMAND ib16_coverage route "${PROJECT_SOURCE_DIR}/config/ib15_route_park_us.txt" "${IB_US_GDI}" 1500)
        foreach(_ending A B)
            add_test(NAME ib16_ending_${_ending}
                     COMMAND ib16_coverage ending "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" ${_ending})
        endforeach()
        set_tests_properties(ib16_coverage_route ib16_ending_A ib16_ending_B PROPERTIES TIMEOUT 900 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "coverage ok" FAIL_REGULAR_EXPRESSION "FAILED")
    endif()
endif()
# IB11: route with a memory card from the save store.
if(TARGET ib_game_image)
    add_executable(ib_us_save_route us_save_route.cpp)
    target_link_libraries(ib_us_save_route PRIVATE ib_game_image ib_legacy_hybrid ib_native_files)
endif()
if(TARGET ib_us_save_route AND IB_US_FIRST_FRAME_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
    add_test(NAME us_card_boot COMMAND ib_us_save_route "${IB_US_FIRST_FRAME_REFERENCE}" "${PROJECT_SOURCE_DIR}/config/ib11_card_boot.txt"
             "${IB_US_GDI}" "${IB_US_FLASH}" "${CMAKE_CURRENT_BINARY_DIR}/card-save" "${CMAKE_CURRENT_BINARY_DIR}/card-boot")
    set_tests_properties(us_card_boot PROPERTIES TIMEOUT 300 PASS_REGULAR_EXPRESSION "block_reads=[1-9]")
endif()
# IB12: the Sofdec movie of the disc against an independent decoder.
set(IB_US_MOVIE_DIR "" CACHE PATH "Pasta com SFD000.SFD e as referências ref.rgba e ref.pcm (ffmpeg)")
add_executable(ib_us_movie us_movie.cpp)
target_link_libraries(ib_us_movie PRIVATE ib_native_movie)
if(IB_US_MOVIE_DIR)
    add_test(NAME us_movie COMMAND ib_us_movie "${IB_US_MOVIE_DIR}/SFD000.SFD" "${IB_US_MOVIE_DIR}/ref.rgba" "${IB_US_MOVIE_DIR}/ref.pcm")
endif()
# IB13: software and Vulkan execute the same command lists along the IB06 route.
if(TARGET ib_game_image AND TARGET ib_native_vulkan)
    add_executable(ib_us_render_backends us_render_backends.cpp)
    target_link_libraries(ib_us_render_backends PRIVATE ib_game_image ib_legacy_hybrid ib_native_vulkan)
    if(IB_US_FIRST_FRAME_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
        add_test(NAME us_render_backends COMMAND ib_us_render_backends "${IB_US_FIRST_FRAME_REFERENCE}"
                 "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" "${IB_US_FLASH}" 10
                 "${CMAKE_CURRENT_BINARY_DIR}/render-backends")
        set_tests_properties(us_render_backends PROPERTIES TIMEOUT 900)
    endif()
endif()
# IB13: the IB06 route rendered by Vulkan against the Flycast captures.
if(TARGET ib_us_input_route AND TARGET ib_native_vulkan AND IB_US_ROUTE_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
    add_test(NAME us_input_route_vulkan
             COMMAND ib_us_input_route "${IB_US_ROUTE_REFERENCE}" "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt"
                     "${IB_US_GDI}" "${IB_US_FLASH}" "${CMAKE_CURRENT_BINARY_DIR}/us_input_route_vulkan")
    set_tests_properties(us_input_route_vulkan PROPERTIES TIMEOUT 900 ENVIRONMENT "IB_RENDER_BACKEND=vulkan"
                         PASS_REGULAR_EXPRESSION "render_backend=vulkan fallbacks=0.*route ok")
endif()
# IB14: AICA output along the IB06 route: voice events, levels and the sample clock.
if(TARGET ib_game_image)
    add_executable(ib_us_audio_route us_audio_route.cpp)
    target_link_libraries(ib_us_audio_route PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid)
    if(TARGET ib_native_vulkan)
        target_link_libraries(ib_us_audio_route PRIVATE ib_native_vulkan)
        target_compile_definitions(ib_us_audio_route PRIVATE IB_HAS_VULKAN)
    endif()
    if(IB_US_FIRST_FRAME_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
        add_test(NAME us_audio_route COMMAND ib_us_audio_route "${IB_US_FIRST_FRAME_REFERENCE}"
                 "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" "${IB_US_FLASH}"
                 "${CMAKE_CURRENT_BINARY_DIR}/audio-route")
        set_tests_properties(us_audio_route PROPERTIES TIMEOUT 900 PASS_REGULAR_EXPRESSION "audio route ok")
    endif()
endif()
# IB14 performance: the IB06 route as Illbleed.exe runs it (Vulkan, render beside the CPU,
# display reported when the render completes) against the Flycast captures.
if(TARGET ib_us_input_route AND TARGET ib_native_vulkan AND IB_US_ROUTE_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
    add_test(NAME us_input_route_game_config
             COMMAND ib_us_input_route "${IB_US_ROUTE_REFERENCE}" "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt"
                     "${IB_US_GDI}" "${IB_US_FLASH}" "${CMAKE_CURRENT_BINARY_DIR}/us_input_route_game_config")
    set_tests_properties(us_input_route_game_config PROPERTIES TIMEOUT 900
                         ENVIRONMENT "IB_RENDER_BACKEND=vulkan;IB_ASYNC_RENDER=1"
                         PASS_REGULAR_EXPRESSION "render_backend=vulkan fallbacks=0.*route ok")
endif()
# IB14: internal resolution 2x (Vulkan): the reduced frame in VRAM still matches the Flycast captures.
if(TARGET ib_us_input_route AND TARGET ib_native_vulkan AND IB_US_ROUTE_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
    add_test(NAME us_input_route_scale2
             COMMAND ib_us_input_route "${IB_US_ROUTE_REFERENCE}" "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt"
                     "${IB_US_GDI}" "${IB_US_FLASH}" "${CMAKE_CURRENT_BINARY_DIR}/us_input_route_scale2")
    set_tests_properties(us_input_route_scale2 PROPERTIES TIMEOUT 900
                         ENVIRONMENT "IB_RENDER_BACKEND=vulkan;IB_ASYNC_RENDER=1;IB_RENDER_SCALE=2"
                         PASS_REGULAR_EXPRESSION "render_backend=vulkan fallbacks=0.*route ok")
endif()
# IB15.2: the product configuration (compiled IP.BIN bootstrap, routines copied to RAM and sound
# driver); the interpreters are counted, to prove that nothing reaches them.
if(TARGET ib_game_image)
    add_executable(ib15_compiled_code ib15_compiled_code.cpp)
    target_link_libraries(ib15_compiled_code PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid)
    if(IB_US_ROUTE_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
        foreach(_part driver disc)
            add_test(NAME ib15_compiled_${_part}
                     COMMAND ib15_compiled_code "${IB_US_ROUTE_REFERENCE}" "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt"
                             "${IB_US_GDI}" "${IB_US_FLASH}" 1300 ${_part})
            set_tests_properties(ib15_compiled_${_part} PROPERTIES TIMEOUT 900)
        endforeach()
    endif()
    if(IB_US_FIRST_FRAME_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
        add_test(NAME us_disc_entry_compiled COMMAND ib_us_disc_entry "${IB_US_FIRST_FRAME_REFERENCE}" "${IB_US_GDI}" "${IB_US_FLASH}")
        set_tests_properties(us_disc_entry_compiled PROPERTIES TIMEOUT 600 ENVIRONMENT "IB_COMPILED=1")
        add_test(NAME us_audio_route_compiled COMMAND ib_us_audio_route "${IB_US_FIRST_FRAME_REFERENCE}"
                 "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt" "${IB_US_GDI}" "${IB_US_FLASH}"
                 "${CMAKE_CURRENT_BINARY_DIR}/audio-route-compiled")
        set_tests_properties(us_audio_route_compiled PROPERTIES TIMEOUT 900 ENVIRONMENT "IB_COMPILED=1"
                             PASS_REGULAR_EXPRESSION "audio route ok")
    endif()
    if(TARGET ib_native_vulkan AND IB_US_ROUTE_REFERENCE AND IB_US_GDI AND IB_US_FLASH)
        add_test(NAME us_input_route_compiled
                 COMMAND ib_us_input_route "${IB_US_ROUTE_REFERENCE}" "${PROJECT_SOURCE_DIR}/config/ib06_route_us.txt"
                         "${IB_US_GDI}" "${IB_US_FLASH}" "${CMAKE_CURRENT_BINARY_DIR}/us_input_route_compiled")
        set_tests_properties(us_input_route_compiled PROPERTIES TIMEOUT 900
                             ENVIRONMENT "IB_COMPILED=1;IB_RENDER_BACKEND=vulkan;IB_ASYNC_RENDER=1"
                             PASS_REGULAR_EXPRESSION "render_backend=vulkan fallbacks=0.*route ok")
    endif()
endif()
# IB15.5 validation tools, built on request: the native sites tables (ib15_probe) and the block
# counts and traces of the SDK functions replaced by C++. ib_dev_shots: pictures and RAM along a route.
# ib_dev_scenes: opens a scene, a room or a story event that no route reaches.
if(TARGET ib_game_image_sites)
    add_executable(ib15_probe EXCLUDE_FROM_ALL ib15_probe.cpp)
    target_link_libraries(ib15_probe PRIVATE ib_game_image_sites ib_boot_image_sites ib_sound_driver ib_legacy_hybrid)
    foreach(_tool ib15_fncount ib15_fntrace ib15_g2trace ib_dev_shots ib_dev_scenes)
        add_executable(${_tool} EXCLUDE_FROM_ALL ${_tool}.cpp)
        target_link_libraries(${_tool} PRIVATE ib_game_image ib_boot_image ib_sound_driver ib_legacy_hybrid)
    endforeach()
    target_link_libraries(ib_dev_scenes PRIVATE ib_native_files)
    if(TARGET ib_native_vulkan)
        target_link_libraries(ib_dev_shots PRIVATE ib_native_vulkan ib_native_controls)
        target_compile_definitions(ib_dev_shots PRIVATE IB_HAS_VULKAN)
        target_link_libraries(ib_dev_scenes PRIVATE ib_native_vulkan)
        target_compile_definitions(ib_dev_scenes PRIVATE IB_HAS_VULKAN)
        # IB17.4: draws a list saved by ib_dev_shots again, with each quality given.
        add_executable(ib_dev_quality EXCLUDE_FROM_ALL ib_dev_quality.cpp)
        target_link_libraries(ib_dev_quality PRIVATE ib_native_vulkan)
    endif()
endif()
