// The scene and what several passes need. The members follow each other in the same order as in gpu/renderer.cpp.
layout(std140) uniform Scene {
    vec4 eye;             // w: slope of the ray through the upper edge
    vec4 right;           // w: radius of the sun
    vec4 up;              // w: strength of the stars
    vec4 forward;         // w: distance at which the haze hides most
    vec4 toSun;           // w: exposure
    vec4 sunLight;        // w: 1 / gamma
    vec4 skyLight;        // w: brightness of the sun disc against the sunlight
    vec4 sunColour;       // w: absorption of the sunlight in the clouds
    vec4 cloudSky;        // light of the sky for the clouds; w: albedo
    vec4 low;             // corner of the volume; w: least share of the sunlight
    vec4 high;            // w: share of the scattered light
    vec4 lobes;           // forward, backward, share of backward, thickness
    vec4 form;            // threshold, roundness, erosion, softness
    vec4 shapeShift;      // w: scale
    vec4 shapeWeights;
    vec4 shapeRange;      // low, high; z: 1 if the texture is used
    vec4 detailShift;
    vec4 detailWeights;
    vec4 detailRange;
    vec4 ground;          // level, height, edge of a grid cell, steepest slope
    ivec4 field;          // columns, rows, 1 if it is mirrored; seed
    ivec4 counts;         // steps, steps to the sun, steps on the ground
} scene;

uniform ivec2 wholeSize;  // of the picture, of which the target may be a part
uniform ivec2 origin;     // the left upper pixel of the target in the picture

const float PI = 3.14159265358979;
const float NOTHING = 1e30;

// The pixel, counted from the left and from above.
ivec2 pixelHere(int targetHeight) { return origin + ivec2(int(gl_FragCoord.x), targetHeight - 1 - int(gl_FragCoord.y)); }

vec3 rayThrough(vec2 place) {
    vec2 slopes = vec2(2.0 * place.x - float(wholeSize.x), float(wholeSize.y) - 2.0 * place.y) / float(wholeSize.y) * scene.eye.w;
    return normalize(scene.forward.xyz + scene.right.xyz * slopes.x + scene.up.xyz * slopes.y);
}

float ramp(float from, float to, float v) {
    float t = clamp((v - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
