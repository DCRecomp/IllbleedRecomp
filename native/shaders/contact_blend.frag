#version 450
// IB17.4: averages the contact shadow over 4x4 pixels of the same surface and darkens the picture with it (the
// blending multiplies). The fog covers the shadow as it covers the surface.
layout(set = 0, binding = 0) uniform sampler2D shade;
layout(set = 0, binding = 1) uniform Frame {
    vec4 fogColorTable;
    vec4 fogColorVertex;
    float fogDensity;
    float pad0, pad1, pad2;
    uvec4 fogTable[32];
} frame;
layout(push_constant) uniform Contact { vec2 size; float focal; float radius; float strength; float fog; } contact;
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
    const float n = texelFetch(shade, p, 0).y;
    float sum = 0.0, weight = 0.0;
    for (int y = -2; y < 2; ++y)
        for (int x = -2; x < 2; ++x) {
            const vec2 s = texelFetch(shade, clamp(p + ivec2(x, y), ivec2(0), ivec2(contact.size) - 1), 0).xy;
            if (abs(s.y - n) > n * 0.05) continue;
            sum += s.x;
            weight += 1.0;
        }
    float light = weight > 0.0 ? sum / weight : 1.0;
    if (contact.fog > 0.0) light = mix(light, 1.0, clamp(fogAlpha(n), 0.0, 1.0));
    color = vec4(vec3(light), 1.0);
}
