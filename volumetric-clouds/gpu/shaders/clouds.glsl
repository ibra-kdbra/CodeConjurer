// The density of the clouds and the way of the light to the sun.
uniform sampler3D shapeTexture;
uniform sampler3D detailTexture;

// The part of the ray in front of its start that lies in the volume; x > y if there is none.
vec2 cutVolume(vec3 from, vec3 direction) {
    // A tiny slope instead of 0 keeps all numbers finite.
    vec3 slope = mix(direction, vec3(1e-7), lessThan(abs(direction), vec3(1e-7)));
    vec3 a = (scene.low.xyz - from) / slope;
    vec3 b = (scene.high.xyz - from) / slope;
    vec3 enter = min(a, b);
    vec3 leave = max(a, b);
    return vec2(max(max(enter.x, enter.y), max(enter.z, 0.0)), min(min(leave.x, leave.y), leave.z));
}

float patternAt(sampler3D pattern, vec4 shift, vec4 weights, vec4 range, vec3 local) {
    float value = dot(textureLod(pattern, local * shift.w + shift.xyz, 0.0), weights);
    return clamp((value - range.x) / (range.y - range.x), 0.0, 1.0);
}

float extinctionAt(vec3 place) {
    float softness = scene.form.w;
    vec3 inside = (place - scene.low.xyz) / (scene.high.xyz - scene.low.xyz);
    vec2 sides = min(inside.xz, 1.0 - inside.xz);
    float border = ramp(0.0, softness, sides.x) * ramp(0.0, softness, sides.y) * ramp(0.0, softness, 1.0 - inside.y) * ramp(0.0, 0.4 * softness, inside.y);
    float taken = scene.form.x + (1.0 - border) + scene.form.y * inside.y * inside.y;
    if (border <= 0.0 || taken >= 1.0 || scene.shapeRange.z == 0.0 || scene.lobes.w <= 0.0) return 0.0;
    vec3 local = place - 0.5 * (scene.low.xyz + scene.high.xyz);
    float density = min(1.0, patternAt(shapeTexture, scene.shapeShift, scene.shapeWeights, scene.shapeRange, local) - taken);
    if (density <= 0.0) return 0.0;
    if (scene.form.z > 0.0 && scene.detailRange.z > 0.0 && density < 0.5)
        density -= scene.form.z * (1.0 - 2.0 * density) * patternAt(detailTexture, scene.detailShift, scene.detailWeights, scene.detailRange, local);
    return max(density, 0.0) * border * scene.lobes.w;
}

// The share of the sunlight behind this much cloud.
float sunShare(float depth) {
    float d = scene.sunColour.w * depth;
    return max(scene.low.w, mix(exp(-d), exp(-0.25 * d), scene.high.w));
}

// The sum of the density from a place inside the volume to its border, with growing steps.
float depthToSun(vec3 place, int steps) {
    float way = cutVolume(place, scene.toSun.xyz).y;
    float depth = 0.0;
    float before = 0.0;
    for (int i = 1; i <= steps; ++i) {
        float part = float(i) / float(steps);
        float here = way * part * part;
        depth += extinctionAt(place + scene.toSun.xyz * (0.5 * (before + here))) * (here - before);
        before = here;
    }
    return depth;
}
