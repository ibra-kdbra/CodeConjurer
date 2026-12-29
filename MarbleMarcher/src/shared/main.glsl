// The part of the fragment shader that only the graphics card needs.
in vec2 place;
out vec4 result;

void main() {
    result = vec4(pictureAt(place.x, place.y), 1.0);
}
