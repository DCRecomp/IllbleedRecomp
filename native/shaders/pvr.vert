#version 450
// IB13: PowerVR2 triangles in screen space; w = 1/z gives the same
// perspective-correct interpolation as the software model.
layout(location = 0) in vec2 inPosition;
layout(location = 1) in float inZ;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inBase;
layout(location = 4) in vec4 inOffset;
layout(push_constant) uniform Draw { vec2 size; uint flags; float alphaRef; } draw;
layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 base;
layout(location = 2) out vec4 offsetColor;
layout(location = 3) noperspective out float z;
void main() {
    const float w = 1.0 / max(inZ, 1e-20);
    const vec2 ndc = inPosition / draw.size * 2.0 - 1.0;
    gl_Position = vec4(ndc * w, 0.5 * w, w);
    uv = inUV;
    base = inBase;
    offsetColor = inOffset;
    z = inZ;
}
