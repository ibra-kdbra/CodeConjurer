#include "core/image.h"

#include <cstddef>
#include <cstring>

#include "core/bytes.h"
#include "core/limits.h"

namespace vitefa {
namespace {

constexpr char kMagic[8] = {'V', 'F', 'A', 'i', 'm', 'a', 'g', 'e'};
constexpr std::uint32_t kFormat = 1;

std::uint32_t header_checksum(const ImageHeader& header) {
  return crc32({reinterpret_cast<const char*>(&header), offsetof(ImageHeader, header_checksum)});
}

}  // namespace

std::string build_image(std::string_view environment, const Position& position, const SettingSet& settings, const ImageContact& contact) {
  ImageHeader header;
  std::memset(&header, 0, sizeof header);
  std::memcpy(header.magic, kMagic, sizeof kMagic);
  header.format = kFormat;
  header.header_size = sizeof(ImageHeader);
  header.identity_sequence = position.identity.sequence;
  header.identity_random = position.identity.random;
  header.revision = position.revision;
  header.tag = position.tag;
  header.entry_offset = sizeof(ImageHeader);
  header.count = static_cast<std::uint32_t>(settings.size());
  header.text_offset = header.entry_offset + settings.size() * sizeof(ImageEntry);
  header.environment_length = static_cast<std::uint32_t>(environment.size());
  std::memcpy(header.environment, environment.data(), environment.size());
  header.contact = contact.contact;
  header.contact_boottime = contact.contact_boottime;
  header.connected = contact.connected ? 1 : 0;

  std::uint64_t size = header.text_offset;
  for (const SettingPtr& setting : settings) size += setting->bytes() + 2;
  header.file_size = size;

  std::string image;
  image.reserve(size);
  image.resize(sizeof header);
  std::uint64_t text = header.text_offset;
  for (const SettingPtr& setting : settings) {
    ImageEntry entry;
    std::memset(&entry, 0, sizeof entry);
    entry.name_offset = text;
    entry.name_length = static_cast<std::uint32_t>(setting->name.size());
    entry.value_offset = text + setting->name.size() + 1;
    entry.value_length = static_cast<std::uint32_t>(setting->value.size());
    entry.revision = setting->revision;
    entry.type = static_cast<std::uint32_t>(setting->type);
    text = entry.value_offset + setting->value.size() + 1;
    image.append(reinterpret_cast<const char*>(&entry), sizeof entry);
  }
  for (const SettingPtr& setting : settings) {
    image.append(setting->name.c_str(), setting->name.size() + 1);
    image.append(setting->value.c_str(), setting->value.size() + 1);
  }
  header.body_checksum = crc32(std::string_view(image).substr(sizeof header));
  header.header_checksum = header_checksum(header);
  std::memcpy(image.data(), &header, sizeof header);
  return image;
}

std::string ImageView::open(const void* data, std::size_t size) {
  if (size < sizeof(ImageHeader)) return "the file is too short";
  const auto* header = static_cast<const ImageHeader*>(data);
  if (std::memcmp(header->magic, kMagic, sizeof kMagic) != 0) return "this is not a file of a vitefa agent";
  if (header->format != kFormat) {
    return "the file has format " + std::to_string(header->format) + ", this program knows format " + std::to_string(kFormat);
  }
  if (header->header_checksum != header_checksum(*header)) return "the header is damaged";
  if (header->header_size != sizeof(ImageHeader) || header->entry_offset != sizeof(ImageHeader)) return "the header is not valid";
  if (header->file_size > size) return "the file was cut off";
  if (header->environment_length > sizeof header->environment || header->count > kMaxSettings) return "the header is not valid";
  if (header->text_offset != header->entry_offset + std::uint64_t{header->count} * sizeof(ImageEntry) ||
      header->text_offset > header->file_size) {
    return "the header is not valid";
  }
  data_ = static_cast<const char*>(data);
  header_ = header;
  entries_ = reinterpret_cast<const ImageEntry*>(data_ + header->entry_offset);
  return {};
}

Position ImageView::position() const {
  return {{header_->identity_sequence, header_->identity_random}, header_->revision, header_->tag};
}

std::optional<ImageView::Item> ImageView::at(std::size_t index) const {
  if (index >= header_->count) return std::nullopt;
  const ImageEntry& entry = entries_[index];
  const std::uint64_t size = header_->file_size;
  const auto inside = [&](std::uint64_t offset, std::uint64_t length) {
    return offset >= header_->text_offset && offset < size && length < size - offset && data_[offset + length] == 0;
  };
  if (!inside(entry.name_offset, entry.name_length) || !inside(entry.value_offset, entry.value_length)) return std::nullopt;
  if (entry.type >= static_cast<std::uint32_t>(enum_count(ValueType{}))) return std::nullopt;
  return Item{{data_ + entry.name_offset, entry.name_length},
              {data_ + entry.value_offset, entry.value_length},
              static_cast<ValueType>(entry.type),
              entry.revision};
}

ImageView::Lookup ImageView::find(std::string_view name, Item& item) const {
  std::size_t low = 0;
  std::size_t high = header_->count;
  while (low < high) {
    const std::size_t middle = low + (high - low) / 2;
    const auto candidate = at(middle);
    if (!candidate) return Lookup::damaged;
    const int order = candidate->name.compare(name);
    if (order == 0) {
      item = *candidate;
      return Lookup::found;
    }
    if (order < 0) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  return Lookup::missing;
}

bool ImageView::body_intact() const {
  return crc32({data_ + sizeof(ImageHeader), header_->file_size - sizeof(ImageHeader)}) == header_->body_checksum;
}

}  // namespace vitefa
