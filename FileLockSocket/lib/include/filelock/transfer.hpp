// The conversation between a sender and a receiver: greeting, offer, container, result.
#pragma once

#include "filelock/channel.hpp"
#include "filelock/container.hpp"
#include "filelock/failure.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace filelock {

inline constexpr std::size_t kFrameSize = 40;
inline constexpr std::uint8_t kProtocolVersion = 1;
using RawFrame = std::array<std::uint8_t, kFrameSize>;

enum class FrameKind { Greeting, Offer, Result };

enum class TransferStatus : std::uint8_t {
    Stored = 0,
    NotAuthentic = 1, // wrong password or damaged data
    NameRefused = 2,
    Exists = 3,
    TooLarge = 4,
    StorageError = 5,
    Incompatible = 6,
    Cancelled = 7,
};

struct Frame {
    FrameKind kind = FrameKind::Greeting;
    TransferStatus status = TransferStatus::Stored;
    Digest value{};
};

RawFrame encodeFrame(const Frame& frame);
/// Empty unless `raw` is a well-formed frame of the expected kind.
std::optional<Frame> decodeFrame(const RawFrame& raw, FrameKind expected);

/// Proof of the sender that it knows the password, bound to this connection by the greeting.
Digest offerProof(const KeyedHeader& header, const Digest& greeting);
/// Proof of the receiver that it has verified and stored this container, bound to the same greeting.
Digest receiptProof(const KeyedHeader& header, const Digest& greeting, const Tag& lastTag);

struct TransferTimeouts {
    Milliseconds opening{30'000}; // greeting, offer, header and metadata together
    Milliseconds idle{60'000};    // each complete chunk
    Milliseconds result{120'000}; // the receiver's answer after the last chunk
    Milliseconds goodbye{5'000};  // reporting a failure and letting the other side read it
};

/// Sends one container. Returns only if the receiver has proved that the file is stored; every other outcome is
/// a Failure. The keys are derived beforehand, so the receiver never waits for that.
ContentSummary sendContainer(Channel& channel, const KeyedHeader& header, const Metadata& metadata,
                             ByteSource& content, const TransferTimeouts& timeouts, const Progress& progress = {});

struct ReceiveSettings {
    ReadLimits limits;
    std::optional<std::string> name; // used in place of the offered one
    bool replace = false;
    TransferTimeouts timeouts;
};

struct ReceivedFile {
    std::string name;
    std::uint64_t bytes = 0;
    bool senderInformed = true; // false: the file is stored, but the connection broke before we could say so
};

/// A transfer that did not succeed, after the sender has been told as far as that was possible.
class ReceiveFailure : public Failure {
public:
    ReceiveFailure(const Failure& cause, bool senderIsGenuine)
        : Failure(cause), senderIsGenuine_(senderIsGenuine) {}
    /// Whether the sender had proved that it knows the password. Only then is a problem on this side worth
    /// giving up for; anybody else could have caused the failure just to stop the receiver.
    bool senderIsGenuine() const { return senderIsGenuine_; }

private:
    bool senderIsGenuine_;
};

/// Handles one connection from the greeting to the result.
ReceivedFile receiveContainer(Channel& channel, ByteView password, const OutputDirectory& directory,
                              const ReceiveSettings& settings, const Progress& progress = {});

} // namespace filelock
