#include "filelock/transfer.hpp"
#include "support.hpp"

#include <netinet/in.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include <functional>
#include <future>
#include <memory>
#include <random>
#include <thread>

namespace filelock::test {
namespace {

using namespace std::chrono_literals;

constexpr std::size_t kNever = ~std::size_t{0};
constexpr std::size_t kSmallTransfer = kFrameSize + kHeaderSize + kSealedMetadataSize + 20 + kTagSize;

const Bytes& tea()
{
    static const Bytes content = bytesOf("Two sugars, please.\n");
    return content;
}

struct Sockets {
    UniqueFd a;
    UniqueFd b;
};

Sockets localPair()
{
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) != 0)
        throw std::runtime_error("socketpair");
    return {UniqueFd(fds[0]), UniqueFd(fds[1])};
}

Sockets tcpPair()
{
    const UniqueFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof address;
    auto* const generic = reinterpret_cast<sockaddr*>(&address);
    UniqueFd client(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (::bind(listener.get(), generic, length) != 0 || ::listen(listener.get(), 1) != 0 ||
        ::getsockname(listener.get(), generic, &length) != 0 || ::connect(client.get(), generic, length) != 0)
        throw std::runtime_error("loopback connection");
    return {std::move(client), UniqueFd(::accept(listener.get(), nullptr, nullptr))};
}

bool sendRaw(int fd, ByteView data)
{
    for (std::size_t done = 0; done < data.size;) {
        const ssize_t sent = ::send(fd, data.data + done, data.size - done, MSG_NOSIGNAL);
        if (sent <= 0)
            return false;
        done += static_cast<std::size_t>(sent);
    }
    return true;
}

Bytes receiveRaw(int fd, std::size_t limit)
{
    Bytes all;
    std::uint8_t block[4096];
    while (all.size() < limit) {
        const ssize_t got = ::recv(fd, block, std::min(sizeof block, limit - all.size()), 0);
        if (got <= 0)
            break;
        all.insert(all.end(), block, block + got);
    }
    return all;
}

TransferTimeouts patient()
{
    TransferTimeouts timeouts;
    timeouts.opening = timeouts.idle = timeouts.result = 20s;
    timeouts.goodbye = 5s;
    return timeouts;
}

ReceiveSettings receiveSettings()
{
    ReceiveSettings settings;
    settings.limits = testLimits();
    settings.timeouts = patient();
    return settings;
}

struct Outcome {
    bool ok = false;
    Reason reason = Reason::System; // valid if not ok
    std::string message;
    bool genuineSender = false;
    ReceivedFile file;
};

template <class Action>
Outcome outcomeOf(Action&& action)
{
    Outcome outcome;
    try {
        action(outcome);
        outcome.ok = true;
    } catch (const ReceiveFailure& failure) {
        outcome.reason = failure.reason();
        outcome.message = failure.what();
        outcome.genuineSender = failure.senderIsGenuine();
    } catch (const Failure& failure) {
        outcome.reason = failure.reason();
        outcome.message = failure.what();
    }
    return outcome;
}

std::future<Outcome> startReceiver(UniqueFd socket, const TempDir& dir, ReceiveSettings settings = receiveSettings(),
                                   std::string password = std::string(kPassword), Interrupt interrupt = {},
                                   Progress progress = {})
{
    return std::async(std::launch::async,
                      [socket = std::move(socket), &dir, settings, password, interrupt, progress]() mutable {
                          return outcomeOf([&](Outcome& outcome) {
                              Channel channel(std::move(socket), interrupt);
                              outcome.file = receiveContainer(channel, secret(password),
                                                              OutputDirectory::open(dir.path(), interrupt), settings,
                                                              progress);
                          });
                      });
}

Outcome sendFrom(UniqueFd socket, const Metadata& metadata, ByteSource& source,
                 const TransferTimeouts& timeouts = patient(), Interrupt interrupt = {}, Progress progress = {},
                 const KeyedHeader& header = knownHeader())
{
    return outcomeOf([&](Outcome&) {
        Channel channel(std::move(socket), interrupt);
        sendContainer(channel, header, metadata, source, timeouts, progress);
    });
}

Outcome sendBytes(UniqueFd socket, const std::string& name, const Bytes& content,
                  const TransferTimeouts& timeouts = patient())
{
    MemorySource source(content);
    return sendFrom(std::move(socket), {name, content.size()}, source, timeouts);
}

/// Stands between the two sides and misbehaves in a controlled way.
class Relay {
public:
    struct Direction {
        std::size_t cutAfter = kNever; // close both connections after this many bytes
        bool singleBytes = false;
        Bytes passed; // everything that went through
    };

    Relay(Direction toReceiver, Direction toSender) : directions_{std::move(toReceiver), std::move(toSender)}
    {
        Sockets left = localPair();
        Sockets right = localPair();
        senderSide = std::move(left.a);
        receiverSide = std::move(right.a);
        inner_[0] = std::move(left.b);
        inner_[1] = std::move(right.b);
        thread_ = std::thread([this] { run(); });
    }
    ~Relay() { finish(); }
    void finish()
    {
        if (thread_.joinable())
            thread_.join();
    }
    const Bytes& passedToReceiver() const { return directions_[0].passed; }

    UniqueFd senderSide;
    UniqueFd receiverSide;

private:
    void run()
    {
        bool open[2] = {true, true};
        while ((open[0] || open[1]) && !cutReached()) {
            pollfd entries[2] = {{open[0] ? inner_[0].get() : -1, POLLIN, 0},
                                 {open[1] ? inner_[1].get() : -1, POLLIN, 0}};
            if (::poll(entries, 2, -1) < 0)
                break;
            for (int from = 0; from < 2 && !cutReached(); ++from) {
                if (entries[from].revents == 0)
                    continue;
                Direction& direction = directions_[from];
                std::uint8_t block[4096];
                const std::size_t want = direction.singleBytes ? 1 : sizeof block;
                const ssize_t got = ::recv(inner_[from].get(), block,
                                           std::min(want, direction.cutAfter - direction.passed.size()), 0);
                if (got <= 0) {
                    open[from] = false;
                    ::shutdown(inner_[1 - from].get(), SHUT_WR);
                    continue;
                }
                direction.passed.insert(direction.passed.end(), block, block + got);
                // A side that is gone does not keep the other one from finishing.
                sendRaw(inner_[1 - from].get(), {block, static_cast<std::size_t>(got)});
            }
        }
        inner_[0].reset();
        inner_[1].reset();
    }
    bool cutReached() const
    {
        return directions_[0].passed.size() == directions_[0].cutAfter ||
               directions_[1].passed.size() == directions_[1].cutAfter;
    }

    Direction directions_[2];
    UniqueFd inner_[2];
    std::thread thread_;
};

RawFrame resultFrame(TransferStatus status, const Digest& value = {})
{
    return encodeFrame({FrameKind::Result, status, value});
}

const Digest& knownGreeting()
{
    static const Digest greeting = [] {
        Digest value{};
        for (std::size_t i = 0; i < value.size(); ++i)
            value[i] = static_cast<std::uint8_t>(0x40 + i);
        return value;
    }();
    return greeting;
}

// ---- Frames --------------------------------------------------------------------------------------------------

TEST(Frame, KnownProofs)
{
    EXPECT_EQ(toHex(offerProof(knownHeader(), knownGreeting())),
              "a6799650a54f01cfe2781bbf7d070d9b845e493d0fca9c0795cd95fbd3b16226");
    const auto receiptFor = [](const Bytes& content) {
        const Opened opened = openWithKnownKeys(seal(knownHeader(), "n", content));
        return toHex(receiptProof(knownHeader(), knownGreeting(), opened.summary.lastTag));
    };
    EXPECT_EQ(receiptFor(tea()), "e5fb21d7ff1341489c32b45f65949814ef7c5f36a8bffc903829b5e4f521db34");
    EXPECT_EQ(receiptFor({}), "56e2c0090851ef78075b31580e46d8da13d24c06cae91206db277e1c1b05fd2f");
}

TEST(Frame, LayoutAndRoundTrip)
{
    const RawFrame raw = encodeFrame({FrameKind::Offer, TransferStatus::Stored, knownGreeting()});
    EXPECT_EQ(toHex(raw), "464c534f01000000" + toHex(knownGreeting()));
    EXPECT_EQ(toHex(resultFrame(TransferStatus::Cancelled)), "464c535201070000" + std::string(64, '0'));
    const auto frame = decodeFrame(raw, FrameKind::Offer);
    ASSERT_TRUE(frame);
    EXPECT_EQ(frame->value, knownGreeting());
    EXPECT_FALSE(decodeFrame(raw, FrameKind::Greeting));
    EXPECT_FALSE(decodeFrame(raw, FrameKind::Result));
}

TEST(Frame, OnlyWellFormedFramesAreAccepted)
{
    RawFrame withValue = resultFrame(TransferStatus::Exists);
    withValue[20] = 1;
    EXPECT_FALSE(decodeFrame(withValue, FrameKind::Result)) << "a failure carries no value";
    EXPECT_FALSE(decodeFrame(encodeFrame({FrameKind::Offer, TransferStatus::Exists, {}}), FrameKind::Offer));

    std::mt19937 random(99);
    int accepted = 0;
    for (int round = 0; round < 20000; ++round) {
        const auto kind = static_cast<FrameKind>(random() % 3);
        RawFrame raw = encodeFrame({kind, TransferStatus::Stored, knownGreeting()});
        if (kind == FrameKind::Result && random() % 2 == 0)
            raw = resultFrame(static_cast<TransferStatus>(1 + random() % 7));
        for (unsigned i = 0, changes = random() % 3; i < changes; ++i)
            raw[random() % (random() % 2 == 0 ? 8 : raw.size())] = static_cast<std::uint8_t>(random());
        if (const auto frame = decodeFrame(raw, kind)) {
            ++accepted;
            EXPECT_EQ(encodeFrame(*frame), raw) << "every accepted frame has exactly one form";
        }
    }
    EXPECT_GT(accepted, 1000);
}

// ---- Transfers that succeed ----------------------------------------------------------------------------------

TEST(Transfer, ContentOfManySizes)
{
    for (const std::size_t size : {0u, 1u, 4095u, 4096u, 4097u, 3u * 4096u}) {
        const TempDir dir;
        Sockets sockets = tcpPair();
        auto receiver = startReceiver(std::move(sockets.b), dir);
        const Outcome sent = sendBytes(std::move(sockets.a), "file.bin", pattern(size));
        const Outcome received = receiver.get();
        EXPECT_TRUE(sent.ok) << sent.message;
        ASSERT_TRUE(received.ok) << received.message;
        EXPECT_EQ(received.file.name, "file.bin");
        EXPECT_EQ(received.file.bytes, size);
        EXPECT_TRUE(received.file.senderInformed);
        EXPECT_EQ(dir.names(), std::set<std::string>{"file.bin"});
        EXPECT_EQ(readFile(dir / "file.bin"), pattern(size));
    }
}

TEST(Transfer, SeveralMegabytesOfUnannouncedLength)
{
    const TempDir dir;
    Sockets sockets = tcpPair();
    auto receiver = startReceiver(std::move(sockets.b), dir);
    const Bytes content = pattern(7'654'321);
    MemorySource source(content);
    const Outcome sent = sendFrom(std::move(sockets.a), {"big", std::nullopt}, source);
    EXPECT_TRUE(sent.ok) << sent.message;
    EXPECT_TRUE(receiver.get().ok);
    EXPECT_EQ(readFile(dir / "big"), content);
}

TEST(Transfer, SplitIntoSingleBytes)
{
    const TempDir dir;
    Relay relay({kNever, true, {}}, {kNever, true, {}});
    auto receiver = startReceiver(std::move(relay.receiverSide), dir);
    const Outcome sent = sendBytes(std::move(relay.senderSide), "f", pattern(5000));
    EXPECT_TRUE(sent.ok) << sent.message;
    EXPECT_TRUE(receiver.get().ok);
    EXPECT_EQ(readFile(dir / "f"), pattern(5000));
}

TEST(Transfer, SeveralAtTheSameTimeInOneDirectory)
{
    const TempDir dir;
    std::vector<std::future<Outcome>> receivers;
    std::vector<std::future<Outcome>> senders;
    for (int i = 0; i < 6; ++i) {
        Sockets sockets = tcpPair();
        receivers.push_back(startReceiver(std::move(sockets.b), dir));
        senders.push_back(std::async(std::launch::async, [i, socket = std::move(sockets.a)]() mutable {
            return sendBytes(std::move(socket), "f" + std::to_string(i), pattern(20000 + static_cast<std::size_t>(i)));
        }));
    }
    for (int i = 0; i < 6; ++i) {
        const auto index = static_cast<std::size_t>(i);
        EXPECT_TRUE(senders[index].get().ok);
        EXPECT_TRUE(receivers[index].get().ok);
        EXPECT_EQ(readFile(dir / ("f" + std::to_string(i))), pattern(20000 + index));
    }
    EXPECT_EQ(dir.names().size(), 6u);
}

TEST(Transfer, TwoForTheSameNameOneWins)
{
    for (int round = 0; round < 10; ++round) {
        const TempDir dir;
        std::future<Outcome> receivers[2];
        std::future<Outcome> senders[2];
        for (int i = 0; i < 2; ++i) {
            Sockets sockets = localPair();
            receivers[i] = startReceiver(std::move(sockets.b), dir);
            senders[i] = std::async(std::launch::async, [i, socket = std::move(sockets.a)]() mutable {
                return sendBytes(std::move(socket), "same", Bytes(10000, static_cast<std::uint8_t>('0' + i)));
            });
        }
        const Outcome sent[2] = {senders[0].get(), senders[1].get()};
        const Outcome received[2] = {receivers[0].get(), receivers[1].get()};
        ASSERT_NE(sent[0].ok, sent[1].ok);
        const int winner = sent[0].ok ? 0 : 1;
        EXPECT_TRUE(received[winner].ok);
        EXPECT_EQ(received[1 - winner].reason, Reason::Exists);
        EXPECT_EQ(sent[1 - winner].reason, Reason::PeerReported);
        EXPECT_EQ(readFile(dir / "same"), Bytes(10000, static_cast<std::uint8_t>('0' + winner)));
        EXPECT_EQ(dir.names(), std::set<std::string>{"same"});
    }
}

// ---- Interrupted connections ---------------------------------------------------------------------------------

TEST(Interrupted, CutAfterEveryByteOnTheWayToTheReceiver)
{
    for (std::size_t cut = 0; cut < kSmallTransfer; ++cut) {
        const TempDir dir;
        Relay relay({cut, false, {}}, {});
        auto receiver = startReceiver(std::move(relay.receiverSide), dir);
        const Outcome sent = sendBytes(std::move(relay.senderSide), "tea.txt", tea());
        const Outcome received = receiver.get();
        EXPECT_FALSE(sent.ok) << cut;
        EXPECT_EQ(sent.reason, Reason::Network) << cut;
        EXPECT_FALSE(received.ok) << cut;
        EXPECT_TRUE(received.reason == Reason::Network || received.reason == Reason::Damaged) << cut;
        EXPECT_TRUE(dir.names().empty()) << cut;
    }
}

TEST(Interrupted, CutAfterEveryByteOnTheWayToTheSender)
{
    for (std::size_t cut = 0; cut < 2 * kFrameSize; ++cut) {
        const TempDir dir;
        Relay relay({}, {cut, false, {}});
        auto receiver = startReceiver(std::move(relay.receiverSide), dir);
        const Outcome sent = sendBytes(std::move(relay.senderSide), "tea.txt", tea());
        receiver.get(); // may have stored the file; what counts is that the sender does not claim to know
        EXPECT_FALSE(sent.ok) << cut;
        EXPECT_EQ(sent.reason, Reason::Network) << cut;
    }
}

TEST(Interrupted, CutBetweenAndWithinChunks)
{
    const std::size_t firstChunk = kFrameSize + kHeaderSize + kSealedMetadataSize;
    const std::size_t sealedChunk = 4096 + kTagSize;
    for (const std::size_t cut : {firstChunk + 1, firstChunk + sealedChunk, firstChunk + sealedChunk + 100,
                                  firstChunk + 2 * sealedChunk, firstChunk + 3 * sealedChunk - 1}) {
        const TempDir dir;
        Relay relay({cut, false, {}}, {});
        auto receiver = startReceiver(std::move(relay.receiverSide), dir);
        EXPECT_EQ(sendBytes(std::move(relay.senderSide), "f", pattern(3 * 4096)).reason, Reason::Network) << cut;
        EXPECT_FALSE(receiver.get().ok) << cut;
        EXPECT_TRUE(dir.names().empty()) << cut;
    }
}

TEST(Interrupted, StopRequestAtTheReceiver)
{
    const TempDir dir;
    const UniqueFd event(::eventfd(0, EFD_CLOEXEC));
    Sockets sockets = tcpPair();
    auto receiver = startReceiver(std::move(sockets.b), dir, receiveSettings(), std::string(kPassword),
                                  Interrupt(event.get()), [&](std::uint64_t bytes) {
                                      if (bytes == 10 * 4096)
                                          ::eventfd_write(event.get(), 1);
                                  });
    EndlessSource endless;
    const Outcome sent = sendFrom(std::move(sockets.a), {"f", std::nullopt}, endless);
    EXPECT_EQ(sent.reason, Reason::PeerReported);
    EXPECT_NE(sent.message.find("stopped"), std::string::npos) << sent.message;
    EXPECT_EQ(receiver.get().reason, Reason::Interrupted);
    EXPECT_TRUE(dir.names().empty());
}

TEST(Interrupted, StopRequestDoesNotWaitForAStranger)
{
    // One stranger is silent, the other was refused already and keeps the connection open.
    for (const bool refused : {false, true}) {
        const TempDir dir;
        const UniqueFd event(::eventfd(0, EFD_CLOEXEC));
        ReceiveSettings settings = receiveSettings();
        settings.timeouts.opening = settings.timeouts.goodbye = 60s;
        Sockets sockets = tcpPair();
        auto receiver =
            startReceiver(std::move(sockets.b), dir, settings, std::string(kPassword), Interrupt(event.get()));
        ASSERT_EQ(receiveRaw(sockets.a.get(), kFrameSize).size(), kFrameSize); // so it is waiting for us now
        if (refused) {
            ASSERT_TRUE(sendRaw(sockets.a.get(), Bytes(kFrameSize, 'x')));
            ASSERT_EQ(receiveRaw(sockets.a.get(), kFrameSize).size(), kFrameSize);
        }
        ASSERT_EQ(::eventfd_write(event.get(), 1), 0);
        EXPECT_EQ(receiver.wait_for(20s), std::future_status::ready) << refused;
        sockets.a.reset();
        EXPECT_EQ(receiver.get().reason, refused ? Reason::Unsupported : Reason::Interrupted);
    }
}

TEST(Interrupted, StopRequestAtTheSender)
{
    const TempDir dir;
    const UniqueFd event(::eventfd(0, EFD_CLOEXEC));
    Sockets sockets = tcpPair();
    auto receiver = startReceiver(std::move(sockets.b), dir);
    EndlessSource endless;
    const Outcome sent = sendFrom(std::move(sockets.a), {"f", std::nullopt}, endless, patient(), Interrupt(event.get()),
                                  [&](std::uint64_t bytes) {
                                      if (bytes == 10 * 4096)
                                          ::eventfd_write(event.get(), 1);
                                  });
    EXPECT_EQ(sent.reason, Reason::Interrupted);
    EXPECT_FALSE(receiver.get().ok);
    EXPECT_TRUE(dir.names().empty());
}

TEST(Interrupted, SourceThatFailsLeavesNothingAtTheReceiver)
{
    const TempDir dir;
    Sockets sockets = localPair();
    auto receiver = startReceiver(std::move(sockets.b), dir);
    MemorySource source(pattern(9000));
    EXPECT_EQ(sendFrom(std::move(sockets.a), {"f", 9001}, source).reason, Reason::System);
    EXPECT_FALSE(receiver.get().ok);
    EXPECT_TRUE(dir.names().empty());
}

// ---- Refusals ------------------------------------------------------------------------------------------------

struct Refusal {
    Outcome sent;
    Outcome received;
    std::set<std::string> names;
};

Refusal refuse(const Metadata& metadata, ByteSource& source, const ReceiveSettings& settings,
               const std::function<void(const TempDir&)>& prepare = {}, std::string password = std::string(kPassword),
               const KeyedHeader& header = knownHeader())
{
    const TempDir dir;
    if (prepare)
        prepare(dir);
    Sockets sockets = tcpPair();
    auto receiver = startReceiver(std::move(sockets.b), dir, settings, std::move(password));
    Refusal result;
    result.sent = sendFrom(std::move(sockets.a), metadata, source, patient(), {}, {}, header);
    result.received = receiver.get();
    result.names = dir.names();
    EXPECT_EQ(result.sent.reason, Reason::PeerReported) << result.sent.message;
    EXPECT_FALSE(result.received.ok);
    return result;
}

TEST(Refused, WrongPassword)
{
    MemorySource source(tea());
    const Refusal r = refuse({"f", tea().size()}, source, receiveSettings(), {}, "gr\xc3\xbcner Tee 43");
    EXPECT_NE(r.sent.message.find("another password"), std::string::npos) << r.sent.message;
    EXPECT_EQ(r.received.reason, Reason::WrongKey);
    EXPECT_FALSE(r.received.genuineSender);
    EXPECT_TRUE(r.names.empty());
}

TEST(Refused, EveryRefusalReachesASenderThatIsStillSending)
{
    // The data has no end, so the sender can only stop because it notices the answer.
    EndlessSource endless;
    const Metadata unlimited{"f", std::nullopt};
    ReceiveSettings settings = receiveSettings();

    Refusal r = refuse(unlimited, endless, settings, {}, "another");
    EXPECT_NE(r.sent.message.find("another password"), std::string::npos) << r.sent.message;

    r = refuse({"../f", std::nullopt}, endless, settings);
    EXPECT_NE(r.sent.message.find("does not accept this file name"), std::string::npos) << r.sent.message;
    EXPECT_EQ(r.received.reason, Reason::BadName);
    EXPECT_TRUE(r.received.genuineSender);

    r = refuse(unlimited, endless, settings, [](const TempDir& dir) { writeFile(dir / "f", bytesOf("old")); });
    EXPECT_NE(r.sent.message.find("already has a file"), std::string::npos) << r.sent.message;
    EXPECT_EQ(r.received.reason, Reason::Exists);

    const KeyedHeader largeChunks = KeyedHeader::create(secret(kPassword), testSettings(20));
    const Metadata petabytes{"f", std::uint64_t{1} << 51};
    r = refuse(petabytes, endless, settings, {}, std::string(kPassword), largeChunks);
    EXPECT_NE(r.sent.message.find("could not store"), std::string::npos) << r.sent.message;
    EXPECT_NE(r.received.message.find("free space"), std::string::npos) << r.received.message;
    EXPECT_EQ(r.received.reason, Reason::System);
    EXPECT_TRUE(r.names.empty());

    settings.limits.maxContent = 1'000'000;
    r = refuse(petabytes, endless, settings, {}, std::string(kPassword), largeChunks); // by its announcement
    EXPECT_NE(r.sent.message.find("larger than it accepts"), std::string::npos) << r.sent.message;
    EXPECT_NE(r.received.message.find("the content has 2251799813685248 bytes"), std::string::npos);
    r = refuse(unlimited, endless, settings); // by its real size
    EXPECT_NE(r.sent.message.find("larger than it accepts"), std::string::npos) << r.sent.message;
    EXPECT_EQ(r.received.reason, Reason::TooLarge);
    EXPECT_TRUE(r.names.empty());

    settings = receiveSettings();
    settings.limits.maxKdfMemory = 1000;
    r = refuse(unlimited, endless, settings);
    EXPECT_NE(r.sent.message.find("its version or its limits"), std::string::npos) << r.sent.message;
    EXPECT_EQ(r.received.reason, Reason::Unsupported);
    EXPECT_FALSE(r.received.genuineSender);
}

TEST(Refused, HostileNamesNeverLeaveTheDirectory)
{
    for (const std::string& name : {std::string("../x"), std::string("/etc/x"), std::string("a/b"), std::string(".."),
                                    std::string(".bashrc"), std::string("-rf"), std::string("a\nb"),
                                    std::string("\x1b[2J"), std::string("a\\b"), std::string()}) {
        MemorySource source(tea());
        const Refusal r = refuse({name, tea().size()}, source, receiveSettings());
        EXPECT_EQ(r.received.reason, Reason::BadName) << r.received.message;
        EXPECT_EQ(r.received.message.find('\x1b'), std::string::npos);
        EXPECT_EQ(r.received.message.find('\n'), std::string::npos);
        EXPECT_TRUE(r.names.empty());

        const TempDir dir;
        ReceiveSettings settings = receiveSettings();
        settings.name = "chosen here";
        Sockets sockets = localPair();
        auto receiver = startReceiver(std::move(sockets.b), dir, settings);
        EXPECT_TRUE(sendBytes(std::move(sockets.a), name, tea()).ok);
        EXPECT_TRUE(receiver.get().ok);
        EXPECT_EQ(dir.names(), std::set<std::string>{"chosen here"});
    }
}

TEST(Refused, LongestNameIsFine)
{
    const TempDir dir;
    const std::string name(255, 'n');
    Sockets sockets = localPair();
    auto receiver = startReceiver(std::move(sockets.b), dir);
    EXPECT_TRUE(sendBytes(std::move(sockets.a), name, tea()).ok);
    EXPECT_TRUE(receiver.get().ok);
    EXPECT_EQ(dir.names(), std::set<std::string>{name});
}

TEST(Refused, RecordedTransfer)
{
    const TempDir dir;
    Bytes recorded;
    {
        Relay relay({}, {});
        auto receiver = startReceiver(std::move(relay.receiverSide), dir);
        ASSERT_TRUE(sendBytes(std::move(relay.senderSide), "f", tea()).ok);
        ASSERT_TRUE(receiver.get().ok);
        relay.finish();
        recorded = relay.passedToReceiver();
    }
    ASSERT_EQ(recorded.size(), kSmallTransfer);
    const TempDir second;
    Sockets sockets = localPair();
    auto receiver = startReceiver(std::move(sockets.b), second);
    ASSERT_TRUE(sendRaw(sockets.a.get(), recorded));
    ::shutdown(sockets.a.get(), SHUT_WR);
    const Bytes answer = receiveRaw(sockets.a.get(), kNever);
    sockets.a.reset();
    const Outcome received = receiver.get();
    EXPECT_EQ(received.reason, Reason::WrongKey);
    EXPECT_FALSE(received.genuineSender);
    EXPECT_NE(received.message.find("recorded"), std::string::npos);
    EXPECT_TRUE(second.names().empty());
    ASSERT_EQ(answer.size(), 2 * kFrameSize);
    EXPECT_EQ(toHex(ByteView(answer).part(kFrameSize, kFrameSize)), toHex(resultFrame(TransferStatus::NotAuthentic)));
}

TEST(Refused, NonsenseInPlaceOfAnOffer)
{
    // The second one is how a transfer in the old format begins.
    for (const Bytes& nonsense : {bytesOf(std::string(200, 'G')),
                                  fromHex("f3297f8349ba3cdb86f9c38132000000ea6ca978fb5eaf02469d44f090079080d091bb7f55fc49"
                                          "16e7bfd0ef499814afad88e59e82a14fc4986d771d316e1ebd82d7")}) {
        const TempDir dir;
        Sockets sockets = tcpPair();
        auto receiver = startReceiver(std::move(sockets.b), dir);
        ASSERT_TRUE(sendRaw(sockets.a.get(), nonsense));
        const Bytes answer = receiveRaw(sockets.a.get(), 2 * kFrameSize);
        sockets.a.reset();
        const Outcome received = receiver.get();
        EXPECT_EQ(received.reason, Reason::Unsupported) << received.message;
        ASSERT_EQ(answer.size(), 2 * kFrameSize);
        EXPECT_EQ(answer[kFrameSize + 5], static_cast<std::uint8_t>(TransferStatus::Incompatible));
        EXPECT_TRUE(dir.names().empty());
    }
}

TEST(Refused, PortProbe)
{
    const TempDir dir;
    Sockets sockets = tcpPair();
    sockets.a.reset();
    auto receiver = startReceiver(std::move(sockets.b), dir);
    const Outcome received = receiver.get();
    EXPECT_EQ(received.reason, Reason::Network);
    EXPECT_FALSE(received.genuineSender);
}

// ---- Receivers that cannot be trusted ------------------------------------------------------------------------

/// Runs a sender against `peer`, which plays the receiver by hand.
Outcome sendAgainst(const std::function<void(int)>& peer, const Bytes& content = tea(),
                    const TransferTimeouts& timeouts = patient())
{
    Sockets sockets = tcpPair();
    std::thread thread([&peer, socket = std::move(sockets.b)] { peer(socket.get()); });
    const Outcome sent = sendBytes(std::move(sockets.a), "tea.txt", content, timeouts);
    thread.join();
    return sent;
}

const RawFrame& greetingFrame()
{
    static const RawFrame raw = encodeFrame({FrameKind::Greeting, TransferStatus::Stored, knownGreeting()});
    return raw;
}

TEST(HostileReceiver, ConfirmationHasToBeProved)
{
    const auto answerWith = [](const RawFrame& answer) {
        return sendAgainst([answer](int fd) {
            sendRaw(fd, greetingFrame());
            receiveRaw(fd, kNever); // everything, until the sender has finished
            sendRaw(fd, answer);
        });
    };
    const Opened opened = openWithKnownKeys(seal(knownHeader(), "tea.txt", tea()));
    const Digest right = receiptProof(knownHeader(), knownGreeting(), opened.summary.lastTag);
    const Outcome good = answerWith(resultFrame(TransferStatus::Stored, right));
    EXPECT_TRUE(good.ok) << good.message;

    Digest wrong = right;
    wrong[31] ^= 1;
    EXPECT_EQ(answerWith(resultFrame(TransferStatus::Stored, wrong)).reason, Reason::Damaged);
    EXPECT_EQ(answerWith(resultFrame(TransferStatus::Stored)).reason, Reason::Damaged);
    EXPECT_EQ(answerWith(resultFrame(TransferStatus::Stored, offerProof(knownHeader(), knownGreeting()))).reason,
              Reason::Damaged)
        << "the sender's own proof sent back";
    RawFrame malformed = resultFrame(TransferStatus::Stored, right);
    malformed[7] = 1;
    EXPECT_EQ(answerWith(malformed).reason, Reason::Damaged);
}

TEST(HostileReceiver, SuccessBeforeTheEndIsNotBelieved)
{
    EXPECT_EQ(sendAgainst([](int fd) {
                  sendRaw(fd, greetingFrame());
                  receiveRaw(fd, 100);
                  sendRaw(fd, resultFrame(TransferStatus::Stored, knownGreeting()));
                  receiveRaw(fd, kNever);
              }, pattern(30'000'000)).reason,
              Reason::Damaged);
}

TEST(HostileReceiver, SilenceAndClosedConnections)
{
    Outcome sent = sendAgainst([](int fd) {
        sendRaw(fd, greetingFrame());
        receiveRaw(fd, kNever);
    });
    EXPECT_EQ(sent.reason, Reason::Network);
    EXPECT_NE(sent.message.find("unknown whether"), std::string::npos) << sent.message;

    sent = sendAgainst([](int fd) {
        sendRaw(fd, greetingFrame());
        receiveRaw(fd, 100); // then closes in the middle
    }, pattern(30'000'000));
    EXPECT_EQ(sent.reason, Reason::Network);
    EXPECT_NE(sent.message.find("before the file was sent completely"), std::string::npos) << sent.message;

    sent = sendAgainst([](int) {});
    EXPECT_EQ(sent.reason, Reason::Network);

    sent = sendAgainst([](int fd) { sendRaw(fd, bytesOf("HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n")); });
    EXPECT_EQ(sent.reason, Reason::Network);
    EXPECT_NE(sent.message.find("not a receiver of this program"), std::string::npos) << sent.message;
}

TEST(HostileReceiver, NothingIsSentBeforeTheGreeting)
{
    TransferTimeouts timeouts = patient();
    timeouts.opening = 100ms;
    Bytes seen;
    const Outcome sent = sendAgainst([&](int fd) { seen = receiveRaw(fd, kNever); }, tea(), timeouts);
    EXPECT_EQ(sent.reason, Reason::TimedOut);
    EXPECT_TRUE(seen.empty());
}

// ---- Time limits ---------------------------------------------------------------------------------------------

TEST(TimeLimit, SilentSender)
{
    const TempDir dir;
    ReceiveSettings settings = receiveSettings();
    settings.timeouts.opening = 100ms;
    Sockets sockets = tcpPair();
    auto receiver = startReceiver(std::move(sockets.b), dir, settings);
    const Bytes answer = receiveRaw(sockets.a.get(), 2 * kFrameSize);
    sockets.a.reset();
    EXPECT_EQ(receiver.get().reason, Reason::TimedOut);
    ASSERT_EQ(answer.size(), 2 * kFrameSize);
    EXPECT_EQ(answer[kFrameSize + 5], static_cast<std::uint8_t>(TransferStatus::Cancelled));
}

TEST(TimeLimit, SilentSenderIsNotWaitedForTwice)
{
    // Somebody else may be in the queue, and gives up if this takes much longer than the time limit.
    const TempDir dir;
    ReceiveSettings settings = receiveSettings();
    settings.timeouts.opening = 100ms;
    settings.timeouts.goodbye = 60s;
    Sockets sockets = tcpPair();
    auto receiver = startReceiver(std::move(sockets.b), dir, settings);
    EXPECT_EQ(receiver.wait_for(20s), std::future_status::ready) << "it waits until the silent side closes";
    const Bytes answer = receiveRaw(sockets.a.get(), 2 * kFrameSize);
    ASSERT_EQ(answer.size(), 2 * kFrameSize) << "the reason still arrives";
    EXPECT_EQ(answer[kFrameSize + 5], static_cast<std::uint8_t>(TransferStatus::Cancelled));
    sockets.a.reset();
    EXPECT_EQ(receiver.get().reason, Reason::TimedOut);
}

TEST(TimeLimit, DataThatIsHereAlreadyIsTakenAfterTheDeadline)
{
    // As after the program was suspended: the time is over, but not because of the other side.
    Sockets sockets = localPair();
    ASSERT_TRUE(sendRaw(sockets.a.get(), bytesOf("abc")));
    Channel channel(std::move(sockets.b));
    const auto past = Clock::now() - 1s;
    Bytes received(3);
    EXPECT_EQ(channel.receive(received, past, "testing"), 3u);
    EXPECT_EQ(textOf(received), "abc");
    EXPECT_EQ(channel.sendUnlessAnswered(bytesOf("defg"), past), Channel::Sent::All);
    EXPECT_EQ(textOf(receiveRaw(sockets.a.get(), 4)), "defg");
    EXPECT_EQ(reasonOf([&] { channel.receive(received, past, "testing"); }), Reason::TimedOut);
}

TEST(TimeLimit, TrickleOfBytesDoesNotKeepTheReceiverBusy)
{
    const TempDir dir;
    ReceiveSettings settings = receiveSettings();
    settings.timeouts.idle = 200ms;
    settings.timeouts.goodbye = 100ms;
    Sockets sockets = tcpPair();
    auto receiver = startReceiver(std::move(sockets.b), dir, settings);
    const Bytes greeting = receiveRaw(sockets.a.get(), kFrameSize);
    Digest value{};
    std::copy(greeting.begin() + 8, greeting.end(), value.begin());
    const Bytes container = seal(knownHeader(), "f", pattern(4096));
    const auto opening = static_cast<std::ptrdiff_t>(kHeaderSize + kSealedMetadataSize);
    ASSERT_TRUE(sendRaw(sockets.a.get(), encodeFrame({FrameKind::Offer, TransferStatus::Stored,
                                                      offerProof(knownHeader(), value)})));
    ASSERT_TRUE(sendRaw(sockets.a.get(), Bytes(container.begin(), container.begin() + opening)));
    // There is always something new, but one chunk would take more than 40 seconds like this.
    std::size_t sent = 0;
    while (receiver.wait_for(10ms) != std::future_status::ready && sent < 3000)
        sendRaw(sockets.a.get(), {&container[static_cast<std::size_t>(opening) + sent++], 1});
    EXPECT_EQ(receiver.get().reason, Reason::TimedOut);
    EXPECT_LT(sent, 3000u);
    EXPECT_TRUE(dir.names().empty());
}

TEST(TimeLimit, ReceiverThatDoesNotReadOrAnswer)
{
    std::promise<void> done;
    const std::shared_future<void> finished = done.get_future().share();
    TransferTimeouts timeouts = patient();
    timeouts.idle = 200ms;
    timeouts.result = 200ms;
    const auto stubborn = [&](int fd) {
        sendRaw(fd, greetingFrame());
        finished.wait();
    };
    Sockets sockets = tcpPair();
    std::thread peer([&, socket = std::move(sockets.b)] { stubborn(socket.get()); });
    Outcome sent = sendBytes(std::move(sockets.a), "f", pattern(30'000'000), timeouts);
    EXPECT_EQ(sent.reason, Reason::TimedOut);
    EXPECT_NE(sent.message.find("does not take the data"), std::string::npos) << sent.message;

    Sockets second = tcpPair();
    std::thread secondPeer([&, socket = std::move(second.b)] { stubborn(socket.get()); });
    sent = sendBytes(std::move(second.a), "f", tea(), timeouts);
    EXPECT_EQ(sent.reason, Reason::TimedOut);
    EXPECT_NE(sent.message.find("unknown whether"), std::string::npos) << sent.message;
    done.set_value();
    peer.join();
    secondPeer.join();
}

// ---- Random damage on the way --------------------------------------------------------------------------------

TEST(Fuzz, DamagedStreamsNeverProduceAFile)
{
    std::mt19937 random(4711);
    const Bytes container = seal(knownHeader(), "f", pattern(5000));
    const TempDir dir;
    ReceiveSettings settings = receiveSettings();
    settings.timeouts.goodbye = 1s;
    for (int round = 0; round < 400; ++round) {
        Sockets sockets = localPair();
        auto receiver = startReceiver(std::move(sockets.b), dir, settings);
        const Bytes greeting = receiveRaw(sockets.a.get(), kFrameSize);
        Digest value{};
        std::copy(greeting.begin() + 8, greeting.end(), value.begin());
        const RawFrame offer = encodeFrame({FrameKind::Offer, TransferStatus::Stored, offerProof(knownHeader(), value)});
        Bytes stream(offer.begin(), offer.end());
        stream.insert(stream.end(), container.begin(), container.end());
        // Half of the changes hit the first 500 bytes, where the structure is.
        const std::size_t at = random() % (random() % 2 == 0 ? 500 : stream.size());
        if (random() % 4 == 0)
            stream.resize(at);
        else
            stream[at] ^= static_cast<std::uint8_t>(1 + random() % 255);
        sendRaw(sockets.a.get(), stream);
        ::shutdown(sockets.a.get(), SHUT_WR);
        receiveRaw(sockets.a.get(), kFrameSize);
        sockets.a.reset();
        ASSERT_FALSE(receiver.get().ok) << round;
        ASSERT_TRUE(dir.names().empty()) << round;
    }
}

} // namespace
} // namespace filelock::test
