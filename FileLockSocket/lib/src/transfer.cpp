#include "filelock/transfer.hpp"

#include "filelock/names.hpp"

#include <algorithm>
#include <cstring>
#include <new>

namespace filelock {
namespace {

constexpr std::size_t kVersionAt = 4;
constexpr std::size_t kStatusAt = 5;
constexpr std::size_t kReservedAt = 6;
constexpr std::size_t kValueAt = 8;

const char* kindMark(FrameKind kind)
{
    switch (kind) {
    case FrameKind::Greeting: return "FLSG";
    case FrameKind::Offer: return "FLSO";
    case FrameKind::Result: break;
    }
    return "FLSR";
}

const char* describe(TransferStatus status)
{
    switch (status) {
    case TransferStatus::Stored: return "stored";
    case TransferStatus::NotAuthentic: return "it has another password, or the data was damaged on the way";
    case TransferStatus::NameRefused: return "it does not accept this file name";
    case TransferStatus::Exists: return "it already has a file with this name";
    case TransferStatus::TooLarge: return "the file is larger than it accepts";
    case TransferStatus::StorageError: return "it could not store the file";
    case TransferStatus::Incompatible: return "its version or its limits do not allow this container";
    case TransferStatus::Cancelled: break;
    }
    return "it was stopped or gave up waiting";
}

/// What the sender is told. Nothing for a connection that is already gone.
std::optional<TransferStatus> statusFor(Reason reason)
{
    switch (reason) {
    case Reason::WrongKey:
    case Reason::Damaged: return TransferStatus::NotAuthentic;
    case Reason::BadName: return TransferStatus::NameRefused;
    case Reason::Exists: return TransferStatus::Exists;
    case Reason::TooLarge: return TransferStatus::TooLarge;
    case Reason::Unsupported: return TransferStatus::Incompatible;
    case Reason::TimedOut:
    case Reason::Interrupted: return TransferStatus::Cancelled;
    case Reason::System:
    case Reason::Usage: return TransferStatus::StorageError;
    case Reason::Network:
    case Reason::PeerReported: break;
    }
    return std::nullopt;
}

/// Thrown out of sealContainer when the receiver answers before everything was sent.
struct AnsweredEarly {};

class ChannelSink : public ByteSink {
public:
    ChannelSink(Channel& channel, Milliseconds idle) : channel_(channel), idle_(idle) {}

    void write(ByteView data) override
    {
        if (channel_.sendUnlessAnswered(data, Clock::now() + idle_) == Channel::Sent::PeerSpoke)
            throw AnsweredEarly();
    }

private:
    Channel& channel_;
    Milliseconds idle_;
};

/// Every read is one complete part, and gets the idle limit of its own once the opening is over.
class ChannelSource : public ByteSource {
public:
    ChannelSource(Channel& channel, Clock::time_point openingEnds) : channel_(channel), deadline_(openingEnds) {}

    void extendOpening(Clock::duration by) { deadline_ += by; }
    void openingDone(Milliseconds idle) { idle_ = idle; }

    std::size_t read(MutableBytes into) override
    {
        return channel_.receive(into, idle_ ? Clock::now() + *idle_ : deadline_, "waiting for the sender");
    }

private:
    Channel& channel_;
    Clock::time_point deadline_;
    std::optional<Milliseconds> idle_;
};

template <std::size_t N>
std::array<std::uint8_t, N> readOpening(ChannelSource& source, bool first)
{
    std::array<std::uint8_t, N> bytes;
    const std::size_t got = source.read(bytes);
    if (got != N)
        throw Failure(Reason::Network, first && got == 0 ? "the connection was closed without any data"
                                                         : "the connection was closed too early");
    return bytes;
}

Digest prove(const KeyedHeader& header, const char* purpose, const Digest& greeting, ByteView extra)
{
    return HmacSha256(header.keys().mac)
        .add(ByteView(std::string_view(purpose)))
        .add(greeting)
        .add(header.mac())
        .add(extra)
        .finish();
}

/// Best effort: tell the sender, and give it the chance to read that before the connection goes away. Somebody who was
/// silent gets no such extra time, since others may be waiting for their turn. A stranger loses it when the user wants
/// to stop.
void reportFailure(Channel& channel, TransferStatus status, bool wasSilent, bool senderIsGenuine,
                   Milliseconds patience) noexcept
{
    try {
        const Interrupt interrupt = channel.interrupt();
        channel.ignoreInterrupt();
        const auto deadline = Clock::now() + patience;
        channel.send(encodeFrame({FrameKind::Result, status, {}}), deadline);
        channel.finishSending();
        if (wasSilent)
            return;
        if (!senderIsGenuine)
            channel.heedInterrupt(interrupt);
        channel.discardInput(deadline);
    } catch (const std::exception&) {
        // The sender will notice the closed connection instead.
    }
}

ReceivedFile converse(Channel& channel, ByteView password, const OutputDirectory& directory,
                      const ReceiveSettings& settings, const Progress& progress, bool& senderIsGenuine)
{
    const auto openingEnds = Clock::now() + settings.timeouts.opening;
    Digest greeting;
    fillRandom(greeting);
    channel.send(encodeFrame({FrameKind::Greeting, TransferStatus::Stored, greeting}), openingEnds);

    ChannelSource source(channel, openingEnds);
    const auto offer = decodeFrame(readOpening<kFrameSize>(source, true), FrameKind::Offer);
    if (!offer)
        throw Failure(Reason::Unsupported, "the other side does not speak this protocol");
    const RawHeader raw = readOpening<kHeaderSize>(source, false);

    // Our own work on the key is not the sender's delay.
    const auto derivationStarted = Clock::now();
    const KeyedHeader header = KeyedHeader::unlock(raw, password, settings.limits);
    source.extendOpening(Clock::now() - derivationStarted);
    if (!sameBytes(offerProof(header, greeting), offer->value))
        throw Failure(Reason::WrongKey, "the offer was not made for this connection; a recorded transfer?");
    senderIsGenuine = true;

    ContainerReader reader(header, settings.limits);
    const Metadata metadata = reader.readMetadata(source);
    source.openingDone(settings.timeouts.idle);
    if (!settings.name)
        if (const auto problem = offeredNameProblem(metadata.name))
            throw Failure(Reason::BadName, "the offered file name \"" + printable(metadata.name) +
                                               "\" is refused: " + *problem);
    ReceivedFile received{settings.name.value_or(metadata.name)};
    directory.requireFree(received.name, settings.replace);
    if (metadata.size)
        directory.requireSpace(*metadata.size);

    PendingFile file = directory.createPending();
    file.syncWhileWriting(true);
    const ContentSummary summary = reader.readContent(source, file, progress);
    file.commit(received.name, settings.replace);
    received.bytes = summary.bytes;

    // The file is in place; from here on nothing can turn this into a failure.
    channel.ignoreInterrupt();
    try {
        channel.send(encodeFrame({FrameKind::Result, TransferStatus::Stored,
                                  receiptProof(header, greeting, summary.lastTag)}),
                     Clock::now() + settings.timeouts.goodbye);
        channel.finishSending();
    } catch (const Failure&) {
        received.senderInformed = false;
    }
    return received;
}

} // namespace

RawFrame encodeFrame(const Frame& frame)
{
    RawFrame raw{};
    std::memcpy(raw.data(), kindMark(frame.kind), kVersionAt);
    raw[kVersionAt] = kProtocolVersion;
    raw[kStatusAt] = static_cast<std::uint8_t>(frame.status);
    std::copy(frame.value.begin(), frame.value.end(), raw.begin() + kValueAt);
    return raw;
}

std::optional<Frame> decodeFrame(const RawFrame& raw, FrameKind expected)
{
    if (std::memcmp(raw.data(), kindMark(expected), kVersionAt) != 0 || raw[kVersionAt] != kProtocolVersion ||
        !allZero(ByteView(raw).part(kReservedAt, kValueAt - kReservedAt)))
        return std::nullopt;
    Frame frame;
    frame.kind = expected;
    if (raw[kStatusAt] > static_cast<std::uint8_t>(TransferStatus::Cancelled))
        return std::nullopt;
    frame.status = static_cast<TransferStatus>(raw[kStatusAt]);
    std::copy(raw.begin() + kValueAt, raw.end(), frame.value.begin());
    // Only a result can report a failure, and a failure proves nothing.
    if (frame.status != TransferStatus::Stored && (expected != FrameKind::Result || !allZero(frame.value)))
        return std::nullopt;
    return frame;
}

Digest offerProof(const KeyedHeader& header, const Digest& greeting)
{
    return prove(header, "FileLockSocket/1 offer", greeting, {});
}

Digest receiptProof(const KeyedHeader& header, const Digest& greeting, const Tag& lastTag)
{
    return prove(header, "FileLockSocket/1 receipt", greeting, lastTag);
}

ContentSummary sendContainer(Channel& channel, const KeyedHeader& header, const Metadata& metadata,
                             ByteSource& content, const TransferTimeouts& timeouts, const Progress& progress)
{
    RawFrame raw;
    if (channel.receive(raw, Clock::now() + timeouts.opening,
                        "waiting for the greeting; the receiver may be busy, or it is another program") != raw.size())
        throw Failure(Reason::Network, "the receiver closed the connection before anything was sent");
    const auto greeting = decodeFrame(raw, FrameKind::Greeting);
    if (!greeting)
        throw Failure(Reason::Network, "the other side is not a receiver of this program, or of another version");

    ContentSummary summary;
    bool complete = false;
    try {
        ChannelSink sink(channel, timeouts.idle);
        sink.write(encodeFrame({FrameKind::Offer, TransferStatus::Stored, offerProof(header, greeting->value)}));
        summary = sealContainer(header, metadata, content, sink, progress);
        channel.finishSending();
        complete = true;
    } catch (const AnsweredEarly&) {
    }

    const char* const lost = complete ? "the connection ended without an answer; it is unknown whether the file was stored"
                                      : "the connection ended before the file was sent completely";
    std::size_t got = 0;
    try {
        got = channel.receive(raw, Clock::now() + timeouts.result, "waiting for the receiver's answer");
    } catch (const Failure& failure) {
        if (failure.reason() == Reason::Network)
            throw Failure(Reason::Network, std::string(lost) + " (" + failure.what() + ")");
        if (failure.reason() == Reason::TimedOut)
            throw Failure(Reason::TimedOut,
                          std::string(failure.what()) + "; it is unknown whether the file was stored");
        throw;
    }
    if (got != raw.size())
        throw Failure(Reason::Network, lost);
    const auto result = decodeFrame(raw, FrameKind::Result);
    if (!result)
        throw Failure(Reason::Damaged, "the receiver's answer is malformed");
    if (result->status != TransferStatus::Stored)
        throw Failure(Reason::PeerReported, std::string("the receiver refused: ") + describe(result->status));
    if (!complete || !sameBytes(receiptProof(header, greeting->value, summary.lastTag), result->value))
        throw Failure(Reason::Damaged, "the receiver's confirmation is not genuine; do not rely on this transfer");
    return summary;
}

ReceivedFile receiveContainer(Channel& channel, ByteView password, const OutputDirectory& directory,
                              const ReceiveSettings& settings, const Progress& progress)
{
    bool senderIsGenuine = false;
    const auto fail = [&](const Failure& failure) {
        if (const auto status = statusFor(failure.reason()))
            reportFailure(channel, *status, failure.reason() == Reason::TimedOut, senderIsGenuine,
                          settings.timeouts.goodbye);
        return ReceiveFailure(failure, senderIsGenuine);
    };
    try {
        return converse(channel, password, directory, settings, progress, senderIsGenuine);
    } catch (const Failure& failure) {
        throw fail(failure);
    } catch (const std::bad_alloc&) {
        throw fail(Failure(Reason::System, "not enough memory"));
    }
}

} // namespace filelock
