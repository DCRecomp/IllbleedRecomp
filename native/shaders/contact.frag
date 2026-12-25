#version 450
// IB17.4, contact shadow: how much of the space near a surface is taken by what stands on it or beside it, from
// the depth of the opaque drawings. Output: light that stays (1 = all) and 1/w, for the blur of the next step.
#ifdef IB_SAMPLES
layout(set = 0, binding = 0) uniform sampler2DMS depthMap; // the first sample is enough
#else
layout(set = 0, binding = 0) uniform sampler2D depthMap;
#endif
layout(push_constant) uniform Contact { vec2 size; float focal; float radius; float strength; float unused; } contact;
layout(location = 0) out vec2 result;

const int kSteps = 16;

float nearness(ivec2 p) {
    const float d = texelFetch(depthMap, clamp(p, ivec2(0), ivec2(contact.size) - 1), 0).r;
    return d / max(1.0 - d, 1e-7);
}
vec3 position(ivec2 p) {
    const float w = 1.0 / max(nearness(p), 1e-7);
    return vec3((vec2(p) + 0.5 - contact.size * 0.5) / contact.focal * w, w);
}
vec3 slope(vec3 before, vec3 here, vec3 after) { // the side that belongs to the same surface
    const vec3 a = here - before, b = after - here;
    return abs(a.z) < abs(b.z) ? a : b;
}

void main() {
    const ivec2 p = ivec2(gl_FragCoord.xy);
    const float n = nearness(p);
    result = vec2(1.0, n);
    const float reach = min(contact.focal * contact.radius * n, contact.size.y * 0.25);
    if (reach < 1.5) return; // too far away to show
    const vec3 left = position(p - ivec2(1, 0)), right = position(p + ivec2(1, 0));
    const vec3 up = position(p - ivec2(0, 1)), down = position(p + ivec2(0, 1)), here = position(p);
    const vec3 dx = slope(left, here, right), dy = slope(up, here, down);
    // The display and the 2D screens are flat pictures: no shadow on them, including at their borders.
    if (abs(dx.z) <= here.z * 1e-5 && abs(dy.z) <= here.z * 1e-5) return;
    const vec3 across = cross(dx, dy);
    if (dot(across, across) == 0.0) return;
    vec3 normal = normalize(across);
    if (dot(normal, here) > 0.0) normal = -normal; // towards the camera
    // The pattern turns from pixel to pixel in blocks of 4x4, which the next step averages.
    const float turn = float((p.x & 3) * 4 + (p.y & 3)) * (6.2831853 / 16.0);
    float taken = 0.0;
    for (int i = 0; i < kSteps; ++i) {
        const float angle = float(i) * 2.3999632 + turn;
        const float far = reach * sqrt((float(i) + 0.5) / float(kSteps));
        const vec3 v = position(p + ivec2(round(vec2(cos(angle), sin(angle)) * max(far, 1.0)))) - here;
        const float d2 = dot(v, v), r2 = contact.radius * contact.radius;
        if (d2 >= r2 || d2 == 0.0) continue; // another object, far behind or in front
        taken += max(dot(normal, v) * inversesqrt(d2) - 0.15, 0.0) * (1.0 - d2 / r2);
    }
    result.x = clamp(1.0 - contact.strength * 2.0 * taken / float(kSteps), 0.0, 1.0);
}
