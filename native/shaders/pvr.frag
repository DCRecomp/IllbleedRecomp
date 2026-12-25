#version 450
// IB13: texture/shading instruction, offset colour, table and vertex fog and
// the punch-through alpha test; blending is fixed function. With IB_SAMPLES (IB17.4) the shader runs once per
// sample, so the depth, the textures and the cut-out shapes are smoothed as well as the triangle edges.
#ifdef IB_SAMPLES
#define AT sample
#else
#define AT
#endif
layout(set = 0, binding = 0) uniform sampler2D tex;
layout(set = 0, binding = 1) uniform Frame {
    vec4 fogColorTable;
    vec4 fogColorVertex;
    float fogDensity;
    float pad0, pad1, pad2;
    uvec4 fogTable[32]; // 128 entries, two bytes each
} frame;
layout(push_constant) uniform Draw { vec2 size; uint flags; float alphaRef; } draw;
layout(location = 0) AT in vec2 uv;
layout(location = 1) AT in vec4 base;
layout(location = 2) AT in vec4 offsetColor;
layout(location = 3) noperspective AT in float z;
layout(location = 0) out vec4 color;

// flags: 0 textured, 1 offset, 2 use alpha, 3 ignore texture alpha, 4-5 shading,
// 6-7 fog, 8-10 list
bool flag(uint bit) { return (draw.flags & (1u << bit)) != 0u; }

float fogAlpha(float depth) {
    const float v = clamp(frame.fogDensity * depth, 1.0, 255.9999);
    const float e = floor(log2(v));
    const float m = v * 16.0 / exp2(e) - 16.0;
    const int index = clamp(int(floor(m) + e * 16.0), 0, 127);
    const float f = m - floor(m);
    const uint entry = frame.fogTable[index / 4][index % 4];
    return (float((entry >> 8) & 255u) * (1.0 - f) + float(entry & 255u) * f) / 255.0;
}

void main() {
    const uint shading = (draw.flags >> 4) & 3u, fog = (draw.flags >> 6) & 3u, list = (draw.flags >> 8) & 7u;
    vec4 b = base;
    if (!flag(2)) b.a = 1.0;
    if (fog == 3u) b = vec4(frame.fogColorTable.rgb, fogAlpha(z));
    vec4 o = b;
    if (flag(0)) {
        vec4 t = texture(tex, uv);
        if (flag(3)) t.a = 1.0;
        if (shading == 0u) o = t;
        else if (shading == 1u) o = vec4(t.rgb * b.rgb, t.a);
        else if (shading == 2u) o = vec4(t.rgb * t.a + b.rgb * (1.0 - t.a), b.a);
        else o = t * b;
        if (flag(1)) o.rgb += offsetColor.rgb;
    }
    o.rgb = min(o.rgb, vec3(1.0));
    if (fog == 0u) o.rgb = mix(o.rgb, frame.fogColorTable.rgb, fogAlpha(z));
    else if (fog == 1u && flag(1)) o.rgb = mix(o.rgb, frame.fogColorVertex.rgb, offsetColor.a);
    if (list == 4u && o.a * 255.0 < draw.alphaRef) discard;
    color = o;
    gl_FragDepth = z / (1.0 + z); // monotonic in 1/w: the comparisons of the model hold
}
