#version 450
// IB17.4: averages the contact shadow over the 4x4 points around the pixel that are of the same surface, by the full
// depth, and darkens the picture with it (the blending multiplies). The shadow may have fewer points than the picture:
// the depth keeps its edges in place. The fog covers the shadow as it covers the surface.
layout(set = 0, binding = 0) uniform sampler2D shade;
layout(set = 0, binding = 1) uniform Frame {
    vec4 fogColorTable;
    vec4 fogColorVertex;
    float fogDensity;
    float pad0, pad1, pad2;
    uvec4 fogTable[32];
} frame;
#ifdef IB_SAMPLES
layout(set = 0, binding = 2) uniform sampler2DMS depthMap; // the first sample is enough
#else
layout(set = 0, binding = 2) uniform sampler2D depthMap;
#endif
layout(push_constant) uniform Contact { vec2 size; float focal; float radius; float strength; float fog; int spacing; } contact;
layout(location = 0) out vec4 color;

float fogAlpha(float depth) { // the same as in pvr.frag
    const float v = clamp(frame.fogDensity * depth, 1.0, 255.9999);
    const float e = floor(log2(v));
    const float m = v * 16.0 / exp2(e) - 16.0;
    const int index = clamp(int(floor(m) + e * 16.0), 0, 127);
    const float f = m - floor(m);
    const uint entry = frame.fogTable[index / 4][index % 4];
    return (float((entry >> 8) & 255u) * (1.0 - f) + float(entry & 255u) * f) / 255.0;
}

void main() {
    const ivec2 p = ivec2(gl_FragCoord.xy);
    const float d = texelFetch(depthMap, p, 0).r;
    const float n = d / max(1.0 - d, 1e-7);
    if (contact.focal * contact.radius * n < 1.4) discard; // no point of this surface had a shadow (contact.frag)
    const ivec2 from = (p + contact.spacing - 1) / contact.spacing - 2, last = textureSize(shade, 0) - 1;
    float sum = 0.0, weight = 0.0;
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
            const vec2 s = texelFetch(shade, clamp(from + ivec2(x, y), ivec2(0), last), 0).xy;
            if (abs(s.y - n) > n * 0.05) continue;
            sum += s.x;
            weight += 1.0;
        }
    float light = weight > 0.0 ? sum / weight : 1.0;
    if (contact.fog > 0.0) light = mix(light, 1.0, clamp(fogAlpha(n), 0.0, 1.0));
    if (light > 1.0 - 0.5 / 256.0) discard; // it would change no colour, and most of the picture is like this
    color = vec4(vec3(light), 1.0);
}
