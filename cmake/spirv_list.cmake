# The SPIR-V modules of the Vulkan renderer: header name | array | GLSL file | definition.
set(IB_SPIRV
    "pvr_vert|kPvrVert|pvr.vert|"
    "pvr_frag|kPvrFrag|pvr.frag|"
    "pvr_samples_frag|kPvrSamplesFrag|pvr.frag|IB_SAMPLES"
    "screen_vert|kScreenVert|screen.vert|"
    "contact_frag|kContactFrag|contact.frag|"
    "contact_samples_frag|kContactSamplesFrag|contact.frag|IB_SAMPLES"
    "contact_blend_frag|kContactBlendFrag|contact_blend.frag|")

# Splits an entry into _name, _array, _file and _flags (for glslc).
macro(ib_spirv_entry entry)
    string(REPLACE "|" ";" _parts "${entry}")
    list(GET _parts 0 _name)
    list(GET _parts 1 _array)
    list(GET _parts 2 _file)
    list(GET _parts 3 _define)
    set(_flags)
    if(_define)
        set(_flags "-D${_define}")
    endif()
endmacro()
