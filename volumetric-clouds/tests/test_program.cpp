// The program as it is started from a shell.
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "common.hpp"

namespace fs = std::filesystem;

namespace {

struct Result {
    int status = -1;
    std::string out;
    std::string error;
};

std::string folder() {
    static const std::string path = [] {
        const std::string p = testing::TempDir() + "program-" + std::to_string(getpid());
        fs::create_directories(p);
        return p;
    }();
    return path;
}

std::string contentOf(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

pid_t start(const std::vector<std::string>& arguments, const std::string& id, long fileLimit = -1) {
    const std::string where = folder();  // before the fork: the name has the number of this process
    const pid_t child = fork();
    if (child != 0) return child;
    if (chdir(where.c_str()) != 0) _exit(99);
    const int out = open((id + ".out").c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    const int error = open((id + ".err").c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    dup2(out, 1);
    dup2(error, 2);
    unsetenv("DISPLAY");
    unsetenv("WAYLAND_DISPLAY");
    if (fileLimit >= 0) {
        const rlimit limit{static_cast<rlim_t>(fileLimit), static_cast<rlim_t>(fileLimit)};
        setrlimit(RLIMIT_FSIZE, &limit);
    }
    std::vector<char*> argv{const_cast<char*>(PROGRAM)};
    for (const std::string& a : arguments) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    execv(PROGRAM, argv.data());
    _exit(98);
}

Result finish(pid_t child, const std::string& id) {
    int status = 0;
    waitpid(child, &status, 0);
    Result run;
    run.status = WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status);
    run.out = contentOf(folder() + "/" + id + ".out");
    run.error = contentOf(folder() + "/" + id + ".err");
    return run;
}

Result run(const std::vector<std::string>& arguments, long fileLimit = -1) {
    const std::string id = testing::UnitTest::GetInstance()->current_test_info()->name();
    return finish(start(arguments, id, fileLimit), id);
}

const std::vector<std::string> quick{"--renderer", "cpu", "--size", "32x18", "--set", "quality.shape-size=16", "--set", "quality.detail-size=8"};

std::vector<std::string> quickly(std::vector<std::string> more) {
    more.insert(more.end(), quick.begin(), quick.end());
    return more;
}

TEST(Program, TextsGoToStandardOutput) {
    for (const char* option : {"--help", "--version", "--list-presets", "--list-settings"}) {
        const Result r = run({option});
        EXPECT_EQ(r.status, 0) << option;
        EXPECT_FALSE(r.out.empty()) << option;
        EXPECT_TRUE(r.error.empty()) << option;
    }
    EXPECT_NE(run({"--list-settings"}).out.find("cloud.coverage"), std::string::npos);
    EXPECT_NE(run({"--list-presets"}).out.find("thunderstorm"), std::string::npos);
}

TEST(Program, WrongUseHasStatus2) {
    for (const char* value : {"abc", "nan", "inf", "1e999", "-1"}) {
        const Result r = run(quickly({"--set", std::string("cloud.density=") + value, "--render", "no.ppm"}));
        EXPECT_EQ(r.status, 2) << value;
        EXPECT_NE(r.error.find("cloud.density"), std::string::npos) << r.error;
        EXPECT_NE(r.error.find(value), std::string::npos) << r.error;
        EXPECT_NE(r.error.find("10"), std::string::npos) << r.error;
    }
    const std::vector<std::vector<std::string>> wrong = {
        {"--nonsense"}, {"word"}, {"--set"}, {"--set", "a"}, {"--set", "no.such=1"}, {"--preset", "nothing", "--render", "no.ppm"}, {"--render", "no.jpg"},
        {"--render", "no.ppm", "--size", "0x100"}, {"--render", "no.ppm", "--size", "10"}, {"--render", "no.ppm", "--frames", "3"}, {"--frames", "3"},
        {"--render", "no.ppm", "--renderer", "other"}, {"--render", "no.ppm", "--threads", "0"}, {"--render", "no.ppm", "--seed", "-1"},
        {"--render", "no.ppm", "--terrain", "is-not-there.pgm"}, {"--help", "--version"}, {"--help=1"}};
    for (const auto& arguments : wrong) {
        const Result r = run(arguments);
        EXPECT_EQ(r.status, 2) << arguments[0] << " " << arguments.back();
        EXPECT_FALSE(r.error.empty());
    }
    const Result huge = run({"--render", "no.ppm", "--size", "100000x100000"});
    EXPECT_EQ(huge.status, 2);
    EXPECT_NE(huge.error.find("16384"), std::string::npos);
    EXPECT_FALSE(fs::exists(folder() + "/no.ppm"));
}

TEST(Program, PicturesInAllFormatsAndSeries) {
    for (const char* name : {"a.ppm", "a.pfm", "a.png"}) EXPECT_EQ(run(quickly({"--render", name, "--threads", "2", "--seed", "3", "--time", "4"})).status, 0) << name;
    EXPECT_EQ(contentOf(folder() + "/a.ppm").size(), std::string("P6\n32 18\n255\n").size() + 32 * 18 * 3);
    EXPECT_EQ(contentOf(folder() + "/a.pfm").size(), std::string("PF\n32 18\n-1.0\n").size() + 32 * 18 * 12);
    EXPECT_EQ(contentOf(folder() + "/a.png").substr(1, 3), "PNG");
    EXPECT_EQ(run(quickly({"--render", "s%02d.ppm", "--frames", "2", "--interval", "30"})).status, 0);
    EXPECT_NE(contentOf(folder() + "/s00.ppm"), contentOf(folder() + "/s01.ppm"));
}

TEST(Program, APresetFileGivesExactlyTheSamePicture) {
    std::ofstream(folder() + "/my.preset") << "version = 1\ncloud.coverage = 0.7\nsun.elevation = 9\nseed = 5\nquality.shape-size = 16\nquality.detail-size = 8\n";
    EXPECT_EQ(run({"--preset", "my.preset", "--render", "p.ppm", "--renderer", "cpu", "--size", "32x18"}).status, 0);
    EXPECT_EQ(run(quickly({"--set", "cloud.coverage=0.7", "--set", "sun.elevation=9", "--seed", "5", "--render", "q.ppm"})).status, 0);
    EXPECT_EQ(contentOf(folder() + "/p.ppm"), contentOf(folder() + "/q.ppm"));
    std::ofstream(folder() + "/bad.preset") << "version = 1\ncloud.coverage = 7\n";
    const Result r = run({"--preset", "bad.preset", "--render", "no.ppm"});
    EXPECT_EQ(r.status, 2);
    EXPECT_NE(r.error.find("bad.preset:2"), std::string::npos) << r.error;
}

// The names of the files that are still being written.
std::string halfFiles() {
    std::string names;
    for (const auto& entry : fs::directory_iterator(folder()))
        if (const std::string name = entry.path().filename(); name.find(".new") != std::string::npos) names += name + " ";
    return names;
}

TEST(Program, FilesThatCannotBeWritten) {
    fs::remove(folder() + "/full.ppm");
    fs::create_symlink("/dev/full", folder() + "/full.ppm");
    EXPECT_EQ(run(quickly({"--render", "full.ppm"})).status, 2);
    EXPECT_TRUE(fs::exists("/dev/full"));
    for (const char* name : {"limit.ppm", "limit.png"}) {
        const Result r = run(quickly({"--render", name}), 100);
        EXPECT_EQ(r.status, 2) << name;
        EXPECT_FALSE(fs::exists(folder() + "/" + name)) << name;
    }
    // A picture that was there before is only replaced by a complete one, also behind a link.
    std::ofstream(folder() + "/kept.ppm") << "old";
    fs::remove(folder() + "/link.ppm");
    fs::create_symlink("kept.ppm", folder() + "/link.ppm");
    for (const char* name : {"kept.ppm", "link.ppm"}) EXPECT_EQ(run(quickly({"--render", name}), 100).status, 2) << name;
    EXPECT_EQ(contentOf(folder() + "/kept.ppm"), "old");
    fs::permissions(folder() + "/kept.ppm", fs::perms::owner_read | fs::perms::owner_write);
    EXPECT_EQ(run(quickly({"--render", "link.ppm"})).status, 0);
    EXPECT_TRUE(fs::is_symlink(folder() + "/link.ppm"));
    EXPECT_GT(contentOf(folder() + "/kept.ppm").size(), 1000U);
    EXPECT_EQ(fs::status(folder() + "/kept.ppm").permissions(), fs::perms::owner_read | fs::perms::owner_write);
    EXPECT_TRUE(halfFiles().empty()) << halfFiles();
    std::ofstream(folder() + "/plain") << "x";
    EXPECT_EQ(run(quickly({"--render", "plain/a.ppm"})).status, 2);
}

TEST(Program, SigtermLeavesNoHalfFile) {
    std::ofstream(folder() + "/big.ppm") << "old";
    const pid_t child = start({"--render", "big.ppm", "--renderer", "cpu", "--size", "4000x4000", "--set", "quality.shape-size=16", "--set", "quality.detail-size=8"}, "term");
    for (int i = 0; i < 3000 && halfFiles().empty(); ++i) usleep(10000);
    ASSERT_FALSE(halfFiles().empty());
    kill(child, SIGTERM);
    const Result r = finish(child, "term");
    EXPECT_EQ(r.status, 128 + SIGTERM) << r.error;
    EXPECT_TRUE(halfFiles().empty()) << halfFiles();
    EXPECT_EQ(contentOf(folder() + "/big.ppm"), "old");
}

TEST(Program, WithoutADisplay) {
    for (const std::vector<std::string>& arguments : {std::vector<std::string>{}, {"--info"}}) {
        const Result r = run(arguments);
        EXPECT_EQ(r.status, 1) << r.error;
        EXPECT_FALSE((r.error + r.out).empty());
    }
}

}  // namespace
