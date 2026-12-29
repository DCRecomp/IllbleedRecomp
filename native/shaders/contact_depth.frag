#version 450
// Contact shadow, first step: a small copy of the depth, as 1/w, with one pixel of each `spacing` of the picture in
// each direction. The next step reads it many times, which is slow on the depth of a large smoothed picture.
#ifdef IB_SAMPLES
layout(set = 0, binding = 0) uniform sampler2DMS depthMap; // the first sample is enough
#else
layout(set = 0, binding = 0) uniform sampler2D depthMap;
#endif
layout(push_constant) uniform Contact { vec2 size; float focal; float radius; float strength; float fog; int spacing; } contact;
layout(location = 0) out float nearness;

void main() {
    const float d = texelFetch(depthMap, ivec2(gl_FragCoord.xy) * contact.spacing, 0).r;
    nearness = d / max(1.0 - d, 1e-7);
}
