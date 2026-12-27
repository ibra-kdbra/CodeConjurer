// What happens when the system or OpenSSL fails in ways that a test cannot bring about from outside. The linker leads the
// calls listed in CMakeLists.txt through the functions below, which fail on request.
#include "support.hpp"

#include "filelock/transfer.hpp"

#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <functional>
#include <future>

namespace {

struct Faults {
    int fsyncFile = 0; // values of errno
    int fsyncDirectory = 0;
    int fdatasync = 0;
    int close = 0;
    int rename = 0;
    int stopAfterRename = -1; // an event that is raised as soon as a file has its final name
    bool random = false;
    bool shortCalls = false; // read and write handle a few bytes only, and are interrupted every other time
};
Faults faults;
bool interruptNext = false;

int failWith(int error)
{
    errno = error;
    return -1;
}

bool isDirectory(int fd)
{
    struct stat status{};
    return ::fstat(fd, &status) == 0 && S_ISDIR(status.st_mode);
}

/// Shortens `size`, or returns true if the call is to be interrupted.
bool disturb(std::size_t& size)
{
    if (!faults.shortCalls)
        return false;
    size = std::min<std::size_t>(size, 701);
    interruptNext = !interruptNext;
    return interruptNext;
}

} // namespace

extern "C" {
int __real_fsync(int fd);
int __real_fdatasync(int fd);
int __real_close(int fd);
int __real_renameat2(int from, const char* old, int to, const char* name, unsigned flags);
ssize_t __real_read(int fd, void* data, std::size_t size);
ssize_t __real_write(int fd, const void* data, std::size_t size);
int __real_RAND_bytes(unsigned char* data, int size);

int __wrap_fsync(int fd)
{
    const int error = isDirectory(fd) ? faults.fsyncDirectory : faults.fsyncFile;
    return error != 0 ? failWith(error) : __real_fsync(fd);
}
int __wrap_fdatasync(int fd) { return faults.fdatasync != 0 ? failWith(faults.fdatasync) : __real_fdatasync(fd); }
int __wrap_close(int fd)
{
    const int result = __real_close(fd); // the descriptor is gone in any case, as on Linux
    return faults.close != 0 ? failWith(faults.close) : result;
}
int __wrap_renameat2(int from, const char* old, int to, const char* name, unsigned flags)
{
    if (faults.rename != 0)
        return failWith(faults.rename);
    const int result = __real_renameat2(from, old, to, name, flags);
    if (faults.stopAfterRename >= 0)
        ::eventfd_write(faults.stopAfterRename, 1);
    return result;
}
ssize_t __wrap_read(int fd, void* data, std::size_t size)
{
    return disturb(size) ? failWith(EINTR) : __real_read(fd, data, size);
}
ssize_t __wrap_write(int fd, const void* data, std::size_t size)
{
    return disturb(size) ? failWith(EINTR) : __real_write(fd, data, size);
}
int __wrap_RAND_bytes(unsigned char* data, int size) { return faults.random ? 0 : __real_RAND_bytes(data, size); }
}

namespace filelock::test {
namespace {

struct FailingCalls : testing::Test {
    ~FailingCalls() override { faults = {}; }

    /// Writes and commits a file "f" while `fault` is in force.
    Reason commitWith(const std::function<void()>& fault, std::string* message = nullptr)
    {
        return reasonOf([&] {
            PendingFile file = OutputDirectory::open(dir.path()).createPending();
            file.write(pattern(1000));
            fault();
            file.commit("f", false);
        }, message);
    }
    TempDir dir;
};

TEST_F(FailingCalls, ContentThatDoesNotReachTheDisk)
{
    EXPECT_EQ(commitWith([] { faults.fsyncFile = EIO; }), Reason::System);
    faults = {};
    EXPECT_TRUE(dir.names().empty());
    EXPECT_EQ(commitWith([] { faults.close = EDQUOT; }), Reason::System) << "some file systems report errors only here";
    faults = {};
    EXPECT_TRUE(dir.names().empty());
}

TEST_F(FailingCalls, SyncWhileWriting)
{
    faults.fdatasync = EIO;
    const Bytes block(std::size_t{1} << 20);
    PendingFile file = OutputDirectory::open(dir.path()).createPending();
    for (int i = 0; i < 65; ++i) // not asked for, so nothing to fail
        file.write(block);
    file.syncWhileWriting(true);
    EXPECT_EQ(reasonOf([&] { file.write(block); }), Reason::System);
}

TEST_F(FailingCalls, DirectoryThatCannotBeSynced)
{
    // The file is there and complete, but might not survive a power failure. That is neither success nor "nothing".
    std::string message;
    EXPECT_EQ(commitWith([] { faults.fsyncDirectory = EIO; }, &message), Reason::System);
    EXPECT_NE(message.find("is complete, but"), std::string::npos) << message;
    EXPECT_EQ(readFile(dir / "f"), pattern(1000));

    // Some file systems do not offer it at all.
    faults.fsyncDirectory = EINVAL;
    PendingFile file = OutputDirectory::open(dir.path()).createPending();
    EXPECT_NO_THROW(file.commit("g", false));
}

TEST_F(FailingCalls, FileSystemWithoutTheSafeRename)
{
    faults.rename = EINVAL;
    PendingFile file = OutputDirectory::open(dir.path()).createPending();
    EXPECT_NO_THROW(file.commit("f", false));
    EXPECT_EQ(dir.names(), std::set<std::string>{"f"});
    EXPECT_EQ(commitWith([] {}), Reason::Exists);

    ::unlink((dir / "f").c_str());
    EXPECT_EQ(commitWith([] { faults.rename = EACCES; }), Reason::System);
    EXPECT_TRUE(dir.names().empty());
}

TEST_F(FailingCalls, StopRequestAfterStoringIsTooLateForAFailure)
{
    // The file is there, so both sides have to say so.
    const UniqueFd event(::eventfd(0, EFD_CLOEXEC));
    int fds[2];
    ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds), 0);
    faults.stopAfterRename = event.get();
    auto receiver = std::async(std::launch::async, [&, socket = UniqueFd(fds[1])]() mutable {
        Channel channel(std::move(socket), Interrupt(event.get()));
        ReceiveSettings settings;
        settings.limits = testLimits();
        return receiveContainer(channel, secret(kPassword), OutputDirectory::open(dir.path()), settings);
    });
    Channel channel{UniqueFd(fds[0])};
    const Bytes content = pattern(9000);
    MemorySource source(content);
    EXPECT_NO_THROW(sendContainer(channel, knownHeader(), {"f", content.size()}, source, TransferTimeouts()));
    EXPECT_TRUE(receiver.get().senderInformed);
    EXPECT_TRUE(Interrupt(event.get()).raised());
    EXPECT_EQ(readFile(dir / "f"), content);
}

TEST_F(FailingCalls, NoRandomNumbersNoOutput)
{
    faults.random = true;
    EXPECT_EQ(reasonOf([] { KeyedHeader::create(secret("p"), testSettings()); }), Reason::System);
    EXPECT_EQ(reasonOf([&] { OutputDirectory::open(dir.path()).createPending(); }), Reason::System);
    EXPECT_TRUE(dir.names().empty());
}

TEST_F(FailingCalls, ShortAndInterruptedReadsAndWrites)
{
    writeFile(dir / "in", pattern(20000));
    faults.shortCalls = true;
    {
        InputFile input = InputFile::open(dir / "in");
        PendingFile file = OutputDirectory::open(dir.path()).createPending();
        sealContainer(knownHeader(), {"in", input.size()}, input, file);
        file.commit("c", false);
    }
    faults = {};
    EXPECT_EQ(readFile(dir / "c"), seal(knownHeader(), "in", pattern(20000)));
}

} // namespace
} // namespace filelock::test
