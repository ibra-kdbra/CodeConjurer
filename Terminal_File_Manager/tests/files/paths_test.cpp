// Paths, the start directory, names in lists and the order of entries.
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <random>

#include "files/entry.hpp"
#include "files/order.hpp"
#include "files/paths.hpp"
#include "start.hpp"
#include "support/sandbox.hpp"

namespace {

using files::Entry;
using files::Kind;
using files::Order;
using files::SortBy;
using test::Sandbox;

TEST(Paths, PartsAndNormalForm) {
    EXPECT_EQ(files::join("/a", "b"), "/a/b");
    EXPECT_EQ(files::join("/", "b"), "/b");
    EXPECT_EQ(files::parent_of("/a/b"), "/a");
    EXPECT_EQ(files::parent_of("/a"), "/");
    EXPECT_EQ(files::parent_of("/"), "/");
    EXPECT_EQ(files::name_of("/a/b c"), "b c");
    EXPECT_EQ(files::name_of("/"), "");
    EXPECT_EQ(files::normalized("//a/./b//../c/"), "/a/c");
    EXPECT_EQ(files::normalized("/../.."), "/");
    EXPECT_EQ(files::normalized("/a/..."), "/a/...");
}

TEST(Paths, Tilde) {
    EXPECT_EQ(files::with_tilde("/home/anna", "/home/anna"), "~");
    EXPECT_EQ(files::with_tilde("/home/anna/x", "/home/anna"), "~/x");
    EXPECT_EQ(files::with_tilde("/home/annabel", "/home/anna"), "/home/annabel");
    EXPECT_EQ(files::with_tilde("/x", "/"), "/x");
    EXPECT_EQ(files::with_tilde("/x", ""), "/x");
    EXPECT_EQ(files::without_tilde("~", "/home/anna"), "/home/anna");
    EXPECT_EQ(files::without_tilde("~/x", "/home/anna"), "/home/anna/x");
    EXPECT_EQ(files::without_tilde("~x", "/home/anna"), "~x");
    EXPECT_EQ(files::without_tilde("a/~", "/home/anna"), "a/~");
}

TEST(Paths, LongerThanTheSystemAccepts) {
    const Sandbox sandbox;
    files::Os os;
    std::string path = sandbox.path();
    auto place = std::make_unique<files::Handle>(files::open_directory(os, path));
    const std::string name(250, 'd');
    while (path.size() < 3 * PATH_MAX) {
        ASSERT_EQ(os.make_directory(place->get(), name, 0755), 0);
        *place = files::open_below(os, place->get(), name);
        path += "/" + name;
    }
    struct stat expected {};
    struct stat found {};
    ASSERT_EQ(os.stat_file(place->get(), expected), 0);
    ASSERT_EQ(os.stat_file(files::open_directory(os, path).get(), found), 0);
    EXPECT_EQ(found.st_ino, expected.st_ino);
    EXPECT_THROW(files::open_directory(os, path + "/missing"), files::Failure);
    EXPECT_TRUE(files::is_inside(os, place->get(), test::status(sandbox.path()).st_dev, test::status(sandbox.path()).st_ino));
}

TEST(Paths, WhatLiesInsideOfWhat) {
    const Sandbox sandbox;
    sandbox.directory("a");
    sandbox.directory("a/b");
    sandbox.directory("ab");
    sandbox.link("link", "a/b");
    files::Os os;
    const auto inside = [&](const std::string& inner, const std::string& outer) {
        const struct stat info = test::status(sandbox.path(outer));
        return files::is_inside(os, files::open_directory(os, sandbox.path(inner)).get(), info.st_dev, info.st_ino);
    };
    EXPECT_TRUE(inside("a", "a"));
    EXPECT_TRUE(inside("a/b", "a"));
    EXPECT_TRUE(inside("link", "a"));
    EXPECT_FALSE(inside("a", "a/b"));
    EXPECT_FALSE(inside("ab", "a"));
}

TEST(Start, DirectoriesFilesAndLinks) {
    const Sandbox sandbox;
    sandbox.directory("real");
    sandbox.directory("real/deep");
    sandbox.file("real/file");
    sandbox.link("link", "real/deep");
    sandbox.link("broken", "nowhere");
    files::Os os;
    const auto start = [&](const std::string& path) { return app::find_start(os, path, {}); };
    EXPECT_EQ(start(sandbox.path("real")).place.path, sandbox.path("real"));
    EXPECT_EQ(start(sandbox.path("real/./deep/")).place.path, sandbox.path("real/deep"));
    EXPECT_EQ(start(sandbox.path("link")).place.path, sandbox.path("link"));
    EXPECT_EQ(start(sandbox.path("link/..")).place.path, sandbox.path("real")) << "where the system finds it";
    EXPECT_EQ(start(sandbox.path("real/file")).place.path, sandbox.path("real"));
    EXPECT_EQ(start(sandbox.path("real/file")).select, "file");
    EXPECT_EQ(start(sandbox.path("broken")).select, "broken");
    for (const char* missing : {"missing", "missing/x", "real/file/", "real/file/x"}) {
        EXPECT_THROW(start(sandbox.path(missing)), files::Failure) << missing;
    }
}

TEST(Start, NotInADirectoryThatMayNotBeEntered) {
    const test::Unprivileged user;
    if (!user.problem.empty()) GTEST_SKIP() << user.problem;
    const Sandbox sandbox;
    sandbox.directory("d");
    const std::string path = sandbox.path("d");
    files::Os os;
    for (const mode_t mode : {0, 0400, 0600}) {  // with 0400 and 0600 the names in it can still be read
        ASSERT_EQ(chmod(path.c_str(), mode), 0);
        try {
            app::find_start(os, path, {});
            ADD_FAILURE() << std::oct << mode;
        } catch (const files::Failure& failure) {
            EXPECT_EQ(failure.entry, path);
            EXPECT_EQ(failure.reason(), "Permission denied");
        }
    }
    ASSERT_EQ(chmod(path.c_str(), 0100), 0);
    EXPECT_EQ(app::find_start(os, path, {}).place.path, path) << "entering is enough";
}

TEST(Start, TheVariablePwdIsUsedOnlyIfItIsTrue) {
    const Sandbox sandbox;
    sandbox.directory("real");
    sandbox.link("link", "real");
    files::Os os;
    char* const before = getcwd(nullptr, 0);
    ASSERT_EQ(chdir(sandbox.path("real").c_str()), 0);
    EXPECT_EQ(app::find_start(os, {}, sandbox.path("link")).place.path, sandbox.path("link"));
    EXPECT_EQ(app::find_start(os, {}, sandbox.path()).place.path, sandbox.path("real"));
    EXPECT_EQ(app::find_start(os, {}, "relative").place.path, sandbox.path("real"));
    EXPECT_EQ(app::find_start(os, "..", sandbox.path("link")).place.path, sandbox.path());
    sandbox.remove("real");
    EXPECT_THROW(app::find_start(os, {}, sandbox.path("real")), files::Failure);
    ASSERT_EQ(chdir(before), 0);
    free(before);
}

std::vector<Entry> entries_of(const std::vector<std::string>& names) {
    std::vector<Entry> entries;
    for (const std::string& name : names) {
        entries.emplace_back();
        entries.back().name = name;
        entries.back().kind = Kind::file;
    }
    return entries;
}
std::vector<std::string> names_of(const std::vector<Entry>& entries) {
    std::vector<std::string> names;
    for (const Entry& entry : entries) names.push_back(entry.name);
    return names;
}
std::vector<std::string> sorted(const std::vector<std::string>& names, Order order = {}) {
    auto entries = entries_of(names);
    files::arrange(entries, order);
    return names_of(entries);
}
using Names = std::vector<std::string>;

TEST(OrderOfEntries, ByNameWithNumbersAndWithoutCase) {
    EXPECT_EQ(sorted({".config", "c.txt", "B.txt", "a10.txt", "a2.txt"}), (Names{"a2.txt", "a10.txt", "B.txt", "c.txt", ".config"}));
    EXPECT_EQ(sorted({"readme", "README"}), (Names{"README", "readme"}));
    EXPECT_EQ(sorted({"a01", "a1", "a001", "a0"}), (Names{"a0", "a001", "a01", "a1"}));
    EXPECT_EQ(sorted({"x99999999999999999999999999", "x100000000000000000000000000"}),
              (Names{"x99999999999999999999999999", "x100000000000000000000000000"})) << "larger than any integer type";
    EXPECT_EQ(sorted({"Ärger", "ähnlich", "a"}), (Names{"a", "ähnlich", "Ärger"}));
    EXPECT_EQ(sorted({"a1b10", "a1b9", "a1"}), (Names{"a1", "a1b9", "a1b10"}));
    EXPECT_EQ(sorted({"a-1", "a1", "a"}), (Names{"a", "a-1", "a1"}));
}

TEST(OrderOfEntries, ByBytesAsInTheListOfTheSystem) {
    EXPECT_EQ(sorted({"b", "a10", "a2", ".x", "B"}, {SortBy::bytes, false, false}), (Names{"B", "a10", "a2", "b", ".x"}));
}

TEST(OrderOfEntries, BySizeTimeAndType) {
    auto entries = entries_of({"small.c", "large.txt", "equal.c", ".hidden"});
    entries[0].size = 1;
    entries[1].size = 5000000000;
    entries[2].size = 1;
    entries[3].size = 9;
    entries[0].changed = {100, 1};
    entries[1].changed = {-5, 0};  // before 1970
    entries[2].changed = {100, 2};
    auto by_size = entries;
    files::arrange(by_size, {SortBy::size, false, false});
    EXPECT_EQ(names_of(by_size), (Names{"large.txt", "equal.c", "small.c", ".hidden"}));
    files::arrange(by_size, {SortBy::size, true, false});
    EXPECT_EQ(names_of(by_size), (Names{"small.c", "equal.c", "large.txt", ".hidden"})) << "entries with a dot stay last";
    auto by_time = entries;
    files::arrange(by_time, {SortBy::time, false, false});
    EXPECT_EQ(names_of(by_time), (Names{"equal.c", "small.c", "large.txt", ".hidden"}));
    auto by_type = entries;
    by_type[1].kind = Kind::directory;
    files::arrange(by_type, {SortBy::type, false, false});
    EXPECT_EQ(names_of(by_type), (Names{"large.txt", "equal.c", "small.c", ".hidden"}));
}

TEST(OrderOfEntries, DirectoriesFirst) {
    auto entries = entries_of({"b", "a", ".d", "link"});
    entries[0].kind = Kind::directory;
    entries[2].kind = Kind::directory;
    entries[3].kind = Kind::link;
    entries[3].target_kind = Kind::directory;
    files::arrange(entries, {SortBy::name, false, true});
    EXPECT_EQ(names_of(entries), (Names{"b", "link", ".d", "a"}));
}

TEST(OrderOfEntries, DoesNotDependOnTheOrderBefore) {
    std::mt19937 random(7);
    const std::string letters = "aAbB019.\xff-";
    Names names;
    for (int count = 0; count < 300; ++count) {
        std::string name;
        for (unsigned length = 1 + random() % 6; length > 0; --length) name += letters[random() % letters.size()];
        names.push_back(name);
    }
    for (const SortBy by : {SortBy::name, SortBy::bytes, SortBy::size, SortBy::time, SortBy::type}) {
        const Names expected = sorted(names, {by, false, false});
        for (int round = 0; round < 5; ++round) {
            std::shuffle(names.begin(), names.end(), random);
            EXPECT_EQ(sorted(names, {by, false, false}), expected);
        }
    }
}

TEST(EntryDetails, KindsSignsAndPermissions) {
    const Sandbox sandbox;
    sandbox.file("plain", "12345");
    sandbox.file("program", "", 0755);
    sandbox.file("special", "", 04711);
    sandbox.file("odd", "", 06600);
    sandbox.directory("shared", 01777);
    sandbox.link("to-file", "plain");
    sandbox.link("to-program", "program");
    sandbox.link("to-directory", "shared");
    sandbox.link("broken", "missing");
    sandbox.link("loop", "loop");
    sandbox.pipe("pipe");
    sandbox.socket("socket");
    files::Os os;
    const files::Place place = sandbox.place();
    const auto shown = [&](const std::string& name) {
        const Entry entry = files::examine(os, place.handle->get(), name);
        return files::permissions_text(entry) + " " + name + files::sign_of(entry);
    };
    EXPECT_EQ(shown("plain"), "-rw-r--r-- plain");
    EXPECT_EQ(shown("program"), "-rwxr-xr-x program*");
    EXPECT_EQ(shown("special"), "-rws--x--x special*");
    EXPECT_EQ(shown("odd"), "-rwS--S--- odd");
    EXPECT_EQ(shown("shared"), "drwxrwxrwt shared/");
    EXPECT_EQ(shown("to-file"), "lrwxrwxrwx to-file@");
    EXPECT_EQ(shown("broken"), "lrwxrwxrwx broken@!");
    EXPECT_EQ(shown("loop"), "lrwxrwxrwx loop@!");
    EXPECT_EQ(shown("pipe"), "prw------- pipe|");
    EXPECT_EQ(shown("socket").back(), '=');
    EXPECT_EQ(shown("missing"), "?????????? missing?");
    EXPECT_EQ(files::examine(os, place.handle->get(), "missing").error, ENOENT);
    EXPECT_EQ(files::examine(os, place.handle->get(), "plain").size, 5U);
    EXPECT_TRUE(files::examine(os, place.handle->get(), "to-directory").leads_to_directory());
    EXPECT_EQ(files::examine(os, place.handle->get(), "broken").target, "missing");
    const files::Place devices{"/dev", std::make_shared<files::Handle>(files::open_directory(os, "/dev"))};
    EXPECT_EQ(files::sign_of(files::examine(os, devices.handle->get(), "null")), "#");
}

TEST(EntryDetails, WhyALinkCannotBeFollowed) {
    const test::Unprivileged user;
    if (!user.problem.empty()) GTEST_SKIP() << user.problem;
    const Sandbox sandbox;
    sandbox.directory("closed");
    sandbox.file("closed/file");
    sandbox.link("denied", "closed/file");
    sandbox.link("lost", "nowhere");
    sandbox.link("loop", "loop");
    sandbox.link("below-a-file", "plain/x");
    sandbox.file("plain");
    files::Os os;
    const files::Place place = sandbox.place();
    const auto problem = [&](const std::string& name) {
        const Entry entry = files::examine(os, place.handle->get(), name);
        return entry.is_broken_link() ? files::sign_of(entry) + " " + files::target_problem(entry) : "none";
    };
    EXPECT_EQ(problem("denied"), "none");
    ASSERT_EQ(chmod(sandbox.path("closed").c_str(), 0), 0);
    EXPECT_EQ(problem("denied"), "@! Permission denied");
    EXPECT_EQ(problem("lost"), "@! missing");
    EXPECT_EQ(problem("loop"), "@! Too many levels of symbolic links");
    EXPECT_EQ(problem("below-a-file"), "@! Not a directory");
}

TEST(EntryDetails, SizesAndTimes) {
    EXPECT_EQ(files::size_text(0), "0");
    EXPECT_EQ(files::size_text(999), "999");
    EXPECT_EQ(files::size_text(1000), "1.0K");
    EXPECT_EQ(files::size_text(1536), "1.5K");
    EXPECT_EQ(files::size_text(310ULL << 20), "310M");
    EXPECT_EQ(files::size_text((1ULL << 20) - 1), "1.0M");
    EXPECT_EQ(files::size_text(100ULL << 30), "100G");
    EXPECT_EQ(files::size_text(UINT64_MAX), "16.0E");
    const std::string time = files::time_text({1715954580, 0});
    EXPECT_EQ(time.size(), 16U);
    EXPECT_EQ(time.substr(0, 7), "2024-05");
}

}  // namespace
