// What the commands share.
#pragma once

#include <cstdio>
#include <memory>
#include <string>

#include "lanthorn/pool.h"
#include "lanthorn/scene.h"
#include "options.h"

namespace lanthorn::app {

// No display or no OpenGL; status 1.
class DisplayError : public Error {
 public:
  using Error::Error;
};

Report reporter(const Options& options);
// The scene of the options, with its time and camera set. `replace_missing` shows a replacement instead of stopping.
Scene open_scene(const std::string& name, const Options& options, bool replace_missing);
// Rows of the CSV file of --stats.
class StatsFile {
 public:
  explicit StatsFile(const std::string& path);
  template <typename Stats>
  void add(long frame, double total_ms, const Stats& s) {
    if (!path_.empty()) row(frame, total_ms, s.collect_ms, s.sort_ms, s.shadow_ms, s.picture_ms, {s.seen, s.draw_calls, s.triangles, s.lights, s.maps_drawn, s.maps_kept, s.dropped_lights});
  }
  void close();  // writes the file; throws FileError

 private:
  void row(long frame, double total, double collect, double sort, double shadow, double picture, std::initializer_list<std::size_t> counts);
  std::string path_;
  std::string text_;
};

int run_files(const Options& options);  // check, info, convert
int run_render(const Options& options);
int run_bench(const Options& options);
int run_view(const Options& options);

}  // namespace lanthorn::app
