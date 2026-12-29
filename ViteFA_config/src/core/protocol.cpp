#include "core/protocol.h"

#include <algorithm>
#include <utility>

namespace vitefa {

std::string frame_header(MessageKind kind, bool more, std::size_t length) {
  Encoder encoder;
  encoder(kind, more, std::uint16_t{0}, static_cast<std::uint32_t>(length));
  return encoder.take();
}

void FrameReader::feed(std::string_view bytes, const Handler& handler) {
  while (!bytes.empty()) {
    if (!in_frame_) {
      const std::size_t part = std::min(kFrameHeader - header_.size(), bytes.size());
      header_ += bytes.substr(0, part);
      bytes.remove_prefix(part);
      if (header_.size() < kFrameHeader) return;
      MessageKind kind{};
      bool more = false;
      std::uint16_t zero = 0;
      std::uint32_t length = 0;
      Decoder decoder(header_);
      decoder(kind, more, zero, length);
      if (!decoder.complete() || zero != 0) throw ProtocolError("unknown message");
      header_.clear();
      if (length > kMaxFrame) throw ProtocolError("part of a message with " + std::to_string(length) + " bytes");
      if (kind == MessageKind::alive) {
        if (length != 0 || more) throw ProtocolError("sign of life with content");
        handler(kind, {});
        continue;
      }
      if (open_ && kind != kind_) throw ProtocolError("message inside of another message");
      if (message_.size() + length > max_message_) {
        throw ProtocolError("message with more than " + std::to_string(max_message_) + " bytes");
      }
      if (length == 0 && more) throw ProtocolError("empty part of a message");
      kind_ = kind;
      more_ = more;
      open_ = true;
      missing_ = length;
      in_frame_ = true;
    }
    const std::size_t part = std::min(missing_, bytes.size());
    message_ += bytes.substr(0, part);
    bytes.remove_prefix(part);
    missing_ -= part;
    if (missing_ > 0) return;
    in_frame_ = false;
    if (more_) continue;
    open_ = false;
    handler(kind_, std::exchange(message_, {}));
  }
}

}  // namespace vitefa
