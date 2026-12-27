#include "publish.hpp"
#include "support.hpp"

#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <unistd.h>

#include <thread>

namespace filelock::test {
namespace {

mode_t modeOf(const std::string& path)
{
    struct stat status{};
    EXPECT_EQ(::stat(path.c_str(), &status), 0);
    return status.st_mode & 07777;
}

Bytes readAll(InputFile& input)
{
    Bytes all;
    Bytes block(1000);
    for (;;) {
        const std::size_t got = input.read(block);
        all.insert(all.end(), block.begin(), block.begin() + static_cast<std::ptrdiff_t>(got));
        if (got < block.size())
            return all;
    }
}

TEST(PendingFile, AppearsOnlyWithCommit)
{
    const TempDir dir;
    const OutputDirectory directory = OutputDirectory::open(dir.path());
    PendingFile file = directory.createPending();
    file.write(bytesOf("one "));
    file.write(bytesOf("two"));
    ASSERT_EQ(dir.names().size(), 1u);
    EXPECT_EQ(dir.names().begin()->rfind(".filelock-", 0), 0u) << "only under its temporary name";
    file.commit("result", false);
    EXPECT_EQ(dir.names(), std::set<std::string>{"result"});
    EXPECT_EQ(textOf(readFile(dir / "result")), "one two");
}

TEST(PendingFile, DisappearsWithoutCommit)
{
    const TempDir dir;
    const OutputDirectory directory = OutputDirectory::open(dir.path());
    {
        PendingFile file = directory.createPending();
        file.write(bytesOf("secret"));
        PendingFile moved = std::move(file);
        EXPECT_EQ(dir.names().size(), 1u);
    }
    EXPECT_TRUE(dir.names().empty());
}

TEST(PendingFile, ModeDoesNotDependOnUmask)
{
    const TempDir dir;
    const OutputDirectory directory = OutputDirectory::open(dir.path());
    for (const mode_t mask : {0, 022, 0777}) {
        const mode_t before = ::umask(mask);
        PendingFile file = directory.createPending();
        ::umask(before);
        EXPECT_EQ(modeOf(dir / *dir.names().begin()), 0600u) << "already while it is being written";
        file.commit("f", true);
        EXPECT_EQ(modeOf(dir / "f"), 0600u);
        ::unlink((dir / "f").c_str());
    }
}

TEST(PendingFile, NameThatAppearsInTheMeantimeIsKept)
{
    const TempDir dir;
    const OutputDirectory directory = OutputDirectory::open(dir.path());
    PendingFile file = directory.createPending();
    file.write(bytesOf("new"));
    EXPECT_NO_THROW(directory.requireFree("f", false));
    writeFile(dir / "f", bytesOf("old"));
    EXPECT_EQ(reasonOf([&] { file.commit("f", false); }), Reason::Exists);
    EXPECT_EQ(textOf(readFile(dir / "f")), "old");
}

TEST(PendingFile, StopRequestBeforeTheLastStep)
{
    const TempDir dir;
    const UniqueFd event(::eventfd(0, EFD_CLOEXEC));
    {
        const OutputDirectory directory = OutputDirectory::open(dir.path(), Interrupt(event.get()));
        PendingFile file = directory.createPending();
        file.write(bytesOf("x"));
        ASSERT_EQ(::eventfd_write(event.get(), 1), 0);
        EXPECT_EQ(reasonOf([&] { file.write(bytesOf("y")); }), Reason::Interrupted);
        EXPECT_EQ(reasonOf([&] { file.commit("f", false); }), Reason::Interrupted);
    }
    EXPECT_TRUE(dir.names().empty());
}

TEST(Publish, BothWaysRefuseToReplace)
{
    for (const PublishStep step : {PublishStep::Rename, PublishStep::Link}) {
        const TempDir dir;
        const UniqueFd fd(::open(dir.path().c_str(), O_RDONLY | O_DIRECTORY));
        writeFile(dir / "t", bytesOf("new"));
        writeFile(dir / "taken", bytesOf("old"));
        ASSERT_EQ(::symlink("nowhere", (dir / "link").c_str()), 0);
        EXPECT_EQ(publish(fd.get(), "t", "taken", false, step), EEXIST);
        EXPECT_EQ(publish(fd.get(), "t", "link", false, step), EEXIST);
        EXPECT_EQ(publish(fd.get(), "t", "free", false, step), 0);
        EXPECT_EQ(dir.names(), (std::set<std::string>{"free", "link", "taken"}));
        EXPECT_EQ(textOf(readFile(dir / "free")), "new");
        EXPECT_EQ(textOf(readFile(dir / "taken")), "old");
    }
}

TEST(OutputDirectory, AnyEntryCountsAsExisting)
{
    const TempDir dir;
    const OutputDirectory directory = OutputDirectory::open(dir.path());
    writeFile(dir / "file", {});
    ASSERT_EQ(::mkdir((dir / "directory").c_str(), 0700), 0);
    ASSERT_EQ(::symlink("nowhere", (dir / "dangling").c_str()), 0);
    ASSERT_EQ(::mkfifo((dir / "pipe").c_str(), 0600), 0);
    writeFile(dir / "unreadable", {});
    ASSERT_EQ(::chmod((dir / "unreadable").c_str(), 0), 0);
    for (const char* name : {"file", "directory", "dangling", "pipe", "unreadable"})
        EXPECT_EQ(reasonOf([&] { directory.requireFree(name, false); }), Reason::Exists) << name;
    EXPECT_NO_THROW(directory.requireFree("free", false));
    EXPECT_NO_THROW(directory.requireFree("dangling", true));
    EXPECT_NO_THROW(directory.requireFree("file", true));
    for (const char* name : {"directory", "pipe"})
        EXPECT_EQ(reasonOf([&] { directory.requireFree(name, true); }), Reason::Exists)
            << name << " is not replaced by force either";
}

TEST(OutputDirectory, ReplacingALinkLeavesItsTargetAlone)
{
    const TempDir dir;
    writeFile(dir / "target", bytesOf("untouched"));
    ASSERT_EQ(::symlink("target", (dir / "link").c_str()), 0);
    PendingFile file = OutputDirectory::open(dir.path()).createPending();
    file.write(bytesOf("new"));
    file.commit("link", true);
    EXPECT_EQ(textOf(readFile(dir / "target")), "untouched");
    EXPECT_EQ(textOf(readFile(dir / "link")), "new");
    struct stat status{};
    ASSERT_EQ(::lstat((dir / "link").c_str(), &status), 0);
    EXPECT_TRUE(S_ISREG(status.st_mode));
}

TEST(OutputDirectory, StaysTheSameWhenItsPathIsExchanged)
{
    const TempDir dir;
    ASSERT_EQ(::mkdir((dir / "in").c_str(), 0700), 0);
    const OutputDirectory directory = OutputDirectory::open(dir / "in");
    ASSERT_EQ(::rename((dir / "in").c_str(), (dir / "moved").c_str()), 0);
    ASSERT_EQ(::mkdir((dir / "in").c_str(), 0700), 0);
    directory.createPending().commit("f", false);
    EXPECT_TRUE(exists(dir / "moved/f"));
    EXPECT_FALSE(exists(dir / "in/f"));
}

TEST(OutputDirectory, KnowsTheInputUnderEveryName)
{
    const TempDir dir;
    writeFile(dir / "a", bytesOf("x"));
    writeFile(dir / "b", bytesOf("x"));
    ASSERT_EQ(::symlink("a", (dir / "symbolic").c_str()), 0);
    ASSERT_EQ(::link((dir / "a").c_str(), (dir / "hard").c_str()), 0);
    const OutputDirectory directory = OutputDirectory::open(dir.path());
    const FileIdentity a = InputFile::open(dir / "a").identity();
    EXPECT_TRUE(directory.leadsTo("a", a));
    EXPECT_TRUE(directory.leadsTo("symbolic", a));
    EXPECT_TRUE(directory.leadsTo("hard", a));
    EXPECT_FALSE(directory.leadsTo("b", a));
    EXPECT_FALSE(directory.leadsTo("missing", a));
}

TEST(OutputDirectory, FreeSpaceAndMissingDirectory)
{
    const TempDir dir;
    const OutputDirectory directory = OutputDirectory::open(dir.path());
    EXPECT_NO_THROW(directory.requireSpace(1));
    EXPECT_EQ(reasonOf([&] { directory.requireSpace(std::uint64_t{1} << 62); }), Reason::System);
    EXPECT_EQ(reasonOf([&] { OutputDirectory::open(dir / "missing"); }), Reason::System);
    writeFile(dir / "file", {});
    EXPECT_EQ(reasonOf([&] { OutputDirectory::open(dir / "file"); }), Reason::System);
}

TEST(InputFile, RegularFile)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(12345));
    InputFile input = InputFile::open(dir / "f");
    EXPECT_TRUE(input.isRegular());
    EXPECT_EQ(input.size(), 12345u);
    EXPECT_EQ(readAll(input), pattern(12345));
}

TEST(InputFile, StandardInputInTheMiddleOfAFile)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(5000));
    const UniqueFd file(::open((dir / "f").c_str(), O_RDONLY | O_CLOEXEC));
    const UniqueFd before(::fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 3));
    ASSERT_EQ(::dup2(file.get(), STDIN_FILENO), STDIN_FILENO);
    for (const off_t position : {0, 1234, 5000, 6000}) {
        ASSERT_EQ(::lseek(file.get(), position, SEEK_SET), position);
        InputFile input = InputFile::standardInput();
        const std::size_t left = position < 5000 ? static_cast<std::size_t>(5000 - position) : 0;
        EXPECT_EQ(input.size(), left == 0 ? std::nullopt : std::optional<std::uint64_t>(left));
        EXPECT_EQ(readAll(input).size(), left) << position;
    }
    if (before)
        ::dup2(before.get(), STDIN_FILENO);
    else
        ::close(STDIN_FILENO);
}

TEST(InputFile, ChangesWhileReadingAreNoticed)
{
    const TempDir dir;
    const auto change = [&](int how) {
        const std::string path = dir / "f";
        writeFile(path, pattern(5000));
        InputFile input = InputFile::open(path);
        Bytes first(1000);
        EXPECT_EQ(input.read(first), first.size());
        const UniqueFd fd(::open(path.c_str(), O_WRONLY));
        const timespec times[2] = {{1, 0}, {1, 0}};
        switch (how) {
        case 0: EXPECT_EQ(::ftruncate(fd.get(), 3000), 0); break;
        case 1: EXPECT_EQ(::ftruncate(fd.get(), 7000), 0); break;
        case 2: // another content of the same size; the time is set by hand so that the test does not race with it
            EXPECT_EQ(::pwrite(fd.get(), "x", 1, 4000), 1);
            EXPECT_EQ(::futimens(fd.get(), times), 0);
            break;
        }
        readAll(input);
    };
    for (const int how : {0, 1, 2})
        EXPECT_EQ(reasonOf([&] { change(how); }), Reason::System) << how;
}

TEST(InputFile, ProcFileThatClaimsToBeEmpty)
{
    InputFile input = InputFile::open("/proc/version");
    EXPECT_EQ(input.size(), std::nullopt);
    EXPECT_GT(readAll(input).size(), 10u);
}

TEST(InputFile, NamedPipeWaitsForItsWriter)
{
    const TempDir dir;
    ASSERT_EQ(::mkfifo((dir / "pipe").c_str(), 0600), 0);
    InputFile input = InputFile::open(dir / "pipe"); // must not block although nobody writes yet
    EXPECT_FALSE(input.isRegular());
    std::thread writer([&] { writeFile(dir / "pipe", pattern(200000)); });
    EXPECT_EQ(readAll(input), pattern(200000));
    writer.join();
}

TEST(InputFile, StopRequestEndsWaitingForAPipe)
{
    const TempDir dir;
    ASSERT_EQ(::mkfifo((dir / "pipe").c_str(), 0600), 0);
    const UniqueFd event(::eventfd(0, EFD_CLOEXEC));
    InputFile input = InputFile::open(dir / "pipe", Interrupt(event.get()));
    std::thread stopper([&] { EXPECT_EQ(::eventfd_write(event.get(), 1), 0); });
    EXPECT_EQ(reasonOf([&] { readAll(input); }), Reason::Interrupted);
    stopper.join();
}

TEST(InputFile, MissingAndDirectory)
{
    const TempDir dir;
    EXPECT_EQ(reasonOf([&] { InputFile::open(dir / "missing"); }), Reason::System);
    EXPECT_EQ(reasonOf([&] { InputFile::open(dir.path()); }), Reason::System);
}

} // namespace
} // namespace filelock::test
