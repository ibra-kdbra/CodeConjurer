#include "commands.hpp"

#include "password.hpp"
#include "sockets.hpp"

#include "filelock/container.hpp"
#include "filelock/legacy.hpp"
#include "filelock/names.hpp"
#include "filelock/transfer.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace filelock::app {
namespace {

constexpr std::uint64_t kMiB = std::uint64_t{1} << 20;
constexpr std::uint64_t kDefaultReceiveLimit = std::uint64_t{16} << 30;
constexpr int kMaxWrongPasswords = 10;
constexpr std::string_view kSuffix = ".fls";
constexpr std::string_view kLegacySuffix = ".ufsec";

std::string quoted(const std::string& name) { return "\"" + printable(name) + "\""; }

std::string byteCount(std::uint64_t bytes) { return std::to_string(bytes) + (bytes == 1 ? " byte" : " bytes"); }

InputFile openInput(const Options& options, const SignalGate& gate)
{
    return options.input == "-" ? InputFile::standardInput(gate.interrupt())
                                : InputFile::open(options.input, gate.interrupt());
}

/// Where the result goes, checked as far as possible before the user has to type anything.
struct Target {
    OutputDirectory directory;
    std::string path; // for messages
    std::string name;
};

Target prepareTarget(const std::string& path, const InputFile& input, const Options& options, const SignalGate& gate)
{
    const SplitPath split = splitPath(path);
    if (const auto problem = componentProblem(split.name))
        throw Failure(Reason::Usage, "the output " + quoted(path) + " cannot be used: " + *problem);
    Target target{OutputDirectory::open(split.directory, gate.interrupt()), path, split.name};
    target.directory.requireFree(target.name, options.force);
    if (target.directory.leadsTo(target.name, input.identity()))
        throw Failure(Reason::Usage, "input and output are the same file");
    target.directory.requireWritable();
    return target;
}

std::string outputWithoutSuffix(const Options& options, std::string_view suffix)
{
    const std::string& in = options.input;
    const std::string name = splitPath(in).name;
    if (name.size() <= suffix.size() || name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0)
        throw Failure(Reason::Usage, "the input name does not end in " + std::string(suffix) +
                                         ", so the output needs a name: use -o");
    return in.substr(0, in.size() - suffix.size());
}

PasswordRequest passwordRequest(const Options& options, std::string prompt, bool confirm)
{
    PasswordRequest request;
    request.file = options.passwordFile;
    request.descriptor = options.passwordFd;
    request.prompt = std::move(prompt);
    request.confirm = confirm;
    return request;
}

/// One source for both would take the password out of the data, or put it into the container, depending on what the
/// source is. Compares what is behind the names, because /dev/stdin and the like lead to it as well.
void requireSeparatePassword(const Options& options, const InputFile& input)
{
    struct stat status{};
    const bool found = options.passwordFile ? ::stat(options.passwordFile->c_str(), &status) == 0
                                            : options.passwordFd && ::fstat(*options.passwordFd, &status) == 0;
    if (found && FileIdentity{status.st_dev, status.st_ino} == input.identity())
        throw Failure(Reason::Usage, "the password and the data cannot come from the same source");
}

KeyedHeader createHeader(const Options& options, const SecretBytes& password, Console& console)
{
    WriteSettings settings;
    settings.cost.log2N = options.kdfCost;
    const std::uint64_t needed = settings.cost.memory();
    if (needed > ReadLimits().maxKdfMemory)
        console.warning("reading this container needs " + std::to_string(needed / kMiB) +
                        " MiB of memory; the reader has to allow that with --max-kdf-memory " +
                        std::to_string(needed / kMiB));
    return KeyedHeader::create(password, settings);
}

Metadata metadataFor(const Options& options, const InputFile& input)
{
    Metadata metadata;
    if (options.input != "-")
        metadata.name = splitPath(options.input).name;
    metadata.size = input.size();
    return metadata;
}

ReadLimits limitsFrom(const Options& options, std::uint64_t defaultSize)
{
    ReadLimits limits;
    limits.maxKdfMemory = options.maxKdfMemoryMiB * kMiB;
    limits.maxContent = options.maxSize.value_or(defaultSize);
    return limits;
}

void encrypt(const Options& options, const SignalGate& gate, Console& console)
{
    InputFile input = openInput(options, gate);
    if (options.input == "-" && !options.output)
        throw Failure(Reason::Usage, "standard input has no name, so the output needs one: use -o");
    requireSeparatePassword(options, input);
    const Target target =
        prepareTarget(options.output.value_or(options.input + std::string(kSuffix)), input, options, gate);

    const SecretBytes password =
        readPassword(passwordRequest(options, "Password for " + quoted(target.path) + ": ", true), gate, console);
    const KeyedHeader header = createHeader(options, password, console);
    PendingFile file = target.directory.createPending();
    const ContentSummary summary = sealContainer(header, metadataFor(options, input), input, file,
                                                 console.progress("encrypting", input.size()));
    file.commit(target.name, options.force);
    console.info("encrypted " + byteCount(summary.bytes) + " into " + quoted(target.path));
}

/// Reads the header of a local container. Whatever goes wrong here is explained in more detail than the library can,
/// because there is a user who can do something about it.
RawHeader readHeader(InputFile& input)
{
    RawHeader raw{};
    const std::size_t got = input.read(raw);
    if (!hasMagic(ByteView(raw).part(0, got))) {
        std::string message = input.name() + " is not a container of this program";
        LegacyPrefix start{};
        std::copy_n(raw.begin(), start.size(), start.begin());
        if (got >= start.size() && looksLegacy(start, input.size().value_or(0)))
            message += "; it looks like a file of the old format, for which there is \"decrypt --legacy\"";
        throw Failure(Reason::Unsupported, message);
    }
    if (got != raw.size())
        throw Failure(Reason::Damaged, input.name() + " ends within the header; it was cut off");
    return raw;
}

void requireAffordable(const HeaderFields& fields, const ReadLimits& limits)
{
    const std::uint64_t needed = (fields.cost.memory() + kMiB - 1) / kMiB;
    if (fields.cost.memory() > limits.maxKdfMemory)
        throw Failure(Reason::Unsupported, "deriving the key needs " + std::to_string(needed) +
                                               " MiB of memory; if you trust the origin of the file, allow that with "
                                               "--max-kdf-memory " +
                                               std::to_string(needed));
}

void decrypt(const Options& options, const SignalGate& gate, Console& console)
{
    InputFile input = openInput(options, gate);
    const ReadLimits limits = limitsFrom(options, ReadLimits::kNoSizeLimit);
    const RawHeader raw = readHeader(input);
    ReadLimits anyMemory = limits;
    anyMemory.maxKdfMemory = ~std::uint64_t{0};
    requireAffordable(decodeHeader(raw, anyMemory), limits);

    if (options.input == "-" && !options.output)
        throw Failure(Reason::Usage, "standard input has no name, so the output needs one: use -o");
    requireSeparatePassword(options, input);
    const Target target =
        prepareTarget(options.output ? *options.output : outputWithoutSuffix(options, kSuffix), input, options, gate);

    const SecretBytes password = readPassword(
        passwordRequest(options, "Password for " + quoted(options.input) + ": ", false), gate, console);
    const KeyedHeader header = KeyedHeader::unlock(raw, password, limits);
    ContainerReader reader(header, limits);
    const Metadata metadata = reader.readMetadata(input);
    if (metadata.size)
        target.directory.requireSpace(*metadata.size);
    PendingFile file = target.directory.createPending();
    const ContentSummary summary =
        reader.readContent(input, file, console.progress("decrypting", metadata.size));
    file.commit(target.name, options.force);
    console.info("verified and decrypted " + byteCount(summary.bytes) + " into " + quoted(target.path));
}

void decryptLegacy(const Options& options, const SignalGate& gate, Console& console)
{
    console.warning("the old format has no real protection against changes and a weak key derivation; "
                    "encrypt the file again with \"filelock encrypt\" and delete the old one");
    InputFile input = InputFile::open(options.input, gate.interrupt());
    LegacyReader reader(input);
    requireSeparatePassword(options, input);
    if (options.maxSize && reader.contentSize() > *options.maxSize)
        throw Failure(Reason::TooLarge, "the content has " + byteCount(reader.contentSize()) +
                                            ", more than the accepted " + std::to_string(*options.maxSize));
    const Target target = prepareTarget(options.output ? *options.output : outputWithoutSuffix(options, kLegacySuffix),
                                        input, options, gate);

    PasswordRequest request = passwordRequest(options, "Password for " + quoted(options.input) + ": ", false);
    request.allowEmpty = true;
    const SecretBytes typed = readPassword(request, gate, console);
    const LegacyPassword password = legacyPassword(typed);
    if (password.shortened)
        console.notice("the old format uses only the first word of a password; the rest and the white space were "
                       "left out");
    target.directory.requireSpace(reader.contentSize());
    PendingFile file = target.directory.createPending();
    reader.readContent(password.effective, file, console.progress("decrypting", reader.contentSize()));
    file.commit(target.name, options.force);
    console.info("decrypted " + byteCount(reader.contentSize()) + " into " + quoted(target.path));
}

/// Everything follows from the limit for one chunk, so that one option is enough.
TransferTimeouts timeoutsFrom(const Options& options)
{
    const Milliseconds idle(std::uint64_t{options.timeoutSeconds} * 1000);
    TransferTimeouts timeouts;
    timeouts.opening = std::min(timeouts.opening, idle);
    timeouts.idle = idle;
    timeouts.result = 2 * idle;
    timeouts.goodbye = std::min(timeouts.goodbye, idle);
    return timeouts;
}

void send(const Options& options, const SignalGate& gate, Console& console)
{
    InputFile input = openInput(options, gate);
    requireSeparatePassword(options, input);
    const Metadata metadata = metadataFor(options, input);
    if (const auto problem = offeredNameProblem(metadata.name))
        console.warning("the receiver will refuse the name " + quoted(metadata.name) + " (" + *problem +
                        ") unless it was started with -o");
    const TransferTimeouts timeouts = timeoutsFrom(options);

    const SecretBytes password = readPassword(
        passwordRequest(options, "Password for sending " + quoted(options.input) + ": ", true), gate, console);
    // Derive the key first: the receiver should not have to wait for that.
    const KeyedHeader header = createHeader(options, password, console);
    Connection connection =
        connectTo(options.host, options.port, std::min(Milliseconds(10'000), timeouts.idle), gate);
    console.info("connected to " + connection.peer);
    Channel channel(std::move(connection.socket), gate.interrupt());
    const ContentSummary summary =
        sendContainer(channel, header, metadata, input, timeouts, console.progress("sending", metadata.size));
    console.info("sent " + byteCount(summary.bytes) + "; the receiver has verified and stored the file");
}

/// Whether the receiver should stop after this failure. It should if the sender was genuine and the obstacle is on
/// this side, where waiting does not remove it.
bool isFinal(const ReceiveFailure& failure)
{
    switch (failure.reason()) {
    case Reason::System:
    case Reason::BadName:
    case Reason::Exists:
    case Reason::TooLarge: return failure.senderIsGenuine();
    case Reason::Interrupted: return true;
    default: return false;
    }
}

void receive(const Options& options, const SignalGate& gate, Console& console)
{
    const OutputDirectory directory = OutputDirectory::open(options.directory, gate.interrupt());
    if (options.output)
        directory.requireFree(*options.output, options.force);
    directory.requireWritable();

    ReceiveSettings settings;
    settings.limits = limitsFrom(options, kDefaultReceiveLimit);
    settings.name = options.output;
    settings.replace = options.force;
    settings.timeouts = timeoutsFrom(options);

    const SecretBytes password =
        readPassword(passwordRequest(options, "Password for receiving: ", false), gate, console);
    const Listener listener = Listener::open(options.bindAddress, options.port);
    console.notice("listening on " + listener.localAddress() +
                   (options.bindAddress ? "" : " (all addresses of this computer)"));
    std::optional<Clock::time_point> until;
    if (options.waitSeconds)
        until = Clock::now() + std::chrono::seconds(*options.waitSeconds);

    for (int wrongPasswords = 0;;) {
        Connection connection = listener.accept(until, gate.interrupt());
        try {
            Channel channel(std::move(connection.socket), gate.interrupt());
            const ReceivedFile file =
                receiveContainer(channel, password, directory, settings, console.progress("receiving", {}));
            console.info("received and verified " + byteCount(file.bytes) + " from " + connection.peer +
                         ", stored as " + quoted(file.name));
            if (!file.senderInformed)
                console.warning("the connection broke before the sender could be told that the file is stored");
            return;
        } catch (const ReceiveFailure& failure) {
            if (isFinal(failure))
                throw;
            console.notice(connection.peer + ": " + failure.what());
            if (failure.reason() == Reason::WrongKey && ++wrongPasswords == kMaxWrongPasswords)
                throw Failure(Reason::WrongKey, "giving up after " + std::to_string(kMaxWrongPasswords) +
                                                    " connections with a wrong password");
        }
    }
}

void info(const Options& options, const SignalGate& gate)
{
    InputFile input = openInput(options, gate);
    const RawHeader raw = readHeader(input);
    ReadLimits limits;
    const std::uint64_t defaultMemory = limits.maxKdfMemory;
    limits.maxKdfMemory = ~std::uint64_t{0};
    const HeaderFields fields = decodeHeader(raw, limits);

    const std::uint64_t memory = fields.cost.memory();
    std::string text = "format            version " + std::to_string(kFormatVersion) + "\n" +
                       "key derivation    scrypt, N = 2^" + std::to_string(fields.cost.log2N) +
                       ", r = " + std::to_string(fields.cost.r) + ", p = " + std::to_string(fields.cost.p) + ", " +
                       std::to_string((memory + kMiB - 1) / kMiB) + " MiB of memory" +
                       (memory > defaultMemory ? " (more than the default limit)" : "") + "\n" +
                       "encryption        AES-256-GCM, chunks of " + std::to_string(fields.chunkSize()) + " bytes\n" +
                       "salt              " + toHex(fields.salt) + "\n" + "nonce prefix      " +
                       toHex(fields.noncePrefix) + "\n";
    if (input.isRegular()) {
        const std::uint64_t size = input.size().value_or(0);
        const auto content = contentSize(size, fields.chunkSize());
        text += "container size    " + byteCount(size) + "\n" + "content size      " +
                (content ? byteCount(*content) + ", if nothing is missing"
                         : std::string("unknown; the container is incomplete or damaged")) +
                "\n";
    }
    text += "Nothing was verified: these fields can be read, and changed, without the password.\n";
    if (std::fputs(text.c_str(), stdout) < 0 || std::fflush(stdout) != 0)
        throwSystem("cannot write to standard output", errno);
}

} // namespace

void runCommand(const Options& options, const SignalGate& gate, Console& console)
{
    switch (options.command) {
    case Command::Encrypt: return encrypt(options, gate, console);
    case Command::Decrypt: return options.legacy ? decryptLegacy(options, gate, console) : decrypt(options, gate, console);
    case Command::Send: return send(options, gate, console);
    case Command::Receive: return receive(options, gate, console);
    case Command::Info: return info(options, gate);
    case Command::Help:
    case Command::Version: return;
    }
}

int exitCodeFor(Reason reason)
{
    switch (reason) {
    case Reason::System: return 1;
    case Reason::Usage: return 2;
    case Reason::WrongKey:
    case Reason::Damaged:
    case Reason::Unsupported:
    case Reason::TooLarge:
    case Reason::BadName: return 3;
    case Reason::Exists: return 4;
    case Reason::Network:
    case Reason::TimedOut: return 5;
    case Reason::PeerReported: return 6;
    case Reason::Interrupted: break;
    }
    return 1;
}

} // namespace filelock::app
