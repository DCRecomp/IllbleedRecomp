# Checks that native/shaders/spirv holds the SPIR-V of the current GLSL sources:
# -DGLSLC=<glslc> -DSOURCE=<project root> -DWORK=<scratch folder>
cmake_minimum_required(VERSION 3.25)
include("${SOURCE}/cmake/spirv_list.cmake")
file(MAKE_DIRECTORY "${WORK}")
foreach(_entry IN LISTS IB_SPIRV)
    ib_spirv_entry("${_entry}")
    execute_process(COMMAND "${GLSLC}" -O ${_flags} "${SOURCE}/native/shaders/${_file}" -o "${WORK}/${_name}.spv"
                    RESULT_VARIABLE failed)
    if(failed)
        message(FATAL_ERROR "glslc failed for ${_file} (${_name})")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -DINPUT=${WORK}/${_name}.spv -DOUTPUT=${WORK}/${_name}_spv.h
                            -DNAME=${_array} -P "${SOURCE}/cmake/embed_spirv.cmake")
    file(READ "${WORK}/${_name}_spv.h" built)
    file(READ "${SOURCE}/native/shaders/spirv/${_name}_spv.h" kept)
    if(NOT built STREQUAL kept)
        message(FATAL_ERROR "native/shaders/spirv/${_name}_spv.h is out of date: configure with "
                            "-DIB_REGENERATE_SPIRV=ON and copy the header from the build folder")
    endif()
endforeach()
message(STATUS "SPIR-V up to date")
