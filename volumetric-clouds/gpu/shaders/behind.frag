// Ground, sky, sun and stars. The fourth number is the distance along the ray.
uniform sampler2D heights;
uniform sampler2D skyTable;
uniform int targetHeight;
out vec4 result;

uint scramble(uint v) {
    v ^= v >> 16;
    v *= 0x9E3779B1u;
    v ^= v >> 15;
    v *= 0x85EBCA77u;
    v ^= v >> 13;
    v *= 0xC2B2AE3Du;
    return v ^ (v >> 16);
}
uint scramble(uint a, uint b) { return scramble(a ^ (scramble(b) + 0x7F4A7C15u)); }
float fractionOf(uint v) { return float(v >> 8) / 16777216.0; }

// --- Sky ---

vec3 skyAt(vec3 direction) {
    // The table holds the upper half of the sky: the angle to the sun around the vertical, and the root of the elevation.
    float flatPart = length(direction.xz);
    vec2 toSun = scene.toSun.xz / max(length(scene.toSun.xz), 1e-6);
    float turn = flatPart > 1e-6 ? acos(clamp(dot(direction.xz / flatPart, toSun), -1.0, 1.0)) / PI : 0.0;
    float height = sqrt(asin(clamp(direction.y, 0.0, 1.0)) * 2.0 / PI);
    vec2 size = vec2(textureSize(skyTable, 0));
    vec3 light = textureLod(skyTable, (vec2(turn, height) * (size - 1.0) + 0.5) / size, 0.0).rgb;
    return light * scene.sunColour.rgb + vec3(0.6, 0.8, 1.2) * AIRGLOW;
}

float sunDisc(vec3 direction, float pixel) {
    float edge = max(0.1 * scene.right.w, 0.5 * pixel);
    return 1.0 - ramp(scene.right.w - edge, scene.right.w + edge, length(direction - scene.toSun.xyz));
}

const int STAR_CELLS = 48;
vec3 starLight(vec3 d, float pixel) {
    vec3 size = abs(d);
    int axis = size.x >= size.y && size.x >= size.z ? 0 : (size.y >= size.z ? 1 : 2);
    int second = (axis + 1) % 3;
    int third = (axis + 2) % 3;
    vec2 onFace = vec2(d[second], d[third]) / size[axis];
    ivec2 cell = clamp(ivec2((onFace * 0.5 + 0.5) * float(STAR_CELLS)), 0, STAR_CELLS - 1);
    uint face = uint(axis * 2 + (d[axis] < 0.0 ? 1 : 0));
    uint base = scramble(scramble(scramble(scramble(uint(scene.field.w), 0x57A5u), face), uint(cell.x)), uint(cell.y));
    if (fractionOf(scramble(base, 1u)) >= STAR_SHARE) return vec3(0.0);
    vec3 star = vec3(0.0);
    star[axis] = d[axis] < 0.0 ? -1.0 : 1.0;
    star[second] = (float(cell.x) + 0.25 + 0.5 * fractionOf(scramble(base, 2u))) / float(STAR_CELLS) * 2.0 - 1.0;
    star[third] = (float(cell.y) + 0.25 + 0.5 * fractionOf(scramble(base, 3u))) / float(STAR_CELLS) * 2.0 - 1.0;
    const float smallest = 0.0008;
    float radius = clamp(pixel, smallest, 0.004);
    float here = 1.0 - ramp(0.0, radius, length(d - normalize(star)));
    float brightness = 0.04 + pow(fractionOf(scramble(base, 4u)), 8.0);
    vec3 colour = mix(vec3(0.75, 0.85, 1.1), vec3(1.2, 0.95, 0.7), fractionOf(scramble(base, 5u)));
    return colour * brightness * here * mix(1.0, smallest * smallest / (radius * radius), 0.6);
}

// --- Ground ---

int gridIndex(int i, int count) {
    if (scene.field.z == 0) {
        i %= count;
        return i < 0 ? i + count : i;
    }
    i %= 2 * count;
    if (i < 0) i += 2 * count;
    return i < count ? i : 2 * count - 1 - i;
}

// Height and slopes of the smooth surface, in numbers of the grid.
vec3 fieldAt(vec2 place) {
    vec2 corner = floor(place);
    vec2 t = place - corner;
    vec2 weights[3] = vec2[3](0.5 * (1.0 - t) * (1.0 - t), 0.5 + t * (1.0 - t), 0.5 * t * t);
    vec2 slopes[3] = vec2[3](t - 1.0, 1.0 - 2.0 * t, t);
    vec3 sum = vec3(0.0);
    for (int b = 0; b < 3; ++b)
        for (int a = 0; a < 3; ++a) {
            float h = texelFetch(heights, ivec2(gridIndex(int(corner.x) + a - 1, scene.field.x), gridIndex(int(corner.y) + b - 1, scene.field.y)), 0).r;
            sum += h * vec3(weights[a].x * weights[b].y, slopes[a].x * weights[b].y, weights[a].x * slopes[b].y);
        }
    return sum;
}
vec2 onGrid(vec2 place) { return place / scene.ground.z + 0.5 * vec2(scene.field.xy); }
float heightAt(vec2 place) { return scene.ground.x + scene.ground.y * fieldAt(onGrid(place)).x; }

// The distance to the ground, or a negative number. No step is longer than the ground allows with its steepest slope.
float hitGround(vec3 d, float farthest) {
    vec3 from = scene.eye.xyz;
    float closing = max(1e-6, scene.ground.w * length(d.xz) - d.y);
    float t = 0.0;
    float above = from.y - heightAt(from.xz);
    if (above <= 0.0) return 0.0;
    for (int i = 0; t < farthest; ++i) {
        if (i == scene.counts.z) return t;
        if (d.y >= 0.0 && from.y + d.y * t > scene.ground.x + scene.ground.y) return -1.0;
        float before = t;
        float aboveBefore = above;
        t += max(above / closing, 0.0005 + 0.0015 * t);
        vec3 place = from + d * t;
        above = place.y - heightAt(place.xz);
        if (above <= 0.0) {
            float at = before + (t - before) * aboveBefore / (aboveBefore - above);
            return at < farthest ? at : -1.0;
        }
    }
    return -1.0;
}

vec3 groundColour(vec3 place, vec3 normal) {
    float high = scene.ground.y > 0.0 ? (place.y - scene.ground.x) / scene.ground.y : 0.0;
    float patches = fieldAt(place.xz * 9.0 / scene.ground.z).x;
    float steep = ramp(0.12, 0.45, 1.0 - normal.y + 0.1 * (patches - 0.5));
    vec3 grass = mix(vec3(0.055, 0.085, 0.022), vec3(0.13, 0.12, 0.045), clamp(high * 1.1 + patches - 0.6, 0.0, 1.0));
    vec3 rock = mix(vec3(0.12, 0.095, 0.07), vec3(0.24, 0.21, 0.18), patches);
    return mix(mix(grass, rock, steep), vec3(0.42, 0.41, 0.4), ramp(0.72, 0.95, high + 0.2 * (patches - 0.5)));
}

vec3 groundLight(vec3 d, float t) {
    vec3 place = scene.eye.xyz + d * t;
    vec2 slopes = fieldAt(onGrid(place.xz)).yz * scene.ground.y / scene.ground.z;
    vec3 normal = normalize(vec3(-slopes.x, 1.0, -slopes.y));
    float facing = max(0.0, dot(normal, scene.toSun.xyz));
    float shadow = 1.0;
    if (facing > 0.0 && scene.toSun.y > 0.0) {
        vec2 span = cutVolume(place, scene.toSun.xyz);
        if (span.x < span.y) shadow = sunShare(depthToSun(place + scene.toSun.xyz * (span.x + 1e-5), 2 * scene.counts.y));
    }
    vec3 light = scene.sunLight.rgb * (facing * shadow / PI) + scene.skyLight.rgb * (0.5 + 0.5 * normal.y);
    float part = t / scene.forward.w;
    float clear = exp(-0.5 * part * part) * ramp(0.0, 0.3, FARTHEST_GROUND - part);
    return mix(skyAt(vec3(d.x, min(d.y, 0.0), d.z)), groundColour(place, normal) * light, clear);
}

void main() {
    vec2 place = vec2(pixelHere(targetHeight)) + 0.5;
    vec3 d = rayThrough(place);
    float pixel = 2.0 * scene.eye.w / float(wholeSize.y);
    float t = hitGround(d, scene.forward.w * FARTHEST_GROUND);
    if (t >= 0.0) {
        result = vec4(groundLight(d, t), t);
        return;
    }
    vec3 light = skyAt(d);
    float above = ramp(-0.01, 0.0, d.y);
    if (above > 0.0) {
        light += scene.sunLight.rgb * (scene.skyLight.w * sunDisc(d, pixel) * above);
        if (scene.up.w > 0.0) light += starLight(d, pixel) * (scene.up.w * above);
    }
    result = vec4(light, NOTHING);
}
