// Calculates the distance function for points from a texture. Used by the tests to compare the graphics card with the
// simulation.
uniform sampler2D points;
out vec4 result;

void main() {
    vec4 p = texelFetch(points, ivec2(gl_FragCoord.xy), 0);
    result = vec4(landscapeDistance(p.xyz), 0.0, 0.0, 1.0);
}
