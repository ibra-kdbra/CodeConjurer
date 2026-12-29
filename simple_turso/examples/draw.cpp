// Uses the library: builds a small scene, asks it a question and writes its picture.
#include <cstdio>

#include "lanthorn/files.h"
#include "lanthorn/renderer.h"

int main() {
  using namespace lanthorn;
  try {
    Scene scene;
    const MeshId ball = scene.add_shape("ball", {"sphere"});
    scene.add_model("ball", {ball, {}, true, 0, 0.2F});
    const ObjectId camera = scene.add_camera("camera", {});
    scene.set_position(camera, {0, 0, -3});
    scene.set_view(camera);
    Light sun;
    sun.kind = Light::Kind::directional;
    scene.add_light("sun", sun);
    const auto hit = scene.nearest({{0, 0, -3}, {0, 0, 1}});
    if (hit) std::printf("the ray hits after %.2f units\n", static_cast<double>(hit->distance));

    const Headless context;
    Renderer renderer(&Headless::get_proc);
    write_file("ball.png", write_png(renderer.capture(scene, camera, 320, 180, {})));
  } catch (const Error& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
  }
}
