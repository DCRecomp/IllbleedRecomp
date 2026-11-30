find_package(Python3 3.11 COMPONENTS Interpreter REQUIRED)
set(_driver "${CMAKE_CURRENT_SOURCE_DIR}/us_boot_entry.py")
set(_manifest "${PROJECT_SOURCE_DIR}/config/illbleed_us.toml")
set(_entry "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/us_entry_generated.cpp")
add_custom_command(
    OUTPUT "${_entry}"
    COMMAND "${Python3_EXECUTABLE}" "${_driver}" generate "${_manifest}"
            "${IB_US_BOOT_IMAGE}" "$<TARGET_FILE:ib-sh4-aot>" "${_entry}"
    DEPENDS ib-sh4-aot "${IB_US_BOOT_IMAGE}" "${_driver}" "${_manifest}"
    VERBATIM)
add_library(ib_us_entry_block STATIC "${_entry}")
target_link_libraries(ib_us_entry_block PRIVATE ib_sh4_state)
add_executable(ib_us_boot_entry us_boot_entry.cpp)
target_link_libraries(ib_us_boot_entry PRIVATE ib_us_entry_block ib_sh4_state)
add_test(NAME us_boot_entry COMMAND "${Python3_EXECUTABLE}" "${_driver}" verify
         "${_manifest}" "${IB_US_BOOT_IMAGE}" "$<TARGET_FILE:ib_us_boot_entry>")

if(IB_US_BOOT_CAPTURE OR IB_US_ROUTINE_CAPTURE OR IB_US_CHAIN_CAPTURE OR IB_US_STARTUP_CAPTURE OR IB_US_STARTUP_RETURN_CAPTURE)
    set(_cached "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/us_cached_generated.cpp")
    add_custom_command(
        OUTPUT "${_cached}"
        COMMAND "${Python3_EXECUTABLE}" "${_driver}" generate-cached "${_manifest}"
                "${IB_US_BOOT_IMAGE}" "$<TARGET_FILE:ib-sh4-aot>" "${_cached}"
        DEPENDS ib-sh4-aot "${IB_US_BOOT_IMAGE}" "${_driver}" "${_manifest}"
        VERBATIM)
    add_executable(ib_us_cached_boot us_cached_boot.cpp "${_cached}")
    if(IB_US_ROUTINE_CAPTURE OR IB_US_CHAIN_CAPTURE OR IB_US_STARTUP_CAPTURE OR IB_US_STARTUP_RETURN_CAPTURE)
        set(_routine "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/us_routine_generated.cpp")
        add_custom_command(OUTPUT "${_routine}"
            COMMAND "${Python3_EXECUTABLE}" "${_driver}" generate-routine "${_manifest}"
                    "${IB_US_BOOT_IMAGE}" "$<TARGET_FILE:ib-sh4-aot>" "${_routine}"
            DEPENDS ib-sh4-aot "${IB_US_BOOT_IMAGE}" "${_driver}" "${_manifest}" VERBATIM)
        target_sources(ib_us_cached_boot PRIVATE "${_routine}")
        target_compile_definitions(ib_us_cached_boot PRIVATE IB_HAS_BOOT_ROUTINE)
    endif()
    target_link_libraries(ib_us_cached_boot PRIVATE ib_us_entry_block ib_sh4_state)
    if(IB_US_STARTUP_CAPTURE OR IB_US_STARTUP_RETURN_CAPTURE)
        set(_startup "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/us_startup_generated.cpp")
        add_custom_command(OUTPUT "${_startup}"
            COMMAND "${Python3_EXECUTABLE}" "${_driver}" generate-startup "${_manifest}"
                    "${IB_US_BOOT_IMAGE}" "$<TARGET_FILE:ib-sh4-aot>" "${_startup}"
            DEPENDS ib-sh4-aot "${IB_US_BOOT_IMAGE}" "${_driver}" "${_manifest}" VERBATIM)
        target_sources(ib_us_cached_boot PRIVATE "${_startup}")
        target_compile_definitions(ib_us_cached_boot PRIVATE IB_HAS_STARTUP)
    endif()
    if(IB_US_STARTUP_CAPTURE)
        add_test(NAME us_boot_startup COMMAND ib_us_cached_boot startup)
        set_tests_properties(us_boot_startup PROPERTIES WORKING_DIRECTORY "${IB_US_STARTUP_CAPTURE}" TIMEOUT 15)
    endif()
    if(IB_US_STARTUP_RETURN_CAPTURE)
        set(_call "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/us_startup_call_generated.cpp")
        add_custom_command(OUTPUT "${_call}"
            COMMAND "${Python3_EXECUTABLE}" "${_driver}" generate-startup-call "${_manifest}"
                    "${IB_US_BOOT_IMAGE}" "$<TARGET_FILE:ib-sh4-aot>" "${_call}"
            DEPENDS ib-sh4-aot "${IB_US_BOOT_IMAGE}" "${_driver}" "${_manifest}" VERBATIM)
        target_sources(ib_us_cached_boot PRIVATE "${_call}")
        target_compile_definitions(ib_us_cached_boot PRIVATE IB_HAS_STARTUP_CALL)
        add_test(NAME us_boot_startup_return COMMAND ib_us_cached_boot startup-return)
        set_tests_properties(us_boot_startup_return PROPERTIES WORKING_DIRECTORY "${IB_US_STARTUP_RETURN_CAPTURE}" TIMEOUT 15)
    endif()
    if(IB_US_BOOT_CAPTURE)
        add_test(NAME us_cached_boot COMMAND ib_us_cached_boot)
        set_tests_properties(us_cached_boot PROPERTIES WORKING_DIRECTORY "${IB_US_BOOT_CAPTURE}" TIMEOUT 15)
    endif()
    if(IB_US_ROUTINE_CAPTURE)
        add_test(NAME us_boot_routine COMMAND ib_us_cached_boot routine)
        set_tests_properties(us_boot_routine PROPERTIES WORKING_DIRECTORY "${IB_US_ROUTINE_CAPTURE}" TIMEOUT 15)
    endif()
    if(IB_US_CHAIN_CAPTURE)
        add_test(NAME us_boot_chained COMMAND ib_us_cached_boot chained)
        set_tests_properties(us_boot_chained PROPERTIES WORKING_DIRECTORY "${IB_US_CHAIN_CAPTURE}" TIMEOUT 15)
    endif()
endif()
