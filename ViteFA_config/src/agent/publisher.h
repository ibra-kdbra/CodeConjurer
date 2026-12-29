#pragma once

#include <string>

#include "core/image.h"
#include "system/clock.h"
#include "system/file.h"

namespace vitefa {

// The writing side of the shared memory file. Every state is a complete new file that takes over the name, so
// readers never see anything unfinished and an agent can be killed at any moment.
class Publisher {
 public:
  // Takes over the file of an earlier agent if there is one. Throws Error if the place can not be used or belongs to
  // another agent.
  Publisher(std::string path, std::uint32_t mode, const std::string& group, Clock& clock);
  ~Publisher();
  Publisher(const Publisher&) = delete;
  Publisher& operator=(const Publisher&) = delete;

  // The state that an earlier agent left behind, if it is intact and belongs to this environment.
  bool restore(std::string_view environment, Position& position, SettingSet& settings) const;

  void publish(const std::string& image);  // throws StorageError and keeps the old state
  ImageContact contact() const;
  void set_contact();              // a server gave a sign of life just now
  void set_connected(bool connected);

 private:
  ImageHeader* map(const Fd& file, std::size_t size) const;

  std::string path_;
  FileOptions options_;
  Clock& clock_;
  Fd lock_;  // on a file of its own, because the published one is another one after each change
  ImageHeader* live_ = nullptr;  // the current file, writable
  std::size_t mapped_ = 0;
};

// Opens a file that a vitefa agent of this user has written, or returns an empty Fd if there is none. Throws Error if
// something else is in this place, because that must be neither trusted nor replaced.
Fd open_own_file(const std::string& path);

// Reads an image from a file of the disk or the shared memory. False if it is missing, damaged or of another environment.
bool read_image(const std::string& path, std::string_view environment, Position& position, SettingSet& settings, ImageContact& contact);

}  // namespace vitefa
