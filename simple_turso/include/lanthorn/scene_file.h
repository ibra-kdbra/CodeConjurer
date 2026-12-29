// Scenes in files: JSON text, or a binary form with the same content.
#pragma once

#include <string>
#include <vector>

#include "lanthorn/scene.h"

namespace lanthorn {

struct LoadOptions {
  std::vector<std::string> data;  // more folders that are searched for files, after the one of the scene
  Report report;                  // receives the warnings
  // A missing or damaged model or picture becomes a small box or a chequered surface and one warning, instead of an error.
  bool replace_missing = false;
};

// Reads a scene in either form. Throws FileError; nothing exists then.
Scene load_scene(const std::string& path, const LoadOptions& options = {});
// The same from memory. Files are looked for in `folder`.
Scene parse_scene(const std::string& content, const std::string& name, const std::string& folder, const LoadOptions& options = {});

std::string scene_to_json(const Scene& scene);
std::string scene_to_binary(const Scene& scene);
// Binary if the path ends with ".bin", else JSON. The old file stays until the new one is complete.
void save_scene(const Scene& scene, const std::string& path);

}  // namespace lanthorn
