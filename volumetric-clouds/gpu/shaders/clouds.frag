// The light of the clouds and the share of the background that is seen through them.
uniform sampler2D behindTexture;
uniform float perPixel;   // pixels of the picture for one of this target, on each axis
uniform int targetHeight;
layout(location = 0) out vec4 result;
layout(location = 1) out float solid;

float henyeyGreenstein(float g, float cosine) {
    float root = sqrt(max(1e-7, 1.0 + g * g - 2.0 * g * cosine));
    return (1.0 - g * g) / (4.0 * PI * root * root * root);
}

// 64 different values in each square of 8 x 8 pixels, neighbours differ most.
float shiftAt(ivec2 pixel) {
    int a = pixel.x & 7;
    int b = (pixel.x ^ pixel.y) & 7;
    int value = 0;
    for (int bit = 0; bit < 3; ++bit) value = value * 4 + ((b >> bit & 1) * 2 + (a >> bit & 1));
    return (float(value) + 0.5) / 64.0;
}

void main() {
    ivec2 pixel = ivec2(int(gl_FragCoord.x), targetHeight - 1 - int(gl_FragCoord.y));
    vec2 inTarget = (vec2(pixel) + 0.5) * perPixel;
    ivec2 size = textureSize(behindTexture, 0);
    ivec2 behindPixel = min(ivec2(inTarget), size - 1);
    solid = texelFetch(behindTexture, ivec2(behindPixel.x, size.y - 1 - behindPixel.y), 0).a;
    result = vec4(0.0, 0.0, 0.0, 1.0);

    vec3 d = rayThrough(vec2(origin) + inTarget);
    vec2 span = cutVolume(scene.eye.xyz, d);
    span.y = min(span.y, solid);
    if (span.x >= span.y) return;
    float cosine = dot(d, scene.toSun.xyz);
    float phase = mix(henyeyGreenstein(scene.lobes.x, cosine), henyeyGreenstein(-scene.lobes.y, cosine), scene.lobes.z);
    float stepLength = (span.y - span.x) / float(scene.counts.x);
    float shift = shiftAt(origin + pixel);
    vec3 light = vec3(0.0);
    float seen = 1.0;
    for (int i = 0; i < scene.counts.x; ++i) {
        float extinction = 0.0;
        float middle = 0.0;  // of the cloud in this step
        for (int look = 0; look < LOOKS_PER_STEP; ++look) {
            float way = float(i) + (float(look) + shift) / float(LOOKS_PER_STEP);
            float here = extinctionAt(scene.eye.xyz + d * (span.x + way * stepLength));
            extinction += here;
            middle += here * way;
        }
        if (extinction <= 0.0) continue;
        vec3 place = scene.eye.xyz + d * (span.x + middle / extinction * stepLength);
        extinction /= float(LOOKS_PER_STEP);
        float sun = sunShare(depthToSun(place, scene.counts.y));
        float through = exp(-extinction * stepLength);
        light += (scene.sunLight.rgb * (phase * sun) + scene.cloudSky.rgb) * (scene.cloudSky.w * seen * (1.0 - through));
        seen *= through;
        if (seen < DARKEST) {
            seen = 0.0;
            break;
        }
    }
    result = vec4(light, seen);
}
