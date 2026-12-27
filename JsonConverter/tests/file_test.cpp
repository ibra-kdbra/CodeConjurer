// Reading and replacing files.

#include "support.hpp"

#include <cerrno>
#include <cstddef>
#include <limits>
#include <new>

#ifndef _WIN32
#    include <csignal>
#    include <fcntl.h>
#    include <sys/resource.h>
#    include <sys/stat.h>
#    include <sys/wait.h>
#    include <unistd.h>
#endif
#ifdef __linux__
#    include <linux/capability.h>
#    include <linux/filter.h>
#    include <linux/seccomp.h>
#    include <sys/prctl.h>
#    include <sys/syscall.h>
#endif

namespace fs = std::filesystem;

using json::ErrorCode;
using json::Value;
using test::content_of;
using test::Directory;
using test::put_file;

TEST(Files, ReadAndWrite) {
    const Directory directory;
    const Value value = json::object({{"a", json::array({1, "\xC3\xBC"})}});
    json::write_file(directory / "new.json", value);
    EXPECT_EQ(content_of(directory / "new.json"), "{\"a\":[1,\"\xC3\xBC\"]}");
    EXPECT_EQ(json::read_file(directory / "new.json"), value);
    EXPECT_EQ(json::try_read_file(directory / "new.json").value(), value);
    EXPECT_EQ(directory.entries(), 1U);
}

TEST(Files, ErrorsNameTheFileAndTheReason) {
    const Directory directory;
    const json::ReadResult missing = json::try_read_file(directory / "missing.json");
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code(), ErrorCode::cannot_read);
    EXPECT_NE(missing.error().file().find("missing.json"), std::string::npos);
    EXPECT_FALSE(missing.error().position().has_value());
    test::expect_code(ErrorCode::cannot_read, [&] { json::read_file(directory.path()); });

    put_file(directory / "bad.json", "[1,\n2 3]");
    const json::ReadResult bad = json::try_read_file(directory / "bad.json");
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().code(), ErrorCode::unexpected_character);
    EXPECT_NE(std::string(bad.error().what()).find("bad.json: line 2, column 3: expected ',' or ']' but found '3'"),
              std::string::npos)
        << bad.error().what();
#ifndef _WIN32
    EXPECT_EQ(missing.error().message(), "cannot read the file: No such file or directory");
    EXPECT_EQ(json::try_read_file(directory.path()).error().message(), "cannot read the file: Is a directory");
#endif
}

#ifndef _WIN32
TEST(Files, ALinkInPlaceOfTheNewFileIsNotFollowed) {
    // Somebody who guesses the name of the new file must not be able to redirect what is written.
    const Directory directory;
    put_file(directory / "victim", "old");
    put_file(directory / "target.json", "0");
    const std::string guessed = ".jsonconverter-" + std::to_string(::getpid()) + "-0";
    fs::create_symlink("victim", directory / guessed);
    json::write_file(directory / "target.json", 1);
    EXPECT_EQ(content_of(directory / "victim"), "old");
    EXPECT_EQ(content_of(directory / "target.json"), "1");
    EXPECT_FALSE(fs::is_symlink(directory / "target.json"));
    EXPECT_TRUE(fs::is_symlink(directory / guessed));
    EXPECT_EQ(directory.entries(), 3U);
}
#endif

TEST(Files, LimitOfTheSize) {
    const Directory directory;
    put_file(directory / "a", "[1,2]");
    EXPECT_EQ(json::load_text(directory / "a", 5), "[1,2]");
    test::expect_code(ErrorCode::input_too_large, [&] { json::load_text(directory / "a", 4); });
    json::ReadOptions options;
    options.max_bytes = 4;
    const json::ReadResult result = json::try_read_file(directory / "a", options);
    EXPECT_EQ(result.error().code(), ErrorCode::input_too_large);
    EXPECT_FALSE(result.error().file().empty());
#ifdef __linux__
    // A file without an end.
    test::expect_code(ErrorCode::input_too_large, [&] { json::read_file("/dev/zero", options); });
#endif
}

TEST(Files, LargeFilesAndAnyBytes) {
    const Directory directory;
    std::string text;
    for (int count = 0; count < 300000; ++count) {
        text += static_cast<char>(count % 256);
    }
    json::save_text(directory / "bytes", text);
    EXPECT_EQ(json::load_text(directory / "bytes"), text);
    json::save_text(directory / "bytes", "");
    EXPECT_EQ(json::load_text(directory / "bytes"), "");
}

TEST(Files, AValueThatCannotBeWrittenLeavesTheOldFile) {
    const Directory directory;
    put_file(directory / "a.json", "old");
    test::expect_code(ErrorCode::not_finite,
                      [&] { json::write_file(directory / "a.json", Value(std::numeric_limits<double>::infinity())); });
    EXPECT_EQ(content_of(directory / "a.json"), "old");
    EXPECT_EQ(directory.entries(), 1U);
}

TEST(Files, DirectoryThatDoesNotExist) {
    const Directory directory;
    test::expect_code(ErrorCode::cannot_write, [&] { json::save_text(directory / "none/a.json", "1"); });
    test::expect_code(ErrorCode::cannot_write, [&] { json::save_text(directory.path(), "1"); });
}

#ifndef _WIN32

TEST(Files, PermissionBitsStay) {
    const Directory directory;
    const fs::path file = directory / "a.json";
    for (const mode_t mode : {0600U, 0644U, 0640U, 0666U, 0755U}) {
        put_file(file, "old");
        ASSERT_EQ(::chmod(file.c_str(), mode), 0);
        json::save_text(file, "new");
        struct stat status {};
        ASSERT_EQ(::stat(file.c_str(), &status), 0);
        EXPECT_EQ(status.st_mode & 07777U, mode);
        EXPECT_EQ(content_of(file), "new");
    }
}

TEST(Files, ANewFileFollowsTheUmask) {
    const Directory directory;
    const mode_t before = ::umask(027);
    json::save_text(directory / "a.json", "1");
    ::umask(before);
    struct stat status {};
    ASSERT_EQ(::stat((directory / "a.json").c_str(), &status), 0);
    EXPECT_EQ(status.st_mode & 07777U, 0640U);
}

TEST(Files, OwnerStaysIfTheSystemAllowsIt) {
    if (::geteuid() != 0) {
        GTEST_SKIP() << "only the administrator can give a file away";
    }
    const Directory directory;
    const fs::path file = directory / "a.json";
    put_file(file, "old");
    ASSERT_EQ(::chown(file.c_str(), 12345, 23456), 0);
    json::save_text(file, "new");
    struct stat status {};
    ASSERT_EQ(::stat(file.c_str(), &status), 0);
    EXPECT_EQ(status.st_uid, 12345U);
    EXPECT_EQ(status.st_gid, 23456U);
}

TEST(Files, LinksStayLinks) {
    const Directory directory;
    fs::create_directory(directory / "data");
    put_file(directory / "data/real.json", "old");
    fs::create_symlink("data/real.json", directory / "first");
    fs::create_symlink("first", directory / "second");
    json::save_text(directory / "second", "new");
    EXPECT_TRUE(fs::is_symlink(directory / "first"));
    EXPECT_TRUE(fs::is_symlink(directory / "second"));
    EXPECT_FALSE(fs::is_symlink(directory / "data/real.json"));
    EXPECT_EQ(content_of(directory / "data/real.json"), "new");

    fs::create_symlink("data/later.json", directory / "dangling");
    json::save_text(directory / "dangling", "created");
    EXPECT_TRUE(fs::is_symlink(directory / "dangling"));
    EXPECT_EQ(content_of(directory / "data/later.json"), "created");

    fs::create_symlink("loop", directory / "loop");
    test::expect_code(ErrorCode::cannot_write, [&] { json::save_text(directory / "loop", "1"); });
}

namespace {

// Runs a part of a test in a process of its own and returns its exit status.
template <class Action>
int in_child(Action action) {
    const pid_t child = ::fork();
    if (child == 0) {
        ::_exit(action());
    }
    int status = 0;
    EXPECT_EQ(::waitpid(child, &status, 0), child);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

}  // namespace

TEST(Files, AFailureInTheMiddleLeavesTheOldFile) {
    const Directory directory;
    const fs::path file = directory / "a.json";
    put_file(file, "old");
    const int status = in_child([&file] {
        // No file may grow beyond 1000 bytes.
        ::signal(SIGXFSZ, SIG_IGN);
        const struct rlimit limit {1000, 1000};
        ::setrlimit(RLIMIT_FSIZE, &limit);
        try {
            json::save_text(file, std::string(5000, 'x'));
        } catch (const json::Error& error) {
            return error.code() == ErrorCode::cannot_write ? 0 : 2;
        }
        return 1;
    });
    EXPECT_EQ(status, 0);
    EXPECT_EQ(content_of(file), "old");
    EXPECT_EQ(directory.entries(), 1U) << "the unfinished file is still there";
}

#    ifdef __linux__

TEST(Files, ProtectedDirectoriesAndFiles) {
    const Directory directory;
    const fs::path file = directory / "a.json";
    put_file(file, "old");
    constexpr int cannot_be_tested = 77;
    const auto try_to_save = [&file] {
        // Permission bits do not stop the administrator, unless this ability is given up.
        if (::geteuid() == 0) {
            struct __user_cap_header_struct header {_LINUX_CAPABILITY_VERSION_3, 0};
            struct __user_cap_data_struct data[2] {};
            if (::syscall(SYS_capget, &header, data) != 0) {
                return cannot_be_tested;
            }
            data[0].effective &= ~(1U << static_cast<unsigned>(CAP_DAC_OVERRIDE));
            if (::syscall(SYS_capset, &header, data) != 0) {
                return cannot_be_tested;
            }
        }
        try {
            json::save_text(file, "new");
        } catch (const json::Error& error) {
            return error.message() == "cannot write the file: Permission denied" ? 0 : 2;
        }
        return 1;
    };

    fs::permissions(directory.path(), fs::perms::owner_read | fs::perms::owner_exec);
    const int in_protected_directory = in_child(try_to_save);
    fs::permissions(directory.path(), fs::perms::owner_all);
    if (in_protected_directory == cannot_be_tested) {
        GTEST_SKIP() << "the abilities of the administrator cannot be given up here";
    }
    EXPECT_EQ(in_protected_directory, 0);
    EXPECT_EQ(content_of(file), "old");

    fs::permissions(file, fs::perms::owner_read);
    EXPECT_EQ(in_child(try_to_save), 0);
    EXPECT_EQ(content_of(file), "old");
    EXPECT_EQ(directory.entries(), 1U);
}

TEST(Files, NothingIsLeftBehindByAProgramThatIsKilled) {
    const Directory directory;
    const fs::path file = directory / "a.json";
    put_file(file, "old");
    const int unnamed = ::open(directory.path().c_str(), O_TMPFILE | O_WRONLY, 0600);
    if (unnamed < 0) {
        GTEST_SKIP() << "this file system has no files without a name";
    }
    ::close(unnamed);
    const int status = in_child([&file] {
        // The system kills the program as soon as a file grows beyond 1000 bytes.
        const struct rlimit no_core {0, 0};
        ::setrlimit(RLIMIT_CORE, &no_core);
        ::signal(SIGXFSZ, SIG_DFL);
        const struct rlimit limit {1000, 1000};
        ::setrlimit(RLIMIT_FSIZE, &limit);
        json::save_text(file, std::string(5000, 'x'));
        return 0;
    });
    EXPECT_EQ(status, -1) << "the program was not killed";
    EXPECT_EQ(content_of(file), "old");
    EXPECT_EQ(directory.entries(), 1U);
}

namespace {

// From now on this process cannot give a name to a file that has none, as on some systems.
bool forbid_naming_files() {
    struct sock_filter filter[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_linkat, 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    struct sock_fprog program {4, filter};
    return ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0 && ::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) == 0;
}

}  // namespace

TEST(Files, SystemsWhereNewFilesNeedANameFromTheStart) {
    const Directory directory;
    const fs::path file = directory / "a.json";
    put_file(file, "old");
    ASSERT_EQ(::chmod(file.c_str(), 0640), 0);
    constexpr int cannot_be_tested = 77;
    const int status = in_child([&] {
        if (!forbid_naming_files()) {
            return cannot_be_tested;
        }
        // A link in place of the new file must not be followed here either.
        fs::create_symlink("victim", directory / (".jsonconverter-" + std::to_string(::getpid()) + "-0"));
        json::save_text(file, "new");
        struct stat after {};
        if (::stat(file.c_str(), &after) != 0 || (after.st_mode & 07777U) != 0640U || content_of(file) != "new") {
            return 1;
        }
        if (fs::exists(directory / "victim") || directory.entries() != 2) {
            return 2;
        }
        ::signal(SIGXFSZ, SIG_IGN);
        const struct rlimit limit {1000, 1000};
        ::setrlimit(RLIMIT_FSIZE, &limit);
        if (!test::error_of([&] { json::save_text(file, std::string(5000, 'x')); })) {
            return 3;
        }
        return content_of(file) == "new" && directory.entries() == 2 ? 0 : 4;
    });
    if (status == cannot_be_tested) {
        GTEST_SKIP() << "the system calls of a process cannot be restricted here";
    }
    EXPECT_EQ(status, 0);
}

TEST(Files, AFileThatIsOpenAlreadyIsWrittenAtItsPlace) {
    const Directory directory;
    const fs::path file = directory / "a.txt";
    put_file(file, "0123456789");
    const int number = ::open(file.c_str(), O_WRONLY);
    ASSERT_GE(number, 0);
    ASSERT_EQ(::lseek(number, 2, SEEK_SET), 2);
    for (const std::string directory_of_open_files : {"/dev/fd/", "/proc/self/fd/"}) {
        json::save_text(directory_of_open_files + std::to_string(number), "ab");
    }
    EXPECT_EQ(::write(number, "c", 1), 1);
    EXPECT_EQ(content_of(file), "01ababc789");
    ::close(number);
    EXPECT_EQ(directory.entries(), 1U);
    test::expect_code(ErrorCode::cannot_write, [number] { json::save_text("/dev/fd/" + std::to_string(number), "x"); });

    // Elsewhere a number is a name like others.
    json::save_text(directory / "1", "one");
    EXPECT_EQ(content_of(directory / "1"), "one");
}

TEST(Files, AFileThatClaimsAnAbsurdSize) {
    // A file with one large hole. Only some file systems, such as tmpfs, allow the largest size.
    for (const fs::path& place : {fs::temp_directory_path(), fs::path("/dev/shm")}) {
        std::string name = (place / "jsonconverter-test-XXXXXX").string();
        const int number = ::mkstemp(name.data());
        if (number < 0) {
            continue;
        }
        const bool possible = ::ftruncate(number, std::numeric_limits<off_t>::max()) == 0;
        ::close(number);
        if (possible) {
            EXPECT_THROW(json::load_text(name), std::bad_alloc);
            json::ReadOptions options;
            options.max_bytes = 100;
            EXPECT_EQ(json::try_read_file(name, options).error().code(), ErrorCode::input_too_large);
        }
        ::unlink(name.c_str());
        if (possible) {
            return;
        }
    }
    GTEST_SKIP() << "no file system here allows a file of that size";
}

TEST(Files, DevicesAreWrittenDirectly) {
    json::save_text("/dev/null", "text");
    EXPECT_TRUE(fs::is_character_file("/dev/null"));
    const std::optional<json::Error> error = test::error_of([] { json::save_text("/dev/full", "text"); });
    ASSERT_TRUE(error);
    EXPECT_EQ(error->code(), ErrorCode::cannot_write);
    EXPECT_STREQ(error->what(), "/dev/full: cannot write the file: No space left on device");
    EXPECT_TRUE(fs::is_character_file("/dev/full"));
}

#    endif
#else

TEST(Files, DevicesAreWrittenDirectly) { EXPECT_NO_THROW(json::save_text("NUL", "text")); }

TEST(Files, WriteProtectedFilesStay) {
    const Directory directory;
    const fs::path file = directory / "a.json";
    put_file(file, "old");
    fs::permissions(file, fs::perms::owner_read);
    test::expect_code(ErrorCode::cannot_write, [&] { json::save_text(file, "new"); });
    fs::permissions(file, fs::perms::owner_all);
    EXPECT_EQ(content_of(file), "old");
    EXPECT_EQ(directory.entries(), 1U);
}

#endif
