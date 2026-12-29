#include <gtest/gtest.h>
#include <unistd.h>

#include "support.hpp"

using namespace support;

namespace {

std::string git(const fs::path& directory, std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"git", "-C", directory.string()});
    const Result result = run(arguments, {{}, clean_environment()});
    EXPECT_EQ(result.status, 0) << result.errors;
    return result.output;
}

void expect_no_change(const std::vector<std::string>& arguments, const Surroundings& setup, const std::string& message) {
    const auto before = snapshot(setup.directory);
    const Result result = run_cgen(arguments, setup);
    EXPECT_EQ(result.status, 1) << result.errors;
    EXPECT_NE(result.errors.find(message), std::string::npos) << result.errors;
    EXPECT_EQ(snapshot(setup.directory), before);
}

class Git : public testing::Test {
protected:
    void SetUp() override {
        if (!has_program("git")) {
            GTEST_SKIP() << "git is not installed";
        }
    }
    TemporaryDirectory work;
};

}  // namespace

TEST_F(Git, RepositoryOnly) {
    EXPECT_EQ(run_cgen({"demo", "--git"}, {work.path()}).status, 0);
    EXPECT_EQ(git(work / "demo", {"branch", "--show-current"}), "main\n");
    EXPECT_NE(run({"git", "-C", work / "demo", "log"}, {{}, clean_environment()}).status, 0);
    EXPECT_NE(git(work / "demo", {"status", "--porcelain"}).find("?? README.md"), std::string::npos);
}

TEST_F(Git, NothingWithoutQuestionsAndOption) {
    EXPECT_EQ(run_cgen({"demo"}, {work.path()}).status, 0);
    EXPECT_FALSE(fs::exists(work / "demo/.git"));
    write_file(work / "config", "git = init\n");
    EXPECT_EQ(run_cgen({"second", "--config", "config"}, {work.path()}).status, 0);
    EXPECT_TRUE(fs::exists(work / "second/.git"));
    EXPECT_EQ(run_cgen({"third", "--config", "config", "--no-git"}, {work.path()}).status, 0);
    EXPECT_FALSE(fs::exists(work / "third/.git"));
}

TEST_F(Git, CommitOfAllFiles) {
    // Also files that the user ignores everywhere.
    write_file(work / "home/ignore", "*.md\nLICENSE\n");
    write_file(work / "home/.gitconfig", "[core]\n\texcludesFile = " + (work / "home/ignore").string() +
                                             "\n[init]\n\tdefaultBranch = trunk\n");
    const Surroundings setup{work.path(), {{"HOME", work / "home"}}};
    EXPECT_EQ(run_cgen({"demo", "--commit", "--no-config"}, setup).status, 0);
    EXPECT_EQ(git(work / "demo", {"rev-list", "--count", "HEAD"}), "1\n");
    EXPECT_EQ(git(work / "demo", {"status", "--porcelain"}), "");
    EXPECT_EQ(git(work / "demo", {"ls-tree", "-r", "--name-only", "HEAD"}),
              ".gitignore\nCMakeLists.txt\nLICENSE\nMakefile\nREADME.md\nsrc/greeting.c\nsrc/greeting.h\nsrc/main.c\n"
              "tests/test_greeting.c\n");
    EXPECT_EQ(git(work / "demo", {"branch", "--show-current"}), "trunk\n");
    EXPECT_EQ(git(work / "demo", {"log", "--format=%an <%ae>"}), "Test Person <test@example.org>\n");
}

TEST_F(Git, CommitInPlaceHoldsOnlyTheCreatedFiles) {
    write_file(work / "notes.txt", "mine");
    write_file(work / "README.md", "mine");
    EXPECT_EQ(run_cgen({"demo", "--commit", "--in-place", "--keep-existing"}, {work.path()}).status, 0);
    const std::string files = git(work.path(), {"ls-tree", "-r", "--name-only", "HEAD"});
    EXPECT_NE(files.find("Makefile\n"), std::string::npos);
    EXPECT_EQ(files.find("notes.txt"), std::string::npos);
    EXPECT_EQ(files.find("README.md"), std::string::npos);
}

TEST_F(Git, NameAndAddressAreMissing) {
    Surroundings setup{work.path(), {{"GIT_AUTHOR_NAME", ""}, {"GIT_AUTHOR_EMAIL", ""}, {"GIT_COMMITTER_NAME", ""}, {"GIT_COMMITTER_EMAIL", ""}}};
    setup.without = {"EMAIL"};
    expect_no_change({"demo", "--commit"}, setup, "git config --global user.name");
    expect_no_change({"demo", "--commit", "--in-place"}, setup, "git config --global user.email");
    // A repository without a commit needs neither.
    EXPECT_EQ(run_cgen({"demo", "--git"}, setup).status, 0);
}

TEST_F(Git, InsideOfAWorkTree) {
    git(work.path(), {"init", "--quiet"});
    write_file(work / "tracked", "one");
    write_file(work / "sub/other", "one");
    git(work.path(), {"add", "."});
    git(work.path(), {"commit", "--quiet", "-m", "first"});
    write_file(work / "tracked", "unfinished");
    write_file(work / "untracked", "unfinished");
    const std::string before = git(work.path(), {"status", "--porcelain"});
    for (const char* option : {"--git", "--commit"}) {
        expect_no_change({"demo", option}, {work.path()}, "--no-git");
        expect_no_change({"demo", option, "--in-place"}, {work.path()}, "--no-git");
        expect_no_change({"demo", option}, {work / "sub"}, "--no-git");
        expect_no_change({"demo", option}, {work / ".git"}, "--no-git");
    }
    EXPECT_EQ(git(work.path(), {"status", "--porcelain"}), before);
    EXPECT_EQ(git(work.path(), {"rev-list", "--count", "HEAD"}), "1\n");
    EXPECT_EQ(run_cgen({"demo", "--no-git"}, {work.path()}).status, 0);
}

TEST_F(Git, HooksAreNotRun) {
    write_file(work / "home/hooks/pre-commit", "#!/bin/sh\nexit 1\n");
    write_file(work / "home/hooks/prepare-commit-msg", "#!/bin/sh\nexit 1\n");
    for (const char* hook : {"pre-commit", "prepare-commit-msg"}) {
        fs::permissions(work / "home/hooks" / hook, fs::perms::owner_exec, fs::perm_options::add);
    }
    fs::create_directories(work / "home/template");
    fs::copy(work / "home/hooks", work / "home/template/hooks");
    write_file(work / "home/.gitconfig", "[core]\n\thooksPath = " + (work / "home/hooks").string() +
                                             "\n[init]\n\ttemplateDir = " + (work / "home/template").string() +
                                             "\n[commit]\n\tgpgSign = true\n[gpg]\n\tprogram = false\n");
    const Surroundings setup{work.path(), {{"HOME", work / "home"}, {"GIT_EDITOR", "false"}}};
    const Result result = run_cgen({"demo", "--commit", "--no-config"}, setup);
    EXPECT_EQ(result.status, 0) << result.errors;
}

TEST_F(Git, VariablesDoNotRedirect) {
    fs::create_directory(work / "other");
    git(work / "other", {"init", "--quiet"});
    const auto before = snapshot(work / "other");
    fs::create_directory(work / "new");
    const Surroundings setup{work / "new",
                      {{"GIT_DIR", work / "other/.git"}, {"GIT_WORK_TREE", work / "other"}, {"GIT_INDEX_FILE", work / "index"}}};
    EXPECT_EQ(run_cgen({"demo", "--commit"}, setup).status, 0);
    EXPECT_EQ(git(work / "new/demo", {"rev-list", "--count", "HEAD"}), "1\n");
    EXPECT_EQ(snapshot(work / "other"), before);
    EXPECT_FALSE(fs::exists(work / "index"));
}

TEST_F(Git, GitIsMissing) {
    fs::create_directory(work / "empty");
    const Surroundings setup{work.path(), {{"PATH", work / "empty"}}};
    expect_no_change({"demo", "--git"}, setup, "git is not installed");
    expect_no_change({"demo", "--commit"}, setup, "git is not installed");
    EXPECT_EQ(run_cgen({"demo"}, setup).status, 0);
}

// git itself fails after the files have been written: everything goes away again.
TEST_F(Git, GitFails) {
    write_file(work / "bin/git",
               "#!/bin/sh\ncase \"$*\" in\n*rev-parse*) echo 'fatal: not a git repository' >&2; exit 128;;\n"
               "*\" commit \"*) echo 'fatal: no luck' >&2; exit 1;;\n*) PATH=${PATH#*:}; exec git \"$@\";;\nesac\n");
    fs::permissions(work / "bin/git", fs::perms::owner_all);
    const std::string path = (work / "bin").string() + ":" + getenv("PATH");
    fs::create_directory(work / "place");
    const Surroundings setup{work / "place", {{"PATH", path}}};
    expect_no_change({"demo", "--commit"}, setup, "git cannot make the first commit: fatal: no luck");
    write_file(work / "place/src/mine.c", "mine");
    expect_no_change({"demo", "--commit", "--in-place"}, setup, "no luck");
}
