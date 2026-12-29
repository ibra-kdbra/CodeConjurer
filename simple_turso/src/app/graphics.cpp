// render and bench.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <thread>

#include "common.h"
#include "lanthorn/builtin.h"
#include "lanthorn/files.h"
#include "lanthorn/frame.h"
#ifdef LANTHORN_HAS_EGL
#include "lanthorn/renderer.h"
#endif

namespace lanthorn::app {
namespace {

using Clock = std::chrono::steady_clock;
double since(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

std::string scene_name(const Options& o) { return o.files.empty() ? "rooms" : o.files[0]; }

struct Times {
  std::vector<double> values;
  void print(const char* what) {
    if (values.empty()) return;
    std::sort(values.begin(), values.end());
    std::printf("%-28s median %9.3f ms   95 %% %9.3f ms   maximum %9.3f ms\n", what, values[values.size() / 2], values[values.size() * 95 / 100], values.back());
  }
};

// The camera flies forwards and turns slowly: the same for every run.
void fly(Scene& scene, const Placement& start, int frame) {
  const Quat turn = Quat::around({0, 1, 0}, static_cast<float>(frame) * 0.25F) * start.rotation;
  const Vec3 ahead = start.rotation * Vec3{0, 0, 1};
  scene.set_position(scene.view(), start.position + Vec3{ahead.x, 0, ahead.z} * (static_cast<float>(frame) * 0.05F));
  scene.set_rotation(scene.view(), turn);
}

int bench_core(const Options& o) {
  const int most = o.threads != 0 ? o.threads : std::max(1, static_cast<int>(std::thread::hardware_concurrency()));
  const int frames = o.frames != 0 ? o.frames : 100;
  std::printf("%s without OpenGL, %d frames after %d\n", scene_name(o).c_str(), frames, o.warmup);
  for (int threads = 1;; threads = std::min(threads * 2, most)) {
    Pool pool(threads);
    auto start = Clock::now();
    Scene scene = open_scene(scene_name(o), o, false);
    scene.use(&pool);
    scene.settle();
    std::printf("threads %d: building the scene %.1f ms\n", threads, since(start));
    const Placement view = scene.view() ? scene.placement(scene.view()) : Placement{};
    ShadowCache cache;
    Times update, plan, total;
    ViewSettings settings;
    if (o.size) settings.width = o.size->first, settings.height = o.size->second;
    settings.shadows = o.shadows;
    for (int i = -o.warmup; i < frames; ++i) {
      if (scene.view()) fly(scene, view, i + o.warmup);
      start = Clock::now();
      scene.advance(1.0 / 60);
      scene.settle();
      const double updated = since(start);
      plan_frame(scene, scene.view(), settings, &cache, &pool);
      if (i < 0) continue;
      const double all = since(start);
      update.values.push_back(updated);
      plan.values.push_back(all - updated);
      total.values.push_back(all);
    }
    update.print("  movement, poses and tree");
    plan.print("  visible objects and lights");
    total.print("  frame");
    if (threads >= most) break;
  }
  return 0;
}

#ifdef LANTHORN_HAS_EGL
std::unique_ptr<Headless> headless() {
  try {
    return std::make_unique<Headless>();
  } catch (const Error& error) {
    throw DisplayError(error.what());
  }
}
std::unique_ptr<Renderer> renderer(const Options& o) {
  try {
    return std::make_unique<Renderer>(&Headless::get_proc, o.gl_check, reporter(o));
  } catch (const Error& error) {
    throw DisplayError(error.what());
  }
}
RenderOptions render_options(const Options& o) { return {o.shadows, o.ssao, o.occlusion, false, false, {}}; }
#endif

}  // namespace

int run_render(const Options& o) {
#ifndef LANTHORN_HAS_EGL
  (void)o;
  throw DisplayError("this program was built without EGL (libegl-dev), so it cannot draw without a screen");
#else
  Pool pool(o.threads);
  // The scene is read first: a damaged file is reported even without any graphics.
  Scene scene = open_scene(scene_name(o), o, false);
  scene.use(&pool);
  const auto context = headless();
  const auto draw = renderer(o);
  if (o.verbose > 1) std::cerr << "lanthorn: " << draw->description() << "\n";
  const int width = o.size ? o.size->first : 1280, height = o.size ? o.size->second : 720;
  const int frames = std::max(o.frames, 1);
  StatsFile stats_file(o.stats);
  const std::size_t dot = o.output.rfind('.');
  const bool has_extension = dot != std::string::npos && o.output.find('/', dot) == std::string::npos;
  const std::string stem = has_extension ? o.output.substr(0, dot) : o.output;
  const std::string extension = has_extension ? o.output.substr(dot) : "";
  for (int i = 0; i < frames; ++i) {
    FrameStats stats;
    const auto start = Clock::now();
    const Picture picture = draw->capture(scene, scene.view(), width, height, render_options(o), &stats, &pool);
    stats_file.add(i + 1, since(start), stats);
    std::string path = o.output;
    if (frames > 1) {
      char number[16];
      std::snprintf(number, sizeof number, "-%04d", i + 1);
      path = stem + number + extension;
    }
    write_file(path, write_png(picture));
    scene.advance(1.0 / o.fps);
  }
  stats_file.close();
  return 0;
#endif
}

int run_bench(const Options& o) {
  if (o.core) return bench_core(o);
#ifndef LANTHORN_HAS_EGL
  throw DisplayError("this program was built without EGL (libegl-dev); 'bench --core' works without it");
#else
  Pool pool(o.threads);
  Scene scene = open_scene(scene_name(o), o, false);
  scene.use(&pool);
  const auto context = headless();
  const auto draw = renderer(o);
  const std::string driver = draw->description();
  std::printf("%s\n", driver.c_str());
  if (driver.find("llvmpipe") != std::string::npos || driver.find("softpipe") != std::string::npos) {
    std::printf("Drawing is done in software: these figures describe the processor.\n");
  }
  const int width = o.size ? o.size->first : 1280, height = o.size ? o.size->second : 720;
  const int frames = o.frames != 0 ? o.frames : 300;
  std::printf("%s, %d x %d, %d threads, %d frames after %d\n", scene_name(o).c_str(), width, height, pool.threads(), frames, o.warmup);
  const Placement view = scene.view() ? scene.placement(scene.view()) : Placement{};
  StatsFile stats_file(o.stats);
  Times total, collect, sort, shadows, picture;
  FrameStats stats;
  for (int i = -o.warmup; i < frames; ++i) {
    if (scene.view()) fly(scene, view, i + o.warmup);
    const auto start = Clock::now();
    scene.advance(1.0 / 60);
    draw->capture(scene, scene.view(), width, height, render_options(o), &stats, &pool);
    if (i < 0) continue;
    const double ms = since(start);
    stats_file.add(i + 1, ms, stats);
    total.values.push_back(ms);
    collect.values.push_back(stats.collect_ms);
    sort.values.push_back(stats.sort_ms);
    shadows.values.push_back(stats.shadow_ms);
    picture.values.push_back(stats.picture_ms);
  }
  total.print("frame, with reading back");
  collect.print("  collecting");
  sort.print("  sorting and buffers");
  shadows.print("  shadow maps");
  picture.print("  picture");
  std::printf("last frame: %zu of %zu objects seen, %zu hidden, %zu draw calls, %zu triangles, %zu lights, %zu shadow maps drawn, %zu kept\n", stats.seen, stats.objects,
              stats.occluded, stats.draw_calls, stats.triangles, stats.lights, stats.maps_drawn, stats.maps_kept);
  stats_file.close();
  return 0;
#endif
}

}  // namespace lanthorn::app
