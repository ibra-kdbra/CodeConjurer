// check, info and convert.
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <sys/stat.h>

#include "common.h"
#include "lanthorn/files.h"
#include "lanthorn/scene_file.h"

namespace lanthorn::app {
namespace {

enum class Kind { picture, model, animation, scene };

bool ends_with(const std::string& text, const std::string& end) { return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0; }

Kind kind_of(const std::string& path, const std::string& content) {
  const std::string mark = content.substr(0, 4);
  if (mark == "\x89PNG" || mark == "DDS " || mark == "\xABKTX") return Kind::picture;
  if (ends_with(path, ".png") || ends_with(path, ".dds") || ends_with(path, ".ktx")) return Kind::picture;
  if (mark == "UMDL" || ends_with(path, ".obj") || ends_with(path, ".mdl")) return Kind::model;
  if (mark == "UANI" || ends_with(path, ".ani")) return Kind::animation;
  if (mark == "LNTB" || ends_with(path, ".json") || ends_with(path, ".bin")) return Kind::scene;
  throw FileError(path + ": not a file of a known kind");
}

ModelFile model_of(const std::string& path, const std::string& content, const Options& options) {
  const std::string folder = folder_of(path);
  Finder finder;
  finder.add(folder);
  for (const std::string& data : options.data) finder.add(data);
  std::string missing;
  const ModelFile model = read_model(
      content, path,
      [&](const std::string& part) {
        const std::string found = finder.find(part);
        if (found.empty()) missing = part;
        if (found.empty()) throw FileError(part + ": the file is missing");
        return read_file(found);
      },
      reporter(options));
  if (!missing.empty()) throw FileError(path + ": the file '" + missing + "' is missing");
  return model;
}

// Reads the file completely and prints what it holds if `out` is set.
void read(const std::string& path, const Options& options, std::ostream* out) {
  const std::string content = read_file(path);
  switch (kind_of(path, content)) {
    case Kind::picture: {
      const Picture p = read_picture(content, path);
      if (out != nullptr) *out << "picture " << p.width() << " x " << p.height() << ", " << name_of(p.format) << ", " << p.levels.size() << " level(s)\n";
      break;
    }
    case Kind::model: {
      const ModelFile m = model_of(path, content, options);
      if (out != nullptr) {
        *out << "model: " << m.mesh.vertices.size() << " vertices, " << m.mesh.triangles(0) << " triangles, " << m.mesh.details.size() << " level(s) of detail, "
             << m.mesh.bones.size() << " bones, " << m.mesh.materials.size() << " material(s)\n";
      }
      break;
    }
    case Kind::animation: {
      for (const Animation& a : read_animations(content, path, [](const std::string&) { return std::string(); })) {
        if (out != nullptr) *out << "animation '" << a.name << "': " << a.length << " s, " << a.tracks.size() << " track(s)\n";
      }
      break;
    }
    case Kind::scene: {
      const Scene scene = parse_scene(content, path, folder_of(path), {options.data, reporter(options), false});
      if (out == nullptr) break;
      std::size_t types[4] = {};
      std::size_t vertices = 0, triangles = 0;
      for (const ObjectId id : scene.all()) {
        ++types[static_cast<int>(scene.type(id))];
        if (scene.type(id) != ObjectType::model) continue;
        const Mesh& mesh = *scene.mesh(scene.model(id).mesh).mesh;
        vertices += mesh.vertices.size();
        triangles += mesh.triangles(0);
      }
      *out << "scene: " << scene.size() << " objects (" << types[0] << " groups, " << types[1] << " models, " << types[2] << " lights, " << types[3] << " cameras)\n"
           << scene.meshes().size() << " meshes, " << scene.materials().size() << " materials, " << scene.animations().size() << " animations\n"
           << vertices << " vertices and " << triangles << " triangles in all models\n";
      break;
    }
  }
}

bool exists(const std::string& path) {
  struct stat info {};
  return stat(path.c_str(), &info) == 0;
}

}  // namespace

int run_files(const Options& options) {
  if (options.command == "info") {
    read(options.files[0], options, &std::cout);
    return 0;
  }
  if (options.command == "check") {
    int status = 0;
    for (const std::string& file : options.files) {
      try {
        read(file, options, nullptr);
        std::cout << file << ": ok\n";
      } catch (const Error& error) {
        std::cerr << "lanthorn: " << error.what() << "\n";
        status = 3;
      }
    }
    return status;
  }
  const std::string& in = options.files[0];
  const std::string& out = options.files[1];
  const std::string content = read_file(in);
  const Kind kind = kind_of(in, content);
  if (kind == Kind::scene && (ends_with(out, ".json") || ends_with(out, ".bin"))) {
    save_scene(parse_scene(content, in, folder_of(in), {options.data, reporter(options), false}), out);
  } else if (kind == Kind::picture && ends_with(out, ".png")) {
    write_file(out, write_png(read_picture(content, in)));
  } else if (kind == Kind::model && ends_with(out, ".obj")) {
    const ModelFile model = model_of(in, content, options);
    const std::string library = out.substr(0, out.size() - 4) + ".mtl";
    if (exists(library)) throw FileError(library + ": exists already and was not named; remove it first");
    write_file(library, write_mtl(model));
    try {
      write_file(out, write_obj(model, library.substr(library.find_last_of('/') + 1)));
    } catch (const FileError&) {
      std::remove(library.c_str());  // half of a model helps nobody; it did not exist before
      throw;
    }
  } else {
    throw UsageError("convert: a scene becomes .json or .bin, a model .obj, a picture .png");
  }
  return 0;
}

}  // namespace lanthorn::app
