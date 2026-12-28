# What each program says about itself to Windows: product, description, version, author, icon and manifest.
# The version comes from VERSION.txt (IB_VERSION). The same resource script serves MSVC's rc.exe and the
# portable compiler's Zig rc, so it uses numbers instead of windows.h names.

function(ib_windows_program target description)
    enable_language(RC)
    set(IB_PROGRAM_DESCRIPTION "${description}")
    set(IB_PROGRAM_FILE "${target}.exe")
    set(IB_PROGRAM_ICON "${PROJECT_SOURCE_DIR}/app/res/illbleed.ico")
    set(IB_PROGRAM_MANIFEST "${PROJECT_SOURCE_DIR}/app/res/program.manifest")
    set(_numbers "${IB_VERSION}")
    string(REPLACE "." "," _numbers "${_numbers}")
    set(IB_PROGRAM_NUMBERS "${_numbers},0")
    set(_script "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
    configure_file("${PROJECT_SOURCE_DIR}/app/res/program.rc.in" "${_script}" @ONLY)
    target_sources(${target} PRIVATE "${_script}")
    set_property(SOURCE "${_script}" APPEND PROPERTY OBJECT_DEPENDS "${IB_PROGRAM_ICON};${IB_PROGRAM_MANIFEST}")
    if(MSVC)
        target_link_options(${target} PRIVATE /MANIFEST:NO) # the resource script carries it
    endif()
endfunction()

# Standard protections of the MSVC linker for the programs of the package: control flow guard, shadow stack,
# import libraries only from System32, and the checksum in the header.
function(ib_windows_protections)
    if(NOT MSVC)
        return()
    endif()
    foreach(_target IN LISTS ARGN)
        target_compile_options(${_target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:/guard:cf>")
        get_target_property(_type ${_target} TYPE)
        if(_type STREQUAL "EXECUTABLE")
            target_link_options(${_target} PRIVATE /guard:cf /CETCOMPAT /DEPENDENTLOADFLAG:0x800 /RELEASE)
        endif()
    endforeach()
endfunction()
