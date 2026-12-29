#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <new>

#include "common.h"
#include "lanthorn/builtin.h"
#include "lanthorn/files.h"
#include "lanthorn/scene_file.h"

namespace lanthorn::app {

Report reporter(const Options& options) {
  const bool quiet = options.verbose == 0;
  return [quiet](const std::string& text) {
    if (!quiet) std::cerr << "lanthorn: warning: " << text << "\n";
  };
}

Scene open_scene(const std::string& name, const Options& options, bool replace_missing) {
  const auto& kinds = builtin_kinds();
  Scene scene = std::find(kinds.begin(), kinds.end(), name) != kinds.end() ? make_builtin(name, options.count, options.seed, reporter(options))
                                                                            : load_scene(name, {options.data, reporter(options), replace_missing});
  scene.advance(options.time);
  if (options.camera || options.fov) {
    ObjectId view = scene.view();
    if (!view) {
      view = scene.add_camera("camera", {});
      scene.set_view(view);
    }
    if (options.camera) {
      const auto& c = *options.camera;
      scene.set_parent(view, {});
      scene.set_position(view, {c[0], c[1], c[2]});
      scene.set_rotation(view, Quat::angles(c[3], c[4]));
    }
    if (options.fov) {
      Camera camera = scene.camera(view);
      camera.fov = *options.fov;
      scene.set_camera(view, camera);
    }
  }
  return scene;
}

StatsFile::StatsFile(const std::string& path) : path_(path), text_("frame,total_ms,collect_ms,sort_ms,shadow_ms,picture_ms,objects,draw_calls,triangles,lights,maps_drawn,maps_kept,dropped_lights\n") {}

void StatsFile::row(long frame, double total, double collect, double sort, double shadow, double picture, std::initializer_list<std::size_t> counts) {
  char line[200];
  std::snprintf(line, sizeof line, "%ld,%.3f,%.3f,%.3f,%.3f,%.3f", frame, total, collect, sort, shadow, picture);
  text_ += line;
  for (const std::size_t count : counts) text_ += "," + std::to_string(count);
  text_ += "\n";
}

void StatsFile::close() {
  if (path_ == "-") {
    std::cout << text_;
  } else if (!path_.empty()) {
    write_file(path_, text_);
  }
  path_.clear();
}

}  // namespace lanthorn::app

int main(int argc, char** argv) {
  using namespace lanthorn;
  using namespace lanthorn::app;
  // A closed pipe or a file that grew too large must give a message, not a signal.
  std::signal(SIGPIPE, SIG_IGN);
  std::signal(SIGXFSZ, SIG_IGN);
  int status = 0;
  try {
    const Options options = parse_options({argv + 1, argv + argc});
    if (options.version) {
      std::cout << "lanthorn " << LANTHORN_VERSION << "\n";
    } else if (options.help || options.command == "help") {
      std::cout << help_text(options.command == "help" ? (options.files.empty() ? "" : options.files[0]) : (argc > 2 || options.command != "view" ? options.command : ""));
    } else if (options.command == "render") {
      status = run_render(options);
    } else if (options.command == "bench") {
      status = run_bench(options);
    } else if (options.command == "view") {
      status = run_view(options);
    } else {
      status = run_files(options);
    }
  } catch (const UsageError& error) {
    std::cerr << "lanthorn: " << error.what() << "\n";
    return 2;
  } catch (const DisplayError& error) {
    std::cerr << "lanthorn: " << error.what() << "\n";
    return 1;
  } catch (const FileError& error) {
    std::cerr << "lanthorn: " << error.what() << "\n";
    return 3;
  } catch (const std::bad_alloc&) {
    std::cerr << "lanthorn: not enough memory\n";
    return 3;
  } catch (const std::exception& error) {
    std::cerr << "lanthorn: " << error.what() << "\n";
    return 1;
  }
  std::cout.flush();
  if (!std::cout) {
    std::cerr << "lanthorn: the output cannot be written\n";
    return 3;
  }
  return status;
}
