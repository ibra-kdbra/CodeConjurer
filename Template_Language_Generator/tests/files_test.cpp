// What happens to files that exist, and what is left after an error.
#include <gtest/gtest.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app/files.hpp"
#include "core/errors.hpp"
#include "support.hpp"

using namespace support;

namespace {

// Runs cgen and expects that it fails and changes nothing.
Result expect_no_change(const std::vector<std::string>& arguments, const Surroundings& setup, int status = 1) {
    const auto before = snapshot(setup.directory);
    const Result result = run_cgen(arguments, setup);
    EXPECT_EQ(result.status, status) << result.errors;
    EXPECT_EQ(result.output, "");
    EXPECT_EQ(result.errors.rfind("cgen: ", 0), 0U) << result.errors;
    EXPECT_EQ(snapshot(setup.directory), before);
    return result;
}

}  // namespace

TEST(Files, ExistingTargets) {
    const TemporaryDirectory work;
    const Surroundings here{work.path()};
    write_file(work / "project/README.md", "mine");
    write_file(work / "file", "mine");
    fs::create_directory(work / "elsewhere");
    fs::create_symlink("elsewhere", work / "link");
    fs::create_symlink("missing", work / "dangling");
    for (const char* name : {"project", "file", "link", "dangling"}) {
        const Result result = expect_no_change({name}, here);
        EXPECT_EQ(result.errors, "cgen: " + std::string(name) + " exists already\n");
    }
}

TEST(Files, EmptyDirectoryIsAccepted) {
    const TemporaryDirectory work;
    fs::create_directory(work / "demo");
    fs::permissions(work / "demo", fs::perms::owner_all);
    EXPECT_EQ(run_cgen({"demo"}, {work.path()}).status, 0);
    EXPECT_TRUE(fs::exists(work / "demo/README.md"));
    EXPECT_EQ(fs::status(work / "demo").permissions(), fs::perms::owner_all);
}

TEST(Files, InPlace) {
    const TemporaryDirectory work;
    write_file(work / "notes.txt", "mine");
    const Result result = run_cgen({"demo", "--in-place"}, {work.path()});
    EXPECT_EQ(result.status, 0) << result.errors;
    EXPECT_EQ(result.output, "Created the project in the working directory\n\n  make && make check\n  ./out/bin/demo\n");
    EXPECT_EQ(read_file(work / "notes.txt"), "mine");
    EXPECT_TRUE(fs::exists(work / "src/main.c"));
    EXPECT_FALSE(fs::exists(work / "demo"));
}

TEST(Files, InPlaceNamesAllConflicts) {
    const TemporaryDirectory work;
    write_file(work / "README.md", "mine");
    write_file(work / ".gitignore", "mine");
    write_file(work / "src/main.c", "mine");
    const Result result = expect_no_change({"demo", "--in-place"}, {work.path()});
    for (const char* path : {"README.md", ".gitignore", "src/main.c"}) {
        EXPECT_NE(result.errors.find("cgen: " + std::string(path) + " exists already\n"), std::string::npos) << result.errors;
    }
}

TEST(Files, KeepExisting) {
    const TemporaryDirectory work;
    write_file(work / "README.md", "mine");
    write_file(work / "src/main.c", "mine");
    write_file(work / "src/other.c", "mine");
    const Result dry = run_cgen({"demo", "--in-place", "--keep-existing", "--dry-run"}, {work.path()});
    EXPECT_EQ(dry.output, ".gitignore\nCMakeLists.txt\nLICENSE\nMakefile\nsrc/greeting.c\nsrc/greeting.h\n"
                          "tests/test_greeting.c\n");
    const Result result = run_cgen({"demo", "--in-place", "--keep-existing"}, {work.path()});
    EXPECT_EQ(result.status, 0) << result.errors;
    EXPECT_NE(result.output.find("Kept README.md\nKept src/main.c\n"), std::string::npos) << result.output;
    for (const char* path : {"README.md", "src/main.c", "src/other.c"}) {
        EXPECT_EQ(read_file(work / path), "mine");
    }
    EXPECT_TRUE(fs::exists(work / "src/greeting.c"));
}

TEST(Files, FileWhereADirectoryIsNeeded) {
    const TemporaryDirectory work;
    write_file(work / "src", "mine");
    fs::create_directory(work / "Makefile");
    for (const char* option : {"--yes", "--keep-existing"}) {
        const Result result = expect_no_change({"demo", "--in-place", option}, {work.path()});
        EXPECT_NE(result.errors.find("cgen: src is in the way\n"), std::string::npos) << result.errors;
        EXPECT_NE(result.errors.find("cgen: Makefile is in the way\n"), std::string::npos) << result.errors;
    }
}

TEST(Files, LinksAreNeverFollowed) {
    const TemporaryDirectory work;
    const TemporaryDirectory outside;
    write_file(outside / "victim", "mine");
    fs::create_directory_symlink(outside.path(), work / "src");
    for (const char* option : {"--yes", "--keep-existing"}) {
        expect_no_change({"demo", "--in-place", option}, {work.path()});
    }
    fs::remove(work / "src");
    fs::create_symlink(outside / "victim", work / "README.md");
    fs::create_symlink(outside / "new", work / "LICENSE");
    expect_no_change({"demo", "--in-place"}, {work.path()});
    EXPECT_EQ(run_cgen({"demo", "--in-place", "--keep-existing"}, {work.path()}).status, 0);
    EXPECT_EQ(files_below(outside.path()), std::vector<std::string>{"victim"});
    EXPECT_EQ(read_file(outside / "victim"), "mine");
}

// A link or file that appears after the check, just before the file is created.
TEST(Files, WriterCreatesExclusively) {
    const TemporaryDirectory work;
    write_file(work / "outside/victim", "mine");
    fs::create_directory(work / "root");
    const cgen::Descriptor root = cgen::open_directory(work / "root");
    fs::create_symlink("../outside/victim", work / "root/b");
    const auto before = snapshot(work.path());
    {
        cgen::TreeWriter writer(root.get(), "root");
        EXPECT_THROW(writer.write({{"a", "x"}, {"d/e/f", "x"}, {"b", "x"}}), cgen::Failure);
    }
    EXPECT_EQ(snapshot(work.path()), before);
    fs::create_directory_symlink("../outside", work / "root/c");
    {
        cgen::TreeWriter writer(root.get(), "root");
        EXPECT_THROW(writer.write({{"a", "x"}, {"c/new", "x"}}), cgen::Failure);
    }
    EXPECT_FALSE(fs::exists(work / "outside/new"));
    EXPECT_FALSE(fs::exists(work / "root/a"));
}

// Only what the run has created is removed, not what somebody else has put there meanwhile.
TEST(Files, WriterLeavesFilesOfOthers) {
    const TemporaryDirectory work;
    const cgen::Descriptor root = cgen::open_directory(work.path());
    {
        cgen::TreeWriter writer(root.get(), "");
        writer.write({{"a", "x"}, {"d/b", "x"}});
        fs::remove(work / "a");
        write_file(work / "keep", "");
        write_file(work / "a", "somebody else");
        testing::internal::CaptureStderr();
        write_file(work / "d/c", "somebody else");
    }
    EXPECT_NE(testing::internal::GetCapturedStderr().find("d cannot be removed"), std::string::npos);
    EXPECT_EQ(files_below(work.path()), (std::vector<std::string>{"a", "d/c", "keep"}));
    EXPECT_EQ(read_file(work / "a"), "somebody else");
}

TEST(Files, PublishingNeverReplaces) {
    const TemporaryDirectory work;
    const cgen::Descriptor parent = cgen::open_directory(work.path());
    for (const char* kind : {"file", "directory", "link"}) {
        const std::string name = kind;
        {
            cgen::NewDirectory directory(parent.get(), "", name);
            if (name == "file") {
                write_file(work / name, "mine");
            } else if (name == "directory") {
                write_file(work / name / "x", "mine");
            } else {
                fs::create_directory(work / "empty");
                fs::create_directory_symlink("empty", work / name);
            }
            EXPECT_THROW(directory.publish(), cgen::Failure);
        }
    }
    EXPECT_EQ(files_below(work.path()), (std::vector<std::string>{"directory/x", "file", "link"}));
}

TEST(Files, ReadOnlyDirectory) {
    const TemporaryDirectory work;
    fs::create_directory(work / "locked");
    fs::permissions(work / "locked", fs::perms::owner_read | fs::perms::owner_exec);
    if (access((work / "locked").c_str(), W_OK) == 0) {
        if (!has_program("setpriv")) {
            GTEST_SKIP() << "root can write everywhere";
        }
        // Without its capabilities root is an ordinary user.
        std::vector<std::string> command = {"setpriv", "--bounding-set=-all", "--inh-caps=-all", CGEN_PROGRAM, "--no-config", "demo"};
        const Result result = run(command, {work / "locked", clean_environment()});
        if (result.errors.find("setpriv") != std::string::npos) {
            GTEST_SKIP() << "the capabilities cannot be given up: " << result.errors;
        }
        EXPECT_EQ(result.status, 1) << result.output;
        EXPECT_EQ(result.errors, "cgen: demo: cannot be created: Permission denied\n");
        command.push_back("--in-place");
        EXPECT_EQ(run(command, {work / "locked", clean_environment()}).status, 1);
    } else {
        EXPECT_EQ(expect_no_change({"demo"}, {work / "locked"}).errors, "cgen: demo: cannot be created: Permission denied\n");
        expect_no_change({"demo", "--in-place"}, {work / "locked"});
    }
    EXPECT_TRUE(snapshot(work / "locked").empty());
}

// The limit is reached in the middle of a file.
TEST(Files, FileSizeLimit) {
    const TemporaryDirectory work;
    Surroundings setup{work.path()};
    write_file(work / "src/mine.c", "mine");
    for (const int limit : {0, 1000, 3000}) {
        setup.file_size_limit = limit;
        // The messages go to a file too, so the limit must leave room for them.
        const auto before = snapshot(work.path());
        EXPECT_EQ(run_cgen({"demo", "--license", "Apache-2.0"}, setup).status, 1);
        EXPECT_EQ(run_cgen({"demo", "--license", "Apache-2.0", "--in-place"}, setup).status, 1);
        EXPECT_EQ(snapshot(work.path()), before);
    }
    setup.file_size_limit = 3000;
    EXPECT_NE(run_cgen({"demo", "--license", "Apache-2.0"}, setup).errors.find("cannot be written: File too large"), std::string::npos);
}

// A signal at many different moments: either everything is there or nothing.
TEST(Files, InterruptedWhileWriting) {
    const TemporaryDirectory work;
    int interrupted = 0;
    int finished = 0;
    for (int i = 0; i < 60; ++i) {
        const pid_t process = fork();
        if (process == 0) {
            for (const auto& [name, value] : clean_environment()) {
                setenv(name.c_str(), value.c_str(), 1);
            }
            if (chdir(work.path().c_str()) == 0 && freopen("/dev/null", "w", stdout) != nullptr) {
                execl(CGEN_PROGRAM, "cgen", "--no-config", "demo", "--commit", static_cast<char*>(nullptr));
            }
            _exit(127);
        }
        usleep(static_cast<useconds_t>(i * 700));
        kill(process, i % 2 == 0 ? SIGINT : SIGTERM);
        int status = 0;
        waitpid(process, &status, 0);
        if (WIFSIGNALED(status)) {
            ++interrupted;
            EXPECT_EQ(WTERMSIG(status), i % 2 == 0 ? SIGINT : SIGTERM);
            EXPECT_TRUE(snapshot(work.path()).empty()) << "after " << i * 700 << " microseconds";
        } else {
            ++finished;
            EXPECT_EQ(WEXITSTATUS(status), 0);
            EXPECT_EQ(run({"git", "-C", work / "demo", "status", "--porcelain"}, {{}, clean_environment()}).output, "");
            EXPECT_EQ(run({"git", "-C", work / "demo", "log", "--oneline"}, {{}, clean_environment()}).status, 0);
            fs::remove_all(work / "demo");
        }
    }
    EXPECT_GT(interrupted, 0);
    RecordProperty("interrupted", interrupted);
    RecordProperty("finished", finished);
}
