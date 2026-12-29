// Puts the clouds in front of the background. If they were calculated with fewer pixels, only those neighbours count that
// have about the same distance to the ground, so that the outline of the hills stays sharp.
uniform sampler2D behindTexture;
uniform sampler2D cloudTexture;
uniform sampler2D solidTexture;
uniform float perPixel;
uniform int targetHeight;
uniform bool develop;  // exposure, soft shoulder and gamma for the screen
out vec4 result;

vec4 cloudsHere(ivec2 pixel, float distanceHere) {
    ivec2 size = textureSize(cloudTexture, 0);
    if (perPixel == 1.0) return texelFetch(cloudTexture, ivec2(pixel.x, size.y - 1 - pixel.y), 0);
    vec2 place = (vec2(pixel) + 0.5) / perPixel - 0.5;
    ivec2 corner = ivec2(floor(place));
    vec2 t = place - vec2(corner);
    vec4 sum = vec4(0.0);
    float weights = 0.0;
    for (int i = 0; i < 4; ++i) {
        ivec2 step = ivec2(i & 1, i >> 1);
        ivec2 at = clamp(corner + step, ivec2(0), size - 1);
        at.y = size.y - 1 - at.y;
        vec2 near = mix(1.0 - t, t, vec2(step));
        float other = texelFetch(solidTexture, at, 0).r;
        // Far things may differ more; beyond the ground everything is the same.
        float difference = abs(min(other, 1e3) - min(distanceHere, 1e3)) / min(min(other, distanceHere), 1e3);
        float weight = (near.x * near.y + 1e-3) / (1e-3 + difference * difference * 100.0);
        sum += weight * texelFetch(cloudTexture, at, 0);
        weights += weight;
    }
    return sum / weights;
}

void main() {
    ivec2 pixel = ivec2(int(gl_FragCoord.x), targetHeight - 1 - int(gl_FragCoord.y));
    ivec2 size = textureSize(behindTexture, 0);
    vec4 back = texelFetch(behindTexture, ivec2(pixel.x, size.y - 1 - pixel.y), 0);
    vec4 clouds = cloudsHere(pixel, back.a);
    vec3 light = back.rgb * clouds.a + clouds.rgb;
    if (develop) light = pow(1.0 - exp(-scene.toSun.w * light), vec3(scene.sunLight.w));
    result = vec4(light, 1.0);
}
