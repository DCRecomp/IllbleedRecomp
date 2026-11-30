# Checks that native/shaders/spirv holds the SPIR-V of the current GLSL sources:
# -DGLSLC=<glslc> -DSOURCE=<project root> -DWORK=<scratch folder>
file(MAKE_DIRECTORY "${WORK}")
foreach(stage vert frag)
    string(TOUPPER "${stage}" up)
    string(SUBSTRING "${up}" 0 1 first)
    string(SUBSTRING "${stage}" 1 -1 rest)
    execute_process(COMMAND "${GLSLC}" -O "${SOURCE}/native/shaders/pvr.${stage}" -o "${WORK}/pvr_${stage}.spv"
                    RESULT_VARIABLE failed)
    if(failed)
        message(FATAL_ERROR "glslc failed for pvr.${stage}")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -DINPUT=${WORK}/pvr_${stage}.spv -DOUTPUT=${WORK}/pvr_${stage}_spv.h
                            -DNAME=kPvr${first}${rest} -P "${SOURCE}/cmake/embed_spirv.cmake")
    file(READ "${WORK}/pvr_${stage}_spv.h" built)
    file(READ "${SOURCE}/native/shaders/spirv/pvr_${stage}_spv.h" kept)
    if(NOT built STREQUAL kept)
        message(FATAL_ERROR "native/shaders/spirv/pvr_${stage}_spv.h is out of date: configure with "
                            "-DIB_REGENERATE_SPIRV=ON and copy the header from the build folder")
    endif()
endforeach()
message(STATUS "SPIR-V up to date")
