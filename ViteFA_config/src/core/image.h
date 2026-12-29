#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/model.h"

namespace vitefa {

// The file that agents publish and applications map. One image holds one revision and is complete before it gets its
// name; the next revision is a new file that takes over the name. So nobody has to wait for anybody: a reader keeps
// the old image as long as it wants, and an agent that dies leaves either the old or the new image. Only the few
// fields of the live part change afterwards; `superseded` tells readers of an old image to look for the new one.
struct ImageHeader {
  char magic[8];
  std::uint32_t format;
  std::uint32_t header_size;
  std::uint64_t file_size;
  std::uint64_t identity_sequence;  // 0: the environment does not exist
  std::uint64_t identity_random;
  std::uint64_t revision;
  std::uint64_t tag;
  std::uint64_t entry_offset;
  std::uint64_t text_offset;
  std::uint32_t count;
  std::uint32_t environment_length;
  char environment[128];
  std::uint32_t body_checksum;    // of everything after the header
  std::uint32_t header_checksum;  // of everything before this member

  // Live part. Accessed with the functions below only.
  std::uint32_t superseded;
  std::uint32_t wake;             // futex, counts the calls for attention
  std::int64_t contact;           // unix milliseconds of the last sign of life of a server, 0: never
  std::int64_t contact_boottime;  // the same moment on CLOCK_BOOTTIME, 0: before the last start of the machine
  std::uint32_t connected;
  std::uint32_t reserved[11];
};
static_assert(sizeof(ImageHeader) == 288);

struct ImageEntry {
  std::uint64_t name_offset;
  std::uint64_t value_offset;
  std::uint64_t revision;
  std::uint32_t name_length;
  std::uint32_t value_length;
  std::uint32_t type;
  std::uint32_t reserved;
};
static_assert(sizeof(ImageEntry) == 40);

inline std::uint32_t load(const std::uint32_t& place) { return __atomic_load_n(&place, __ATOMIC_ACQUIRE); }
inline std::int64_t load(const std::int64_t& place) { return __atomic_load_n(&place, __ATOMIC_ACQUIRE); }
inline void store(std::uint32_t& place, std::uint32_t value) { __atomic_store_n(&place, value, __ATOMIC_RELEASE); }
inline void store(std::int64_t& place, std::int64_t value) { __atomic_store_n(&place, value, __ATOMIC_RELEASE); }

struct ImageContact {
  std::int64_t contact = 0;
  std::int64_t contact_boottime = 0;
  bool connected = false;
};

std::string build_image(std::string_view environment, const Position& position, const SettingSet& settings, const ImageContact& contact);

// Reads an image that may come from anywhere: every offset and length is compared with the size before use.
class ImageView {
 public:
  struct Item {
    std::string_view name;
    std::string_view value;  // followed by a zero byte
    ValueType type = ValueType::string;
    std::uint64_t revision = 0;
  };
  enum class Lookup { found, missing, damaged };

  // Returns the problem, or an empty text. The memory must be aligned like a page and stay in place.
  std::string open(const void* data, std::size_t size);

  std::string_view environment() const { return {header_->environment, header_->environment_length}; }
  Position position() const;
  std::size_t count() const { return header_->count; }
  std::optional<Item> at(std::size_t index) const;  // empty: damaged
  Lookup find(std::string_view name, Item& item) const;
  const ImageHeader& header() const { return *header_; }
  bool body_intact() const;  // reads the whole image

 private:
  const char* data_ = nullptr;
  const ImageHeader* header_ = nullptr;
  const ImageEntry* entries_ = nullptr;
};

}  // namespace vitefa
