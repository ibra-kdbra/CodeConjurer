#include "program.hpp"

#include "filelock/legacy.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <fstream>
#include <memory>
#include <thread>

namespace filelock::test {
namespace {

using Arguments = std::vector<std::string>;

/// Arguments for a quick key derivation, the cheapest the program allows.
Arguments quick(Arguments arguments)
{
    arguments.insert(arguments.end(), {"--kdf-cost", "14"});
    return arguments;
}

RunOptions in(const TempDir& dir)
{
    RunOptions options;
    options.directory = dir.path();
    return options;
}

::testing::AssertionResult mentions(const std::string& text, const std::string& part)
{
    if (text.find(part) != std::string::npos)
        return ::testing::AssertionSuccess();
    return ::testing::AssertionFailure() << "\"" << part << "\" is missing in: " << text;
}

mode_t modeOf(const std::string& path)
{
    struct stat status{};
    EXPECT_EQ(::lstat(path.c_str(), &status), 0);
    return status.st_mode & 07777;
}

void closeStandardDescriptors()
{
    ::close(STDIN_FILENO);
    ::close(STDOUT_FILENO);
    ::close(STDERR_FILENO);
}

/// A named pipe as input keeps the program waiting where a test wants it.
struct SlowInput {
    explicit SlowInput(const std::string& path) : path(path)
    {
        if (::mkfifo(path.c_str(), 0600) != 0)
            throw std::runtime_error("mkfifo");
        ::signal(SIGPIPE, SIG_IGN); // the program may stop reading
    }
    void write(const Bytes& data)
    {
        if (!fd)
            fd = UniqueFd(::open(path.c_str(), O_WRONLY | O_CLOEXEC));
        for (std::size_t done = 0; done < data.size();) {
            const ssize_t written = ::write(fd.get(), data.data() + done, data.size() - done);
            if (written <= 0)
                throw std::runtime_error("the program does not read its input");
            done += static_cast<std::size_t>(written);
        }
    }
    std::string path;
    UniqueFd fd;
};

bool hasTemporaryFile(const TempDir& dir)
{
    for (const std::string& name : dir.names())
        if (name.rfind(".filelock-", 0) == 0)
            return true;
    return false;
}

// ---- Local files ---------------------------------------------------------------------------------------------

TEST(Program, EncryptAndDecryptWithDefaultNames)
{
    const TempDir dir;
    writeFile(dir / "report.txt", pattern(100000));
    ::chmod((dir / "report.txt").c_str(), 0644);
    Result r = run(quick({"encrypt", "report.txt"}), in(dir));
    EXPECT_EQ(r.exitCode, 0) << r.errors;
    EXPECT_TRUE(r.output.empty());
    EXPECT_TRUE(mentions(r.errors, "encrypted 100000 bytes into \"report.txt.fls\""));
    EXPECT_EQ(readFile(dir / "report.txt.fls").size(), containerSize(100000, 65536));
    EXPECT_EQ(modeOf(dir / "report.txt.fls"), 0600u);

    EXPECT_EQ(run({"decrypt", "report.txt.fls"}, in(dir)).exitCode, 4) << "the original is still there";
    ::unlink((dir / "report.txt").c_str());
    r = run({"decrypt", "report.txt.fls"}, in(dir));
    EXPECT_EQ(r.exitCode, 0) << r.errors;
    EXPECT_EQ(readFile(dir / "report.txt"), pattern(100000));
    EXPECT_EQ(modeOf(dir / "report.txt"), 0600u) << "not the mode of the original";
    EXPECT_EQ(dir.names(), (std::set<std::string>{"report.txt", "report.txt.fls"}));
}

TEST(Program, WholeLineIsThePassword)
{
    const TempDir dir;
    writeFile(dir / "f", bytesOf("x"));
    ASSERT_EQ(run(quick({"encrypt", "f"}), in(dir)).exitCode, 0);
    const auto decryptWith = [&](const std::string& password) {
        RunOptions options = in(dir);
        options.password = password;
        const Result r = run({"decrypt", "f.fls", "-o", "g", "--force"}, options);
        EXPECT_EQ(exists(dir / "g"), r.exitCode == 0);
        ::unlink((dir / "g").c_str());
        return r.exitCode;
    };
    EXPECT_EQ(decryptWith("correct horse battery\n"), 0);
    EXPECT_EQ(decryptWith("correct horse battery\r\n"), 0);
    EXPECT_EQ(decryptWith("correct horse battery"), 0) << "end of file ends the line as well";
    EXPECT_EQ(decryptWith("correct horse battery\nsecond line\n"), 0);
    EXPECT_EQ(decryptWith("correct\n"), 3);
    EXPECT_EQ(decryptWith("correct horse battery \n"), 3);
    EXPECT_EQ(decryptWith("correct horse battery\r"), 3) << "a carriage return alone does not end a line";
    EXPECT_EQ(decryptWith("\n"), 2);
}

TEST(Program, PasswordMayContainAnyByte)
{
    const TempDir dir;
    writeFile(dir / "f", bytesOf("x"));
    RunOptions options = in(dir);
    options.password = std::string("\ta\0b\xff ", 6) + "\n";
    ASSERT_EQ(run(quick({"encrypt", "f"}), options).exitCode, 0);
    EXPECT_EQ(run({"decrypt", "f.fls", "-o", "g"}, options).exitCode, 0);
    options.password = std::string("\ta\0c\xff ", 6) + "\n"; // differs behind the zero byte only
    EXPECT_EQ(run({"decrypt", "f.fls", "-o", "h"}, options).exitCode, 3);
    options.password = std::string("\ta") + "\n";
    EXPECT_EQ(run({"decrypt", "f.fls", "-o", "h"}, options).exitCode, 3);
}

TEST(Program, PasswordLengthLimits)
{
    const TempDir dir;
    writeFile(dir / "f", bytesOf("x"));
    const auto encryptWith = [&](const std::string& password) {
        RunOptions options = in(dir);
        options.password = password;
        const Result r = run(quick({"encrypt", "f", "-o", "out", "--force"}), options);
        EXPECT_EQ(exists(dir / "out"), r.exitCode == 0);
        ::unlink((dir / "out").c_str());
        return r;
    };
    EXPECT_EQ(encryptWith(std::string(1024, 'p') + "\n").exitCode, 0);
    EXPECT_EQ(encryptWith(std::string(1024, 'p') + "\r\n").exitCode, 0);
    EXPECT_EQ(encryptWith(std::string(1024, 'p')).exitCode, 0);
    for (const std::string& tooLong : {std::string(1025, 'p') + "\n", std::string(1025, 'p'), std::string(1024, 'p') + "\r",
                                       std::string(5000, 'p') + "\n"}) {
        const Result r = encryptWith(tooLong);
        EXPECT_EQ(r.exitCode, 2);
        EXPECT_TRUE(mentions(r.errors, "longer than 1024 bytes"));
    }
    EXPECT_TRUE(mentions(encryptWith("").errors, "no password was given"));
    const Result empty = encryptWith("\n");
    EXPECT_EQ(empty.exitCode, 2);
    EXPECT_TRUE(mentions(empty.errors, "the password is empty"));
}

TEST(Program, PasswordFile)
{
    const TempDir dir;
    writeFile(dir / "f", bytesOf("x"));
    writeFile(dir / "pw", bytesOf("secret one\n"));
    ::chmod((dir / "pw").c_str(), 0600);
    RunOptions options = in(dir);
    options.password.reset();
    Result r = run(quick({"encrypt", "f", "--password-file", "pw"}), options);
    EXPECT_EQ(r.exitCode, 0) << r.errors;
    EXPECT_EQ(r.errors.find("warning"), std::string::npos) << r.errors;
    ::chmod((dir / "pw").c_str(), 0640);
    r = run({"decrypt", "f.fls", "-o", "g", "--password-file", "pw"}, options);
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(mentions(r.errors, "warning: other users can read the password file"));
    EXPECT_EQ(r.errors.find("secret one"), std::string::npos);
    EXPECT_EQ(run(quick({"encrypt", "f", "-o", "h", "--password-file", "missing"}), options).exitCode, 1);

    r = run(quick({"encrypt", "f", "-o", "h"}), options);
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_TRUE(mentions(r.errors, "no terminal"));
    r = run(quick({"encrypt", "f", "-o", "h", "--password-fd", "77"}), options);
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_FALSE(exists(dir / "h"));
}

TEST(Program, StandardInput)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(200000));
    int fds[2];
    ASSERT_EQ(::pipe2(fds, O_CLOEXEC), 0);
    UniqueFd readEnd(fds[0]);
    std::thread writer([fd = fds[1]] {
        const UniqueFd end(fd);
        const Bytes data = pattern(200000);
        for (std::size_t done = 0; done < data.size();) {
            const ssize_t written = ::write(fd, data.data() + done, data.size() - done);
            if (written <= 0)
                return;
            done += static_cast<std::size_t>(written);
        }
    });
    RunOptions options = in(dir);
    options.input = readEnd.get();
    Result r = run(quick({"encrypt", "-", "-o", "c"}), options);
    writer.join();
    EXPECT_EQ(r.exitCode, 0) << r.errors;
    EXPECT_EQ(run({"decrypt", "c", "-o", "g"}, in(dir)).exitCode, 0);
    EXPECT_EQ(readFile(dir / "g"), pattern(200000));

    EXPECT_EQ(run(quick({"encrypt", "-"}), in(dir)).exitCode, 2) << "a name is needed";
}

TEST(Program, StandardInputThatWasReadInPart)
{
    // As in a script where an earlier command has taken the first line.
    const TempDir dir;
    writeFile(dir / "f", pattern(200000));
    RunOptions options = in(dir);
    const UniqueFd input(::open((dir / "f").c_str(), O_RDONLY | O_CLOEXEC));
    options.input = input.get();
    ASSERT_EQ(::lseek(input.get(), 1000, SEEK_SET), 1000);
    Result r = run(quick({"encrypt", "-", "-o", "c"}), options);
    EXPECT_EQ(r.exitCode, 0) << r.errors;
    EXPECT_TRUE(mentions(r.errors, "encrypted 199000 bytes"));
    ASSERT_EQ(run({"decrypt", "c", "-o", "g"}, in(dir)).exitCode, 0);
    const Bytes whole = pattern(200000);
    EXPECT_EQ(readFile(dir / "g"), Bytes(whole.begin() + 1000, whole.end()));

    // A container behind other data.
    Bytes packed = bytesOf("something else");
    const Bytes container = readFile(dir / "c");
    packed.insert(packed.end(), container.begin(), container.end());
    writeFile(dir / "packed", packed);
    const UniqueFd inside(::open((dir / "packed").c_str(), O_RDONLY | O_CLOEXEC));
    ASSERT_EQ(::lseek(inside.get(), 14, SEEK_SET), 14);
    options.input = inside.get();
    options.password.reset();
    r = run({"info", "-"}, options);
    EXPECT_TRUE(mentions(r.output, "content size      199000 bytes"));
}

TEST(Program, OneSourceIsNotPasswordAndDataAtOnce)
{
    const TempDir dir;
    writeFile(dir / "f", bytesOf("password\ndata\n"));
    ::chmod((dir / "f").c_str(), 0600);
    const UniqueFd both(::open((dir / "f").c_str(), O_RDONLY | O_CLOEXEC));
    RunOptions options = in(dir);
    options.input = both.get();
    options.password.reset();
    for (const Arguments& arguments : {Arguments{"encrypt", "-", "-o", "d", "--password-file", "/dev/stdin"},
                                       Arguments{"encrypt", "/dev/stdin", "-o", "d", "--password-fd", "0"},
                                       Arguments{"encrypt", "f", "-o", "d", "--password-file", "./f"},
                                       Arguments{"send", "f", "127.0.0.1:1", "--password-file", "f"}}) {
        const Result r = run(quick(arguments), options);
        EXPECT_EQ(r.exitCode, 2) << r.errors;
        EXPECT_TRUE(mentions(r.errors, "cannot come from the same source"));
    }
    EXPECT_EQ(dir.names(), std::set<std::string>{"f"});
}

TEST(Program, UnusualInputs)
{
    const TempDir dir;
    ASSERT_EQ(run(quick({"encrypt", "/proc/version", "-o", "v"}), in(dir)).exitCode, 0);
    ASSERT_EQ(run({"decrypt", "v", "-o", "version"}, in(dir)).exitCode, 0);
    EXPECT_EQ(readFile(dir / "version"), readFile("/proc/version"));

    writeFile(dir / "empty", {});
    ASSERT_EQ(run(quick({"encrypt", "empty"}), in(dir)).exitCode, 0);
    ASSERT_EQ(run({"decrypt", "empty.fls", "-o", "e"}, in(dir)).exitCode, 0);
    EXPECT_TRUE(readFile(dir / "e").empty());

    writeFile(dir / ".bashrc", bytesOf("x"));
    writeFile(dir / "-rf", bytesOf("y"));
    EXPECT_EQ(run(quick({"encrypt", ".bashrc"}), in(dir)).exitCode, 0);
    ::unlink((dir / ".bashrc").c_str());
    EXPECT_EQ(run({"decrypt", ".bashrc.fls"}, in(dir)).exitCode, 0) << "a local user may restore any name";
    EXPECT_TRUE(exists(dir / ".bashrc"));

    EXPECT_EQ(run(quick({"encrypt", dir.path()}), in(dir)).exitCode, 1);
    EXPECT_EQ(run(quick({"encrypt", "missing"}), in(dir)).exitCode, 1);
}

TEST(Program, SuffixIsNeverGuessed)
{
    const TempDir dir;
    writeFile(dir / "f", bytesOf("x"));
    ASSERT_EQ(run(quick({"encrypt", "f", "-o", "report.dat"}), in(dir)).exitCode, 0);
    const Result r = run({"decrypt", "report.dat"}, in(dir));
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_TRUE(mentions(r.errors, "use -o"));
    ASSERT_EQ(::rename((dir / "report.dat").c_str(), (dir / ".fls").c_str()), 0);
    EXPECT_EQ(run({"decrypt", ".fls"}, in(dir)).exitCode, 2) << "nothing would be left of this name";
}

TEST(Program, ExistingOutputsAreKept)
{
    const TempDir dir;
    writeFile(dir / "f", bytesOf("x"));
    writeFile(dir / "unreadable", bytesOf("old"));
    ::chmod((dir / "unreadable").c_str(), 0);
    ASSERT_EQ(::symlink("nowhere", (dir / "dangling").c_str()), 0);
    ASSERT_EQ(::mkdir((dir / "directory").c_str(), 0700), 0);
    RunOptions options = in(dir);
    options.inChild = obeyPermissions;
    for (const char* output : {"unreadable", "dangling", "directory", "f"})
        EXPECT_EQ(run(quick({"encrypt", "f", "-o", output}), options).exitCode, 4) << output;
    EXPECT_FALSE(exists(dir / "nowhere"));
    ::chmod((dir / "unreadable").c_str(), 0600);
    EXPECT_EQ(textOf(readFile(dir / "unreadable")), "old");

    EXPECT_EQ(run(quick({"encrypt", "f", "-o", "dangling", "--force"}), options).exitCode, 0);
    EXPECT_EQ(modeOf(dir / "dangling"), 0600u) << "the link itself was replaced";
    EXPECT_FALSE(exists(dir / "nowhere"));
    ASSERT_EQ(::mkfifo((dir / "pipe").c_str(), 0600), 0); // stands for /dev/null, which only root could replace
    EXPECT_EQ(run(quick({"encrypt", "f", "-o", "pipe", "--force"}), options).exitCode, 4);
    struct stat status{};
    ASSERT_EQ(::lstat((dir / "pipe").c_str(), &status), 0);
    EXPECT_TRUE(S_ISFIFO(status.st_mode));
    EXPECT_EQ(run(quick({"encrypt", "f", "-o", "f", "--force"}), options).exitCode, 2) << "input and output at once";
    ASSERT_EQ(::symlink("f", (dir / "alias").c_str()), 0);
    EXPECT_EQ(run(quick({"encrypt", "alias", "-o", "./f", "--force"}), options).exitCode, 2);
    EXPECT_EQ(textOf(readFile(dir / "f")), "x");
}

TEST(Program, DirectoryWithoutPermission)
{
    const TempDir dir;
    writeFile(dir / "f", bytesOf("x"));
    ASSERT_EQ(::mkdir((dir / "locked").c_str(), 0500), 0);
    RunOptions options = in(dir);
    options.inChild = obeyPermissions;
    options.password = "";
    Result r = run(quick({"encrypt", "f", "-o", "locked/out"}), options);
    EXPECT_EQ(r.exitCode, 1) << "noticed before the (missing) password matters: " << r.errors;
    EXPECT_TRUE(mentions(r.errors, "cannot create files in the directory"));
    EXPECT_EQ(run({"receive", "0", "-d", "locked"}, options).exitCode, 1);
    EXPECT_EQ(run({"receive", "0", "-d", "missing"}, options).exitCode, 1);

    // The other way round: a directory that takes files but does not show them.
    ASSERT_EQ(::chmod((dir / "locked").c_str(), 0300), 0);
    options.password = "p";
    r = run(quick({"encrypt", "f", "-o", "locked/out"}), options);
    EXPECT_EQ(r.exitCode, 0) << r.errors;
    ::chmod((dir / "locked").c_str(), 0700);
}

TEST(Program, FileSizeLimitInBothDirections)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(200000));
    RunOptions limited = in(dir);
    limited.inChild = [] { limitFileSize(100 * 1024); };
    Result r = run(quick({"encrypt", "f"}), limited);
    EXPECT_EQ(r.exitCode, 1);
    EXPECT_TRUE(mentions(r.errors, "cannot write the output"));
    EXPECT_EQ(dir.names(), std::set<std::string>{"f"});
    ASSERT_EQ(run(quick({"encrypt", "f"}), in(dir)).exitCode, 0);
    EXPECT_EQ(run({"decrypt", "f.fls", "-o", "g"}, limited).exitCode, 1);
    EXPECT_EQ(dir.names(), (std::set<std::string>{"f", "f.fls"}));
}

TEST(Program, DamagedContainersLeaveNothing)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(200000)); // four chunks
    ASSERT_EQ(run(quick({"encrypt", "f"}), in(dir)).exitCode, 0);
    const Bytes container = readFile(dir / "f.fls");
    const auto decrypt = [&](const Bytes& bytes) {
        writeFile(dir / "bad.fls", bytes);
        const Result r = run({"decrypt", "bad.fls"}, in(dir));
        EXPECT_FALSE(exists(dir / "bad"));
        EXPECT_FALSE(hasTemporaryFile(dir));
        return r;
    };
    for (const std::size_t at : {0u, 8u, 20u, 70u, 100u, 400u, 70000u, 200400u}) {
        Bytes damaged = container;
        damaged[at] ^= 0x40;
        EXPECT_EQ(decrypt(damaged).exitCode, 3) << at;
    }
    for (const std::size_t size : {0u, 5u, 95u, 96u, 383u, 384u, 384u + 65552u, 200447u})
        EXPECT_EQ(decrypt(Bytes(container.begin(), container.begin() + size)).exitCode, 3) << size;
    Bytes longer = container;
    longer.insert(longer.end(), 9, 0);
    EXPECT_EQ(decrypt(longer).exitCode, 3);
    EXPECT_TRUE(mentions(decrypt(bytesOf("PK\x03\x04 something else")).errors, "is not a container"));
}

TEST(Program, TooLittleSpaceIsNoticedBeforeWriting)
{
    // The password holder promises 2^47 bytes. Anyone who starts to write them runs into the cut end instead.
    const TempDir dir;
    WriteSettings settings;
    settings.cost.log2N = 14;
    const RunOptions options = in(dir);
    MemorySink container;
    const Bytes empty;
    MemorySource nothing(empty);
    EXPECT_THROW(sealContainer(KeyedHeader::create(secret("correct horse battery"), settings), {"f", std::uint64_t{1} << 47},
                               nothing, container),
                 Failure);
    ASSERT_EQ(container.bytes.size(), kHeaderSize + kSealedMetadataSize) << "header and metadata";
    writeFile(dir / "f.fls", container.bytes);
    const Result r = run({"decrypt", "f.fls"}, options);
    EXPECT_EQ(r.exitCode, 1);
    EXPECT_TRUE(mentions(r.errors, "not enough free space"));
    EXPECT_EQ(dir.names(), std::set<std::string>{"f.fls"});
}

TEST(Program, LimitsForReading)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(5000));
    ASSERT_EQ(run(quick({"encrypt", "f"}), in(dir)).exitCode, 0);
    Result r = run({"decrypt", "f.fls", "-o", "g", "--max-size", "4999"}, in(dir));
    EXPECT_EQ(r.exitCode, 3);
    EXPECT_TRUE(mentions(r.errors, "5000 bytes, more than the accepted 4999"));
    EXPECT_EQ(run({"decrypt", "f.fls", "-o", "g", "--max-size", "5000"}, in(dir)).exitCode, 0);
    r = run({"decrypt", "f.fls", "-o", "h", "--max-kdf-memory", "15"}, in(dir));
    EXPECT_EQ(r.exitCode, 3);
    EXPECT_TRUE(mentions(r.errors, "--max-kdf-memory 16"));

    // A header that asks for 1 GiB is refused although its MAC cannot have been checked yet.
    Bytes expensive = readFile(dir / "f.fls");
    expensive[12] = 20;
    writeFile(dir / "expensive.fls", expensive);
    r = run({"decrypt", "expensive.fls"}, in(dir));
    EXPECT_EQ(r.exitCode, 3);
    EXPECT_TRUE(mentions(r.errors, "needs 1024 MiB"));
    expensive[8] = 2;
    writeFile(dir / "expensive.fls", expensive);
    EXPECT_TRUE(mentions(run({"decrypt", "expensive.fls"}, in(dir)).errors, "newer version"));
}

TEST(Program, Info)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(70000));
    ASSERT_EQ(run(quick({"encrypt", "f"}), in(dir)).exitCode, 0);
    RunOptions noPassword = in(dir);
    noPassword.password.reset();
    Result r = run({"info", "f.fls"}, noPassword);
    EXPECT_EQ(r.exitCode, 0) << r.errors;
    for (const char* part : {"version 1", "N = 2^14, r = 8, p = 1, 16 MiB", "chunks of 65536 bytes",
                             "content size      70000 bytes", "Nothing was verified"})
        EXPECT_TRUE(mentions(r.output, part));
    EXPECT_TRUE(r.errors.empty());
    EXPECT_EQ(run({"info", "f"}, noPassword).exitCode, 3);
    noPassword.inChild = [] { ::dup2(::open("/dev/full", O_WRONLY), STDOUT_FILENO); };
    EXPECT_EQ(run({"info", "f.fls"}, noPassword).exitCode, 1) << "output that cannot be written is an error";
    EXPECT_EQ(run({"--help"}, noPassword).exitCode, 1);
}

TEST(Program, HelpVersionAndWrongUsage)
{
    RunOptions plain;
    plain.password.reset();
    for (const Arguments& arguments : {Arguments{"--help"}, Arguments{"send", "--help"}}) {
        const Result r = run(arguments, plain);
        EXPECT_EQ(r.exitCode, 0);
        EXPECT_TRUE(mentions(r.output, "Usage:"));
        EXPECT_TRUE(r.errors.empty());
    }
    EXPECT_TRUE(mentions(run({"--version"}, plain).output, "filelock 1."));
    for (const Arguments& arguments : {Arguments{}, Arguments{"encrypt"}, Arguments{"receive", "99999"},
                                       Arguments{"encrypt", "a", "b"}, Arguments{"send", "a", "host"}}) {
        const Result r = run(arguments, plain);
        EXPECT_EQ(r.exitCode, 2);
        EXPECT_TRUE(r.output.empty());
        EXPECT_FALSE(r.errors.empty());
    }
}

TEST(Program, ExpensiveKeyIsAnnounced)
{
    const TempDir dir;
    RunOptions options = in(dir);
    writeFile(dir / "f", bytesOf("x"));
    const Result r = run({"encrypt", "f", "--kdf-cost", "19"}, options);
    EXPECT_EQ(r.exitCode, 0) << r.errors;
    EXPECT_TRUE(mentions(r.errors, "--max-kdf-memory 512"));
    EXPECT_EQ(run({"decrypt", "f.fls", "-o", "g"}, options).exitCode, 3);
    EXPECT_EQ(run({"decrypt", "f.fls", "-o", "g", "--max-kdf-memory", "512"}, options).exitCode, 0);
}

TEST(Program, ClosedStandardDescriptorsDoNotEndUpInTheOutput)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(1000));
    RunOptions options = in(dir);
    options.inChild = closeStandardDescriptors;
    ASSERT_EQ(run(quick({"encrypt", "f"}), options).exitCode, 0);
    EXPECT_EQ(readFile(dir / "f.fls").size(), containerSize(1000, 65536));
    EXPECT_EQ(run({"decrypt", "f.fls", "-o", "g"}, options).exitCode, 0);
    EXPECT_EQ(readFile(dir / "g"), pattern(1000));
}

TEST(Program, ClosedStandardDescriptorsAreNotEmptyFiles)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(1000));
    ASSERT_EQ(run(quick({"encrypt", "f"}), in(dir)).exitCode, 0);
    RunOptions options = in(dir);
    options.inChild = [] { ::close(STDIN_FILENO); };
    Result r = run(quick({"encrypt", "-", "-o", "x"}), options);
    EXPECT_EQ(r.exitCode, 1) << "nothing was read, so nothing was encrypted";
    EXPECT_TRUE(mentions(r.errors, "standard input is not open for reading"));
    options.password.reset();
    r = run(quick({"encrypt", "f", "-o", "x", "--password-fd", "0"}), options);
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_TRUE(mentions(r.errors, "--password-fd is not open"));

    options.inChild = [] { ::close(STDOUT_FILENO); };
    EXPECT_EQ(run({"info", "f.fls"}, options).exitCode, 1) << "nobody has seen the result";
    EXPECT_EQ(run({"--version"}, options).exitCode, 1);
    EXPECT_EQ(dir.names(), (std::set<std::string>{"f", "f.fls"}));
}

TEST(Program, NobodyHasToReadItsMessages)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(1000));
    RunOptions options = in(dir);
    options.inChild = [] {
        int ends[2];
        if (::pipe(ends) == 0) {
            ::close(ends[0]);
            ::dup2(ends[1], STDERR_FILENO);
        }
    };
    const Result r = run(quick({"encrypt", "f"}), options);
    EXPECT_EQ(r.signal, 0);
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(dir.names(), (std::set<std::string>{"f", "f.fls"}));
}

TEST(Program, MemoryDoesNotGrowWithTheFile)
{
    const TempDir dir;
    const auto makeSparse = [&](const char* name, off_t size) {
        const UniqueFd fd(::open((dir / name).c_str(), O_CREAT | O_WRONLY, 0600));
        ASSERT_EQ(::ftruncate(fd.get(), size), 0);
    };
    makeSparse("small", off_t{1} << 20);
    makeSparse("large", off_t{256} << 20);
    const auto memory = [&](const Arguments& arguments) {
        const Result r = run(arguments, in(dir));
        EXPECT_EQ(r.exitCode, 0) << r.errors;
        return r.maxMemoryKiB;
    };
    const long small = memory(quick({"encrypt", "small"}));
    const long large = memory(quick({"encrypt", "large"}));
    // 255 MiB more content; the margin is for the sanitizers, which keep released memory for a while.
    constexpr long margin = 16 * 1024;
    EXPECT_LT(large, small + margin);
    ::unlink((dir / "large").c_str());
    const long smallBack = memory({"decrypt", "small.fls", "-o", "s"});
    const long largeBack = memory({"decrypt", "large.fls", "-o", "l"});
    EXPECT_LT(largeBack, smallBack + margin);
    RecordProperty("encrypt_1MiB_KiB", static_cast<int>(small));
    RecordProperty("encrypt_256MiB_KiB", static_cast<int>(large));
}

// ---- Things that happen while the program works --------------------------------------------------------------

TEST(Program, SignalsLeaveNothingBehind)
{
    for (const int number : {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGUSR1, SIGUSR2, SIGALRM, SIGXCPU, SIGVTALRM, SIGPROF,
                             SIGIO, SIGPWR, SIGRTMIN, SIGRTMAX,
#ifdef SIGSTKFLT
                             SIGSTKFLT,
#endif
                            }) {
        const TempDir dir;
        SlowInput input(dir / "pipe");
        Running program(quick({"encrypt", "pipe", "-o", "out"}), in(dir));
        input.write(pattern(1000000));
        ASSERT_TRUE(eventually([&] { return hasTemporaryFile(dir); }));
        program.signal(number);
        const Result r = program.finish();
        EXPECT_EQ(r.signal, number) << "the caller sees the usual status; exit code " << r.exitCode;
        EXPECT_EQ(dir.names(), std::set<std::string>{"pipe"});
    }
}

TEST(Program, SignalWhileNobodyWritesToThePipe)
{
    const TempDir dir;
    const SlowInput input(dir / "pipe");
    Running program(quick({"encrypt", "pipe", "-o", "out"}), in(dir));
    ASSERT_TRUE(eventually([&] { return hasTemporaryFile(dir); }));
    program.signal(SIGTERM);
    EXPECT_EQ(program.finish().signal, SIGTERM);
    EXPECT_EQ(dir.names(), std::set<std::string>{"pipe"});
}

TEST(Program, OutputThatAppearsMeanwhileIsKept)
{
    const TempDir dir;
    SlowInput input(dir / "pipe");
    Running program(quick({"encrypt", "pipe", "-o", "out"}), in(dir));
    input.write(pattern(1000));
    ASSERT_TRUE(eventually([&] { return hasTemporaryFile(dir); }));
    writeFile(dir / "out", bytesOf("somebody else's"));
    input.fd.reset();
    const Result r = program.finish();
    EXPECT_EQ(r.exitCode, 4) << r.errors;
    EXPECT_EQ(textOf(readFile(dir / "out")), "somebody else's");
    EXPECT_FALSE(hasTemporaryFile(dir));
}

TEST(Program, InputThatGrowsIsRefused)
{
    const TempDir dir;
    // A pipe as password keeps the program waiting between opening the input and reading it.
    writeFile(dir / "f", pattern(1000));
    SlowInput password(dir / "pw");
    RunOptions options = in(dir);
    options.password.reset();
    Running program(quick({"encrypt", "f", "--password-file", "pw"}), options);
    password.write(bytesOf("a password"));
    std::ofstream(dir / "f", std::ios::app) << "more";
    password.fd.reset();
    const Result r = program.finish();
    EXPECT_EQ(r.exitCode, 1) << r.errors;
    EXPECT_FALSE(exists(dir / "f.fls"));
}

TEST(Program, ManyAtOnceInOneDirectory)
{
    const TempDir dir;
    writeFile(dir / "f", pattern(300000));
    const auto atOnce = [&](const std::vector<Arguments>& commands) {
        std::vector<std::unique_ptr<Running>> programs;
        for (const Arguments& arguments : commands)
            programs.push_back(std::make_unique<Running>(arguments, in(dir)));
        std::vector<int> codes;
        for (const auto& program : programs)
            codes.push_back(program->finish().exitCode);
        return codes;
    };
    EXPECT_EQ(atOnce({quick({"encrypt", "f", "-o", "0"}), quick({"encrypt", "f", "-o", "1"}),
                      quick({"encrypt", "f", "-o", "2"})}),
              (std::vector<int>{0, 0, 0}));
    EXPECT_EQ(atOnce({{"decrypt", "0", "-o", "a"}, {"decrypt", "1", "-o", "b"}, {"decrypt", "2", "-o", "c"}}),
              (std::vector<int>{0, 0, 0}));
    for (const char* name : {"a", "b", "c"})
        EXPECT_EQ(readFile(dir / name), pattern(300000));
    for (int round = 0; round < 5; ++round) {
        std::vector<int> codes = atOnce({quick({"encrypt", "f", "-o", "same"}), quick({"encrypt", "f", "-o", "same"})});
        std::sort(codes.begin(), codes.end());
        EXPECT_EQ(codes, (std::vector<int>{0, 4}));
        ::unlink((dir / "same").c_str());
    }
    EXPECT_FALSE(hasTemporaryFile(dir));
}

// ---- The old format ------------------------------------------------------------------------------------------

const char* const kOldContainer = "f3297f8349ba3cdb86f9c38132000000ea6ca978fb5eaf02469d44f090079080d091bb7f55fc4916e7bfd0ef4998"
                                  "14afad88e59e82a14fc4986d771d316e1ebd82d7";

TEST(Program, LegacyFiles)
{
    const TempDir dir;
    writeFile(dir / "k.ufsec", fromHex(kOldContainer));
    RunOptions options = in(dir);
    options.password = "maple syrup 7\n";
    Result r = run({"decrypt", "k.ufsec", "-o", "x"}, options);
    EXPECT_EQ(r.exitCode, 3);
    EXPECT_TRUE(mentions(r.errors, "decrypt --legacy"));
    r = run({"decrypt", "--legacy", "k.ufsec", "--quiet"}, options);
    EXPECT_EQ(r.exitCode, 0) << r.errors;
    EXPECT_EQ(textOf(readFile(dir / "k")), "The kettle is on.\n");
    EXPECT_TRUE(mentions(r.errors, "warning: the old format has no real protection"));
    EXPECT_TRUE(mentions(r.errors, "only the first word"));
    EXPECT_EQ(r.errors.find("maple"), std::string::npos);

    EXPECT_EQ(run({"decrypt", "--legacy", "k.ufsec"}, options).exitCode, 4);
    options.password = "maples\n";
    EXPECT_EQ(run({"decrypt", "--legacy", "k.ufsec", "-o", "y"}, options).exitCode, 3);
    EXPECT_FALSE(exists(dir / "y"));
    EXPECT_FALSE(hasTemporaryFile(dir));

    writeFile(dir / "none.ufsec",
              fromHex("74ba82c941781ee84ab0faa641000000a70079750b2b0004c0732fc57802ef756e3496108d90d403809c33e8f688e47073"
                      "d75bc1575f6635fd5c680b72b21266ae63c8def2208dd0439f1623c632d077b7"));
    options.password = "";
    EXPECT_EQ(run({"decrypt", "--legacy", "none.ufsec"}, options).exitCode, 0) << "an empty password was possible";

    writeFile(dir / "f", bytesOf("x"));
    ASSERT_EQ(run(quick({"encrypt", "f", "-o", "new.ufsec"}), in(dir)).exitCode, 0);
    r = run({"decrypt", "--legacy", "new.ufsec"}, options);
    EXPECT_EQ(r.exitCode, 3);
    EXPECT_TRUE(mentions(r.errors, "without --legacy"));
}

// ---- Network -------------------------------------------------------------------------------------------------

/// A receiver on a port of the system's choice.
class Receiver : public Running {
public:
    Receiver(const TempDir& dir, Arguments extra, const std::string& password = "correct horse battery\n",
             std::function<void()> inChild = {})
        : Running(arguments(std::move(extra)), [&] {
              RunOptions options = in(dir);
              options.password = password;
              options.inChild = std::move(inChild);
              return options;
          }())
    {
        const std::string mark = "listening on 127.0.0.1:";
        if (!waitForMessage(mark) || !waitForMessage("\n"))
            throw std::runtime_error("the receiver does not listen: " + errors());
        const std::size_t at = errors().find(mark) + mark.size();
        port = errors().substr(at, errors().find('\n', at) - at);
    }
    std::string address() const { return "127.0.0.1:" + port; }
    std::string port;

private:
    static Arguments arguments(Arguments extra)
    {
        // The limit only matters if no sender gets through, and turns waiting for ever into a failure.
        if (std::find(extra.begin(), extra.end(), "--wait") == extra.end())
            extra.insert(extra.end(), {"--wait", "60"});
        extra.insert(extra.begin(), {"receive", "0", "--bind", "127.0.0.1"});
        return extra;
    }
};

UniqueFd connectRaw(const std::string& port)
{
    UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(std::stoi(port)));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0)
        throw std::runtime_error("connect");
    return fd;
}

TEST(Network, SendAndReceive)
{
    const TempDir source;
    const TempDir target;
    writeFile(source / "photo.raw", pattern(3'000'000));
    Receiver receiver(target, {});
    const Result sent = run(quick({"send", "photo.raw", receiver.address()}), in(source));
    const Result received = receiver.finish();
    EXPECT_EQ(sent.exitCode, 0) << sent.errors;
    EXPECT_EQ(received.exitCode, 0) << received.errors;
    EXPECT_TRUE(mentions(sent.errors, "has verified and stored the file"));
    EXPECT_TRUE(mentions(received.errors, "stored as \"photo.raw\""));
    EXPECT_EQ(readFile(target / "photo.raw"), pattern(3'000'000));
    EXPECT_EQ(modeOf(target / "photo.raw"), 0600u);
    EXPECT_EQ(target.names(), std::set<std::string>{"photo.raw"});
}

TEST(Network, PasswordComesBeforeTheConnection)
{
    // Nobody at the other end has to wait until somebody has finished typing.
    const TempDir dir;
    writeFile(dir / "f", bytesOf("x"));
    RunOptions options = in(dir);
    options.password = "\n";
    const Result received = run({"receive", "0", "--bind", "127.0.0.1"}, options);
    EXPECT_EQ(received.exitCode, 2);
    EXPECT_EQ(received.errors.find("listening"), std::string::npos) << received.errors;
    EXPECT_EQ(run(quick({"send", "f", "127.0.0.1:1"}), options).exitCode, 2) << "and not 5, for nobody listens there";
}

TEST(Network, MessagesNeverMixWithTheTransfer)
{
    // Without standard descriptors, the connection could get the number of standard error.
    const TempDir source;
    const TempDir target;
    writeFile(source / "f", pattern(1000));
    Receiver receiver(target, {});
    RunOptions options = in(source);
    options.inChild = closeStandardDescriptors;
    EXPECT_EQ(run(quick({"send", "f", receiver.address()}), options).exitCode, 0);
    const Result received = receiver.finish();
    EXPECT_EQ(received.exitCode, 0) << received.errors;
    EXPECT_EQ(readFile(target / "f"), pattern(1000));
}

TEST(Network, IPv6)
{
    sockaddr_in6 loopback{};
    loopback.sin6_family = AF_INET6;
    loopback.sin6_addr = in6addr_loopback;
    const UniqueFd probe(::socket(AF_INET6, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!probe || ::bind(probe.get(), reinterpret_cast<const sockaddr*>(&loopback), sizeof loopback) != 0)
        GTEST_SKIP() << "this computer has no IPv6";
    const TempDir source;
    const TempDir target;
    writeFile(source / "f", pattern(70000));
    Running receiver({"receive", "0", "--bind", "::1", "--wait", "60"}, in(target));
    ASSERT_TRUE(receiver.waitForMessage("\n"));
    const std::string& text = receiver.errors();
    const std::string mark = "listening on ";
    const std::size_t at = text.find(mark) + mark.size();
    const std::string address = text.substr(at, text.find('\n', at) - at);
    EXPECT_EQ(address.rfind("[::1]:", 0), 0u) << address;
    const Result sent = run(quick({"send", "f", address}), in(source));
    EXPECT_EQ(sent.exitCode, 0) << sent.errors;
    EXPECT_EQ(receiver.finish().exitCode, 0);
    EXPECT_EQ(readFile(target / "f"), pattern(70000));
}

TEST(Network, HostNameAndAllAddresses)
{
    const TempDir dir;
    ASSERT_EQ(::mkdir((dir / "in").c_str(), 0700), 0);
    writeFile(dir / "f", bytesOf("x"));
    Running receiver({"receive", "0", "-d", "in", "--wait", "60"}, in(dir));
    ASSERT_TRUE(receiver.waitForMessage("(all addresses of this computer)"));
    const std::string& text = receiver.errors();
    const std::size_t end = text.find(" (all");
    const std::size_t colon = text.rfind(':', end);
    const Result sent = run(quick({"send", "f", "localhost" + text.substr(colon, end - colon)}), in(dir));
    EXPECT_EQ(sent.exitCode, 0) << sent.errors;
    EXPECT_EQ(receiver.finish().exitCode, 0);
    EXPECT_TRUE(exists(dir / "in/f"));
}

TEST(Network, ReceiverSurvivesStrangers)
{
    const TempDir source;
    const TempDir target;
    writeFile(source / "f", bytesOf("x"));
    Receiver receiver(target, {"--timeout", "2"});
    // Two kinds of port probe. Which of them a plain close() becomes depends on who is faster.
    {
        const UniqueFd polite = connectRaw(receiver.port);
        ::shutdown(polite.get(), SHUT_WR);
        EXPECT_TRUE(receiver.waitForMessage("closed without any data"));
    }
    {
        const UniqueFd rude = connectRaw(receiver.port);
        const linger reset{1, 0};
        ASSERT_EQ(::setsockopt(rude.get(), SOL_SOCKET, SO_LINGER, &reset, sizeof reset), 0);
    }
    EXPECT_TRUE(receiver.waitForMessage("the connection broke"));
    {
        const UniqueFd stranger = connectRaw(receiver.port);
        const std::string request = "GET / HTTP/1.1\r\nHost: localhost\r\n\r\nand more than the size of a frame";
        ASSERT_GT(::send(stranger.get(), request.data(), request.size(), 0), 0);
        EXPECT_TRUE(receiver.waitForMessage("does not speak this protocol"));
    }
    const auto start = std::chrono::steady_clock::now();
    const UniqueFd silent = connectRaw(receiver.port);
    EXPECT_TRUE(receiver.waitForMessage("timed out while waiting for the sender"));
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(20)) << "without --timeout it is 30";

    RunOptions wrong = in(source);
    wrong.password = "wrong\n";
    const Result refused = run(quick({"send", "f", receiver.address()}), wrong);
    EXPECT_EQ(refused.exitCode, 6);
    EXPECT_TRUE(mentions(refused.errors, "another password"));
    EXPECT_TRUE(receiver.waitForMessage("wrong password"));

    EXPECT_EQ(run(quick({"send", "f", receiver.address()}), in(source)).exitCode, 0);
    EXPECT_EQ(receiver.finish().exitCode, 0);
    EXPECT_EQ(target.names(), std::set<std::string>{"f"});
}

TEST(Network, StrangerWithAnExpensiveKeyDoesNotEndTheReceiver)
{
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    GTEST_SKIP() << "sanitizers need more address space than this limit allows";
#endif
    const TempDir source;
    const TempDir target;
    writeFile(source / "f", bytesOf("x"));
    Receiver receiver(target, {}, "correct horse battery\n", [] {
        const rlimit limit{rlim_t{100} << 20, rlim_t{100} << 20};
        ::setrlimit(RLIMIT_AS, &limit);
    });
    RunOptions stranger = in(source);
    stranger.password = "wrong\n";
    EXPECT_EQ(run({"send", "f", receiver.address(), "--kdf-cost", "17"}, stranger).exitCode, 6); // needs 128 MiB
    EXPECT_TRUE(receiver.waitForMessage("could not derive the key"));
    EXPECT_EQ(run(quick({"send", "f", receiver.address()}), in(source)).exitCode, 0);
    EXPECT_EQ(receiver.finish().exitCode, 0);
}

TEST(Network, ReceiverGivesUpAfterTenWrongPasswords)
{
    const TempDir source;
    const TempDir target;
    writeFile(source / "f", bytesOf("x"));
    Receiver receiver(target, {});
    RunOptions wrong = in(source);
    wrong.password = "guess\n";
    for (int i = 0; i < 10; ++i)
        EXPECT_EQ(run(quick({"send", "f", receiver.address()}), wrong).exitCode, 6) << i;
    const Result r = receiver.finish();
    EXPECT_EQ(r.exitCode, 3);
    EXPECT_TRUE(mentions(r.errors, "giving up after 10"));
}

TEST(Network, ObstaclesAtTheReceiverEndIt)
{
    const TempDir source;
    const TempDir target;
    writeFile(source / "f", pattern(300000));
    writeFile(source / ".hidden", bytesOf("x"));

    writeFile(target / "f", bytesOf("old"));
    {
        Receiver receiver(target, {});
        const Result sent = run(quick({"send", "f", receiver.address()}), in(source));
        EXPECT_EQ(sent.exitCode, 6);
        EXPECT_TRUE(mentions(sent.errors, "already has a file with this name"));
        EXPECT_EQ(receiver.finish().exitCode, 4);
        EXPECT_EQ(textOf(readFile(target / "f")), "old");
    }
    {
        Receiver receiver(target, {"--force"});
        EXPECT_EQ(run(quick({"send", "f", receiver.address()}), in(source)).exitCode, 0);
        EXPECT_EQ(receiver.finish().exitCode, 0);
        EXPECT_EQ(readFile(target / "f"), pattern(300000));
    }
    {
        Receiver receiver(target, {});
        const Result sent = run(quick({"send", ".hidden", receiver.address()}), in(source));
        EXPECT_EQ(sent.exitCode, 6);
        EXPECT_TRUE(mentions(sent.errors, "warning: the receiver will refuse the name"));
        const Result r = receiver.finish();
        EXPECT_EQ(r.exitCode, 3);
        EXPECT_TRUE(mentions(r.errors, "starts with a dot"));
    }
    {
        Receiver receiver(target, {"-o", ".hidden"});
        EXPECT_EQ(run(quick({"send", ".hidden", receiver.address()}), in(source)).exitCode, 0);
        EXPECT_EQ(receiver.finish().exitCode, 0);
        EXPECT_TRUE(exists(target / ".hidden"));
    }
    {
        Receiver receiver(target, {"-o", "g", "--max-size", "299999"});
        const Result sent = run(quick({"send", "f", receiver.address()}), in(source));
        EXPECT_EQ(sent.exitCode, 6);
        EXPECT_TRUE(mentions(sent.errors, "larger than it accepts"));
        EXPECT_EQ(receiver.finish().exitCode, 3);
    }
    EXPECT_EQ(target.names(), (std::set<std::string>{".hidden", "f"}));
}

TEST(Network, ReceiverThatCannotStoreEnough)
{
    const TempDir source;
    const TempDir target;
    writeFile(source / "f", pattern(300000));
    RunOptions options = in(target);
    options.inChild = [] { limitFileSize(100 * 1024); };
    Running receiver({"receive", "0", "--bind", "127.0.0.1", "--wait", "60"}, options);
    ASSERT_TRUE(receiver.waitForMessage("\n"));
    const std::string address = receiver.errors().substr(receiver.errors().rfind(' ') + 1);
    const Result sent = run(quick({"send", "f", address.substr(0, address.size() - 1)}), in(source));
    EXPECT_EQ(sent.exitCode, 6) << sent.errors;
    EXPECT_TRUE(mentions(sent.errors, "could not store the file"));
    EXPECT_EQ(receiver.finish().exitCode, 1);
    EXPECT_TRUE(target.names().empty());
}

TEST(Network, NobodyThereAndNobodyComes)
{
    const TempDir dir;
    writeFile(dir / "f", bytesOf("x"));
    std::string port;
    {
        Receiver receiver(dir, {"--wait", "1"});
        port = receiver.port;
        const Result r = receiver.finish();
        EXPECT_EQ(r.exitCode, 5);
        EXPECT_TRUE(mentions(r.errors, "no file was received"));
    }
    const Result sent = run(quick({"send", "f", "127.0.0.1:" + port}), in(dir));
    EXPECT_EQ(sent.exitCode, 5) << sent.errors;
    EXPECT_TRUE(mentions(sent.errors, "refused"));
    EXPECT_EQ(run({"receive", "0", "--bind", "not-an-address"}, in(dir)).exitCode, 2);
}

TEST(Network, PortInUse)
{
    const TempDir dir;
    Receiver first(dir, {});
    const Result second = run({"receive", first.port, "--bind", "127.0.0.1"}, in(dir));
    EXPECT_EQ(second.exitCode, 1);
    EXPECT_TRUE(mentions(second.errors, "cannot listen"));
}

TEST(Network, InterruptedReceiverTellsTheSender)
{
    const TempDir source;
    const TempDir target;
    SlowInput input(source / "pipe");
    Receiver receiver(target, {});
    Running sender(quick({"send", "pipe", receiver.address()}), in(source));
    input.write(pattern(1'000'000));
    ASSERT_TRUE(eventually([&] { return hasTemporaryFile(target); }));
    receiver.signal(SIGINT);
    // The receiver removes its file first and then talks to the sender.
    ASSERT_TRUE(eventually([&] { return target.names().empty(); }));
    try {
        input.write(pattern(5'000'000));
    } catch (const std::runtime_error&) { // expected: the sender stops reading
    }
    input.fd.reset();
    const Result sent = sender.finish();
    EXPECT_EQ(sent.exitCode, 6) << sent.errors;
    EXPECT_TRUE(mentions(sent.errors, "stopped"));
    EXPECT_EQ(receiver.finish().signal, SIGINT);
    EXPECT_TRUE(target.names().empty());
}

TEST(Network, ListenerIsInterruptible)
{
    const TempDir dir;
    Receiver receiver(dir, {});
    receiver.signal(SIGTERM);
    EXPECT_EQ(receiver.finish().signal, SIGTERM);
}

TEST(Network, StandardInputNeedsANameAtTheReceiver)
{
    const TempDir source;
    const TempDir target;
    writeFile(source / "f", pattern(100000));
    const UniqueFd input(::open((source / "f").c_str(), O_RDONLY | O_CLOEXEC));
    RunOptions options = in(source);
    options.input = input.get();
    Receiver receiver(target, {"-o", "named"});
    EXPECT_EQ(run(quick({"send", "-", receiver.address()}), options).exitCode, 0);
    EXPECT_EQ(receiver.finish().exitCode, 0);
    EXPECT_EQ(readFile(target / "named"), pattern(100000));
}

// ---- Secrets -------------------------------------------------------------------------------------------------

TEST(Program, PasswordIsNowhereToBeSeen)
{
    const TempDir dir;
    SlowInput input(dir / "pipe");
    Running program(quick({"encrypt", "pipe", "-o", "out"}), in(dir));
    input.write(pattern(100000));
    ASSERT_TRUE(eventually([&] { return hasTemporaryFile(dir); }));
    const std::string process = "/proc/" + std::to_string(program.pid()) + "/";
    EXPECT_EQ(textOf(readFile(process + "cmdline")).find("battery"), std::string::npos);
    const std::string limits = textOf(readFile(process + "limits"));
    EXPECT_NE(limits.find("Max core file size        0                    0"), std::string::npos) << limits;
    input.fd.reset();
    const Result r = program.finish();
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ((r.output + r.errors).find("battery"), std::string::npos);
}

TEST(Network, NothingSecretIsPrinted)
{
    const TempDir source;
    const TempDir target;
    writeFile(source / "f", bytesOf("the content of the file"));
    // Encrypting gives a container to compare with; both commands print through the same functions.
    const Result encrypted = run(quick({"encrypt", "f"}), in(source));
    ASSERT_EQ(encrypted.exitCode, 0);
    const Bytes container = readFile(source / "f.fls");
    RawHeader raw{};
    std::copy_n(container.begin(), raw.size(), raw.begin());
    const KeyedHeader header = KeyedHeader::unlock(raw, secret("correct horse battery"), ReadLimits());
    const Result decrypted = run({"decrypt", "f.fls", "-o", "g"}, in(source));
    Receiver receiver(target, {});
    const Result sent = run(quick({"send", "f", receiver.address()}), in(source));
    const Result received = receiver.finish();
    EXPECT_EQ(received.exitCode, 0);

    const std::string shown = encrypted.output + encrypted.errors + decrypted.output + decrypted.errors + sent.output +
                              sent.errors + received.output + received.errors;
    EXPECT_EQ(shown.find("battery"), std::string::npos);
    EXPECT_EQ(shown.find("the content"), std::string::npos);
    EXPECT_EQ(shown.find(toHex(header.keys().encryption).substr(0, 8)), std::string::npos);
    EXPECT_EQ(shown.find(toHex(header.keys().mac).substr(0, 8)), std::string::npos);
    EXPECT_LT(shown.size(), 1000u) << "a few lines, whatever the size of the file: " << shown;
    for (const char c : shown)
        ASSERT_TRUE(c == '\n' || (c >= ' ' && c <= '~')) << "unprintable byte in the output";
}

} // namespace
} // namespace filelock::test
