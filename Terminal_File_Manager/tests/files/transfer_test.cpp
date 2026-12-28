// Copying, moving and removing, with a fault at every single step.
#include <gtest/gtest.h>
#include <sys/mount.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <fstream>

#include "files/transfer.hpp"
#include "support/sandbox.hpp"
#include "support/special_os.hpp"

namespace {

using files::Failure;
using files::Progress;
using files::Transfer;
using test::Sandbox;
using test::SpecialOs;

// A tree with everything that can be copied, below "from/tree".
void add_tree(const Sandbox& sandbox) {
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.directory("from/tree");
    sandbox.file("from/tree/a b;c", "some text\n", 0640);
    sandbox.file("from/tree/empty", "", 0400);
    sandbox.file("from/tree/-rf", std::string(200000, 'x') + "end", 0755);
    sandbox.file("from/tree/line\nbreak \xff", "bytes \0 in between");
    sandbox.directory("from/tree/locked", 0755);
    sandbox.file("from/tree/locked/inside", "deep");
    sandbox.directory("from/tree/nothing", 01777);
    sandbox.link("from/tree/link", "a b;c");
    sandbox.link("from/tree/broken", "../nowhere");
    sandbox.link("from/tree/up", "..");
    sandbox.pipe("from/tree/pipe");
    const timespec times[2] = {{1000000000, 5}, {1100000000, 123456789}};
    for (const char* name : {"from/tree/a b;c", "from/tree/link", "from/tree/pipe", "from/tree/locked", "from/tree"}) {
        utimensat(AT_FDCWD, sandbox.path(name).c_str(), times, AT_SYMLINK_NOFOLLOW);
    }
    chmod(sandbox.path("from/tree/locked").c_str(), 0555);
}

struct Tool {
    explicit Tool(const Sandbox& sandbox) : from(sandbox.place("from")), to(sandbox.place("to")) {}
    Transfer transfer() { return Transfer(os, progress); }
    SpecialOs os;
    Progress progress;
    files::Place from;
    files::Place to;
};

TEST(Copy, KeepsContentPermissionsTimesAndLinks) {
    const Sandbox sandbox;
    add_tree(sandbox);
    Tool tool(sandbox);
    Transfer transfer = tool.transfer();
    transfer.copy(tool.from.handle->get(), "tree", tool.to.handle->get(), "copy");
    EXPECT_EQ(sandbox.tree("to/copy", true), sandbox.tree("from/tree", true));
    EXPECT_EQ(sandbox.names("to"), std::vector<std::string>{"copy"});
    EXPECT_TRUE(transfer.left_out().empty());
    EXPECT_EQ(tool.progress.entries, 12U);
    EXPECT_EQ(transfer.measure(tool.from.handle->get(), "tree").entries, 12U);
    EXPECT_EQ(transfer.measure(tool.from.handle->get(), "tree").bytes, tool.progress.bytes);
}

TEST(Copy, AFileThatIsReplacedMeanwhile) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.file("from/a", "the right one");
    sandbox.file("from/other", "another one");
    Tool tool(sandbox);
    tool.os.before_open = [&](const std::string& name) {
        if (name == "a") ::rename(sandbox.path("from/other").c_str(), sandbox.path("from/a").c_str());
    };
    try {
        tool.transfer().copy(tool.from.handle->get(), "a", tool.to.handle->get(), "a");
        ADD_FAILURE() << "copied " << sandbox.read("to/a");
    } catch (const Failure& failure) {
        EXPECT_EQ(failure.reason(), "the file was replaced by another program");
    }
    EXPECT_TRUE(sandbox.names("to").empty());
}

// A program that runs with the rights of its owner must not lend those of somebody else after copying.
TEST(Copy, WithoutTheOwnerItsRightsDoNotStay) {
    if (geteuid() != 0) GTEST_SKIP() << "only root can prepare a file of another user";
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.file("from/a");
    ASSERT_EQ(chown(sandbox.path("from/a").c_str(), 1234, 1234), 0);
    ASSERT_EQ(chmod(sandbox.path("from/a").c_str(), 06755), 0);
    Tool tool(sandbox);
    tool.transfer().copy(tool.from.handle->get(), "a", tool.to.handle->get(), "with-owner");
    EXPECT_EQ(test::status(sandbox.path("to/with-owner")).st_mode & 07777, 06755U);
    tool.os.cannot_give_away = true;
    tool.transfer().copy(tool.from.handle->get(), "a", tool.to.handle->get(), "without");
    EXPECT_EQ(test::status(sandbox.path("to/without")).st_mode & 07777, 0755U);
}

// A target that is a second way into the source (a directory mounted twice), or that another program moves there.
TEST(Copy, ATargetThatIsInsideTheSourceEndsIt) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.directory("from/d");
    sandbox.file("from/d/file");
    Tool tool(sandbox);
    tool.os.before_call = [&](int call) {
        if (call == 1) ::rename(sandbox.path("to").c_str(), sandbox.path("from/d/to").c_str());
        if (call > 5000) tool.progress.cancelled = true;  // otherwise it would go on until the disk is full
    };
    try {
        tool.transfer().copy(tool.from.handle->get(), "d", tool.to.handle->get(), "copy");
        ADD_FAILURE();
    } catch (const Failure& failure) {
        EXPECT_EQ(failure.reason(), "a directory cannot be put into itself");
    } catch (const files::Cancelled&) {
        ADD_FAILURE() << "it did not end by itself";
    }
    EXPECT_EQ(sandbox.names("from/d"), (std::vector<std::string>{"file", "to"}));
    EXPECT_TRUE(sandbox.names("from/d/to").empty());
}

// Some file systems on a network report only at the end that there was no space.
TEST(Copy, AnErrorWhenClosingIsAnError) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.file("from/a", "text");
    Tool tool(sandbox);
    tool.os.broken = {"close"};
    tool.os.error = EDQUOT;
    try {
        tool.transfer().copy(tool.from.handle->get(), "a", tool.to.handle->get(), "a");
        ADD_FAILURE() << "nobody was told";
    } catch (const Failure& failure) {
        EXPECT_EQ(failure.error, EDQUOT);
    }
    EXPECT_TRUE(sandbox.names("to").empty());
}

std::string attribute(const std::string& path, const std::string& name) {
    char value[256];
    const ssize_t size = lgetxattr(path.c_str(), name.c_str(), value, sizeof value);
    return size < 0 ? "<missing>" : std::string(value, static_cast<std::size_t>(size));
}

// Notes of programs on a file, and access control lists, which are stored in the same way. After a move to another file
// system there is no original from which they could be taken.
TEST(Copy, KeepsExtendedAttributes) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.directory("from/d");
    sandbox.file("from/d/a", "text", 0400);  // may not be written, but its copy has to get them
    const std::string value("with a zero \0 inside", 20);
    // Version 2; user rw-, user 1234 r--, group r--, mask r--, others ---
    const std::string list("\2\0\0\0" "\1\0\6\0\xff\xff\xff\xff" "\2\0\4\0\xd2\4\0\0" "\4\0\4\0\xff\xff\xff\xff"
                           "\x10\0\4\0\xff\xff\xff\xff" "\x20\0\0\0\xff\xff\xff\xff", 44);
    for (const char* name : {"from/d", "from/d/a"}) {
        const std::string path = sandbox.path(name);
        chmod(path.c_str(), 0700);
        if (setxattr(path.c_str(), "user.note", value.data(), value.size(), 0) != 0) GTEST_SKIP() << "no attributes here";
        if (setxattr(path.c_str(), "system.posix_acl_access", list.data(), list.size(), 0) != 0) GTEST_SKIP() << "no lists here";
    }
    chmod(sandbox.path("from/d/a").c_str(), 0440);
    const auto before = sandbox.tree("from/d", true);
    Tool tool(sandbox);
    tool.os.directories_are_file_systems = true;
    for (const bool move : {false, true}) {
        const char* target = move ? "moved" : "copy";
        Transfer transfer = tool.transfer();
        if (move) transfer.move(tool.from.handle->get(), "d", tool.to.handle->get(), target);
        else transfer.copy(tool.from.handle->get(), "d", tool.to.handle->get(), target);
        EXPECT_TRUE(transfer.not_kept().empty());
        const std::string made = "to/" + std::string(target);
        EXPECT_EQ(sandbox.tree(made, true), before);
        for (const std::string& path : {sandbox.path(made), sandbox.path(made + "/a")}) {
            EXPECT_EQ(attribute(path, "user.note"), value) << path;
            EXPECT_EQ(attribute(path, "system.posix_acl_access").substr(12, 8), list.substr(12, 8)) << path;
        }
    }
}

// The content is worth more than the permissions that a file system does not know, but somebody has to be told.
TEST(Copy, WhatAFileSystemDoesNotKnowIsNamed) {
    for (const char* call : {"chmod", "utime"}) {
        for (const int error : {ENOTSUP, EPERM, EIO}) {
            SCOPED_TRACE(call + std::to_string(error));
            const Sandbox sandbox;
            sandbox.directory("from");
            sandbox.directory("to");
            sandbox.file("from/a", "text");
            Tool tool(sandbox);
            tool.os.directories_are_file_systems = true;
            tool.os.broken = {call};
            tool.os.error = error;
            Transfer transfer = tool.transfer();
            if (error == EIO) {
                EXPECT_THROW(transfer.move(tool.from.handle->get(), "a", tool.to.handle->get(), "a"), Failure);
                EXPECT_EQ(sandbox.read("from/a"), "text");
                continue;
            }
            transfer.move(tool.from.handle->get(), "a", tool.to.handle->get(), "a");
            EXPECT_EQ(transfer.not_kept(), std::vector<std::string>{"a"});
            EXPECT_EQ(sandbox.read("to/a"), "text");
            EXPECT_FALSE(sandbox.exists("from/a"));
        }
    }
}

TEST(Copy, SocketsAreLeftOutAndNamed) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.directory("from/d");
    sandbox.file("from/d/file");
    sandbox.socket("from/d/socket");
    Tool tool(sandbox);
    Transfer transfer = tool.transfer();
    transfer.copy(tool.from.handle->get(), "d", tool.to.handle->get(), "d");
    EXPECT_EQ(sandbox.names("to/d"), std::vector<std::string>{"file"});
    EXPECT_EQ(transfer.left_out(), std::vector<std::string>{"d/socket"});
    tool.os.directories_are_file_systems = true;
    const auto before = sandbox.tree("from");
    EXPECT_THROW(tool.transfer().move(tool.from.handle->get(), "d", tool.to.handle->get(), "moved"), Failure);
    EXPECT_EQ(sandbox.tree("from"), before) << "a move must not lose what it cannot copy";
    EXPECT_FALSE(sandbox.exists("to/moved"));
}

TEST(Copy, NothingIsReplaced) {
    for (const int fallback : {0, 1, 2}) {
        SCOPED_TRACE(fallback);
        const Sandbox sandbox;
        sandbox.directory("from");
        sandbox.directory("to");
        sandbox.file("from/a", "new");
        sandbox.directory("from/d");
        sandbox.file("to/file", "old");
        sandbox.directory("to/empty");
        sandbox.link("to/broken", "nowhere");
        Tool tool(sandbox);
        tool.os.no_exclusive_rename = fallback >= 1;
        tool.os.no_hard_links = fallback == 2;
        const auto before = sandbox.tree();
        for (const char* source : {"a", "d"}) {
            for (const char* target : {"file", "empty", "broken"}) {
                for (const bool move : {false, true}) {
                    try {
                        if (move) tool.transfer().move(tool.from.handle->get(), source, tool.to.handle->get(), target);
                        else tool.transfer().copy(tool.from.handle->get(), source, tool.to.handle->get(), target);
                        ADD_FAILURE() << source << " to " << target;
                    } catch (const Failure& failure) {
                        EXPECT_EQ(failure.error, EEXIST);
                    }
                }
            }
        }
        EXPECT_EQ(sandbox.tree(), before);
    }
}

TEST(Move, WithoutTheSpecialCallOfTheSystem) {
    for (const bool no_hard_links : {false, true}) {
        const Sandbox sandbox;
        add_tree(sandbox);
        Tool tool(sandbox);
        tool.os.no_exclusive_rename = true;
        tool.os.no_hard_links = no_hard_links;
        const auto before = sandbox.tree("from/tree", true);
        tool.transfer().move(tool.from.handle->get(), "tree", tool.to.handle->get(), "tree");
        EXPECT_EQ(sandbox.tree("to/tree", true), before);
        sandbox.file("from/f", "text");
        tool.transfer().move(tool.from.handle->get(), "f", tool.to.handle->get(), "g");
        EXPECT_EQ(sandbox.read("to/g"), "text");
        sandbox.link("from/l", "nowhere");
        tool.transfer().move(tool.from.handle->get(), "l", tool.to.handle->get(), "l");
        EXPECT_EQ(sandbox.tree("to").back().substr(0, 9), "tree/up -") << "still a link";
        EXPECT_TRUE(sandbox.exists("to/l"));
        EXPECT_TRUE(sandbox.names("from").empty());
    }
}

TEST(Move, WithoutTheSpecialCallEveryStepMayFailOnce) {
    for (int step = 1;; ++step) {
        const Sandbox sandbox;
        sandbox.directory("from");
        sandbox.directory("to");
        sandbox.file("from/a", "text");
        Tool tool(sandbox);
        tool.os.no_exclusive_rename = true;
        tool.os.fail_at = step;
        bool failed = false;
        try {
            tool.transfer().move(tool.from.handle->get(), "a", tool.to.handle->get(), "a");
        } catch (const Failure&) {
            failed = true;
        }
        SCOPED_TRACE("step " + std::to_string(step) + ": " + tool.os.last_call());
        EXPECT_EQ(sandbox.read(failed ? "from/a" : "to/a"), "text");
        EXPECT_FALSE(sandbox.exists(failed ? "to/a" : "from/a"));
        if (tool.os.calls < step) break;
    }
}

// Another program creates the target at the last moment.
TEST(Move, ATargetThatAppearsMeanwhileStays) {
    for (const bool fallback : {false, true}) {
        for (const bool other_file_system : {false, true}) {
            const Sandbox sandbox;
            sandbox.directory("from");
            sandbox.directory("to");
            sandbox.file("from/a", "mine");
            Tool tool(sandbox);
            tool.os.no_exclusive_rename = fallback;
            tool.os.directories_are_file_systems = other_file_system;
            tool.os.before_call = [&](int call) {
                if (call == 1) sandbox.file("to/b", "theirs");
            };
            EXPECT_THROW(tool.transfer().move(tool.from.handle->get(), "a", tool.to.handle->get(), "b"), Failure);
            EXPECT_EQ(sandbox.read("to/b"), "theirs");
            EXPECT_EQ(sandbox.read("from/a"), "mine");
            EXPECT_EQ(sandbox.names("to"), std::vector<std::string>{"b"});
        }
    }
}

TEST(Move, ToAnotherFileSystem) {
    const Sandbox sandbox;
    add_tree(sandbox);
    Tool tool(sandbox);
    tool.os.directories_are_file_systems = true;
    chmod(sandbox.path("from/tree/locked").c_str(), 0755);  // otherwise only root may remove what is inside
    const auto before = sandbox.tree("from/tree", true);
    tool.transfer().move(tool.from.handle->get(), "tree", tool.to.handle->get(), "tree");
    EXPECT_EQ(sandbox.tree("to/tree", true), before);
    EXPECT_TRUE(sandbox.names("from").empty());
    EXPECT_EQ(sandbox.names("to"), std::vector<std::string>{"tree"});
}

// If the power fails, the original must not be gone while the copy exists only in memory.
TEST(Move, TheCopyIsOnTheDiskBeforeTheOriginalGoes) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.file("from/a", "text");
    Tool tool(sandbox);
    tool.os.directories_are_file_systems = true;
    std::vector<std::string> calls;
    tool.os.before_call = [&](int) { calls.push_back(tool.os.last_call()); };
    tool.transfer().move(tool.from.handle->get(), "a", tool.to.handle->get(), "a");
    calls.push_back(tool.os.last_call());
    const auto after = [&](std::size_t begin, const std::string& call) {
        while (begin < calls.size() && calls[begin] != call) ++begin;
        return begin;
    };
    const std::size_t write = after(0, "write");
    const std::size_t content = after(write, "sync");
    const std::size_t rename = after(content, "rename");
    const std::size_t name = after(rename, "sync");
    const std::size_t remove = after(0, "remove");
    EXPECT_LT(name, remove);
    EXPECT_LT(remove, calls.size());
}

// The central promise: whatever fails, and whenever, the original or the copy is complete, and nothing half finished has
// the final name.
TEST(Move, EveryStepMayFailOnce) {
    int steps = 0;
    for (const bool with_target : {false, true}) {
        for (int step = 1;; ++step) {
            const Sandbox sandbox;
            sandbox.directory("from");
            sandbox.directory("to");
            sandbox.directory("from/d");
            sandbox.file("from/d/one", "first file");
            sandbox.link("from/d/link", "one");
            sandbox.directory("from/d/e");
            sandbox.file("from/d/e/two", "second file", 0600);
            sandbox.pipe("from/d/pipe");
            if (with_target) sandbox.file("to/d", "old");
            const auto original = sandbox.tree("from/d", true);
            Tool tool(sandbox);
            tool.os.directories_are_file_systems = true;
            tool.os.fail_at = step;
            bool failed = false;
            bool made_room = false;
            try {
                tool.transfer().move(tool.from.handle->get(), "d", tool.to.handle->get(), "d", [&] {
                    made_room = true;
                    sandbox.remove("to/d");
                });
            } catch (const Failure&) {
                failed = true;
            }
            SCOPED_TRACE("step " + std::to_string(step) + ": " + tool.os.last_call());
            const bool finished = tool.os.calls < step;
            const bool original_complete = sandbox.exists("from/d") && sandbox.tree("from/d", true) == original;
            const bool copy_complete = sandbox.exists("to/d") && sandbox.tree("to/d").size() == original.size() &&
                                       sandbox.tree("to/d", true) == original;
            EXPECT_TRUE(original_complete || copy_complete);
            if (sandbox.exists("to/d") && !(with_target && !made_room)) {
                EXPECT_TRUE(copy_complete) << "a half finished copy has the final name";
            }
            if (with_target && !made_room) {
                EXPECT_EQ(sandbox.read("to/d"), "old");
            }
            if (!failed) {
                EXPECT_TRUE(copy_complete && !sandbox.exists("from/d"));
            }
            if (finished) {
                EXPECT_FALSE(failed);
                steps += step;
                break;
            }
        }
    }
    EXPECT_GT(steps, 100) << "otherwise the faults were not where they should be";
}

TEST(Copy, EveryStepMayFailOnce) {
    for (int step = 1;; ++step) {
        const Sandbox sandbox;
        sandbox.directory("from");
        sandbox.directory("to");
        sandbox.directory("from/d");
        sandbox.file("from/d/one", "first file");
        sandbox.directory("from/d/e");
        const auto before = sandbox.tree("from", true);
        Tool tool(sandbox);
        tool.os.fail_at = step;
        bool failed = false;
        try {
            tool.transfer().copy(tool.from.handle->get(), "d", tool.to.handle->get(), "d");
        } catch (const Failure&) {
            failed = true;
        }
        SCOPED_TRACE("step " + std::to_string(step) + ": " + tool.os.last_call());
        EXPECT_EQ(sandbox.tree("from", true), before);
        if (failed) {
            EXPECT_TRUE(sandbox.names("to").empty()) << sandbox.names("to").front();
        }
        if (tool.os.calls < step) {
            EXPECT_FALSE(failed);
            EXPECT_EQ(sandbox.tree("to/d", true), sandbox.tree("from/d", true));
            break;
        }
    }
}

TEST(Move, ACopyThatDiffersIsNoticed) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.file("from/a", "correct");
    Tool tool(sandbox);
    tool.os.directories_are_file_systems = true;
    // The original changes between copying and comparing.
    int reads = 0;
    tool.os.before_call = [&](int) {
        if (tool.os.last_call() == "write" && reads++ == 0) std::ofstream(sandbox.path("from/a")) << "changed";
    };
    EXPECT_THROW(tool.transfer().move(tool.from.handle->get(), "a", tool.to.handle->get(), "a"), Failure);
    EXPECT_EQ(sandbox.read("from/a"), "changed");
    EXPECT_TRUE(sandbox.names("to").empty());
}

TEST(Move, ADiskThatWritesSomethingElseIsNoticed) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.file("from/a", "correct");
    Tool tool(sandbox);
    tool.os.directories_are_file_systems = true;
    tool.os.damages_what_is_written = true;
    EXPECT_THROW(tool.transfer().move(tool.from.handle->get(), "a", tool.to.handle->get(), "a"), Failure);
    EXPECT_EQ(sandbox.read("from/a"), "correct");
    EXPECT_TRUE(sandbox.names("to").empty());
}

// Nothing is removed before it is clear that everything may be removed.
TEST(Move, OneChangedFileKeepsTheWholeOriginal) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.directory("from/d");
    for (const char* name : {"from/d/a", "from/d/b", "from/d/c"}) sandbox.file(name, "text");
    Tool tool(sandbox);
    tool.os.directories_are_file_systems = true;
    // The one that would be removed last.
    std::vector<std::string> names;
    ASSERT_EQ(files::Os().list(sandbox.place("from/d").handle->get(), names), 0);
    tool.os.before_call = [&](int) {
        if (sandbox.exists("to/d") && sandbox.read("from/d/" + names.back()) == "text") {
            std::ofstream(sandbox.path("from/d/" + names.back())) << "changed";
        }
    };
    EXPECT_THROW(tool.transfer().move(tool.from.handle->get(), "d", tool.to.handle->get(), "d"), Failure);
    EXPECT_EQ(sandbox.names("from/d").size(), 3U);
    EXPECT_TRUE(sandbox.names("to").empty()) << "and there are not two versions";
}

TEST(Move, WhatIsAddedWhileCopyingIsNotLost) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.directory("from/d");
    sandbox.file("from/d/a");
    Tool tool(sandbox);
    tool.os.directories_are_file_systems = true;
    tool.os.before_call = [&](int) {
        if (sandbox.exists("to/d") && !sandbox.exists("from/d/late")) sandbox.file("from/d/late", "new");
    };
    EXPECT_THROW(tool.transfer().move(tool.from.handle->get(), "d", tool.to.handle->get(), "d"), Failure);
    EXPECT_EQ(sandbox.read("from/d/late"), "new");
    EXPECT_EQ(sandbox.read("from/d/a"), "content\n");
}

// The copy has its final name already, and another program has written into it. Then nothing of it is tidied up.
TEST(Move, WhatOthersWriteIntoTheCopyIsNotLost) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.directory("from/d");
    sandbox.file("from/d/a");
    Tool tool(sandbox);
    tool.os.directories_are_file_systems = true;
    tool.os.before_call = [&](int) {
        if (!sandbox.exists("to/d") || sandbox.exists("from/d/late")) return;
        sandbox.file("from/d/late", "new");  // so the original has to stay
        sandbox.file("to/d/edited", "work of an hour");
    };
    EXPECT_THROW(tool.transfer().move(tool.from.handle->get(), "d", tool.to.handle->get(), "d"), Failure);
    EXPECT_EQ(sandbox.names("from/d"), (std::vector<std::string>{"a", "late"}));
    EXPECT_EQ(sandbox.read("to/d/edited"), "work of an hour");
}

// Between two calls of a system that knows no renaming without replacing, another program writes to the new name.
TEST(Move, WithoutTheSpecialCallNothingOfOthersIsLost) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.file("from/a", "mine");
    Tool tool(sandbox);
    tool.os.no_exclusive_rename = true;
    bool written = false;
    tool.os.before_call = [&](int) {
        // As a program does that writes a file without looking whether there is one.
        if (!written && sandbox.exists("to/a") && sandbox.read("to/a").empty()) {
            std::ofstream(sandbox.path("to/a")) << "theirs";
            written = true;
        }
    };
    try {
        tool.transfer().move(tool.from.handle->get(), "a", tool.to.handle->get(), "a");
    } catch (const Failure&) {
    }
    EXPECT_FALSE(written) << "there was a moment in which the new name was an empty file";
    EXPECT_EQ(sandbox.read("to/a"), "mine");
}

TEST(Cancel, LeavesTheOriginalAndNoHalfCopy) {
    for (const bool move : {false, true}) {
        for (int step : {1, 5, 9, 15, 20, 25}) {
            const Sandbox sandbox;
            add_tree(sandbox);
            const auto before = sandbox.tree("from", true);
            Tool tool(sandbox);
            tool.os.directories_are_file_systems = true;
            tool.os.before_call = [&](int call) { tool.progress.cancelled = call >= step; };
            EXPECT_THROW(move ? tool.transfer().move(tool.from.handle->get(), "tree", tool.to.handle->get(), "tree")
                              : tool.transfer().copy(tool.from.handle->get(), "tree", tool.to.handle->get(), "tree"),
                         files::Cancelled);
            EXPECT_EQ(sandbox.tree("from", true), before);
            EXPECT_TRUE(sandbox.names("to").empty());
        }
    }
}

TEST(Copy, HolesStayHoles) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    const files::Handle file(open(sandbox.path("from/sparse").c_str(), O_CREAT | O_RDWR, 0600));
    constexpr off_t size = 10LL << 30;
    ASSERT_EQ(pwrite(file.get(), "start", 5, 0), 5);
    ASSERT_EQ(pwrite(file.get(), "middle", 6, size / 2 + 3), 6);
    ASSERT_EQ(ftruncate(file.get(), size), 0);
    if (test::status(sandbox.path("from/sparse")).st_blocks > 10000) GTEST_SKIP() << "no sparse files here";
    Tool tool(sandbox);
    const auto begin = std::chrono::steady_clock::now();
    tool.transfer().copy(tool.from.handle->get(), "sparse", tool.to.handle->get(), "sparse");
    EXPECT_LT(std::chrono::steady_clock::now() - begin, std::chrono::seconds(5));
    const struct stat copy = test::status(sandbox.path("to/sparse"));
    EXPECT_EQ(copy.st_size, size);
    EXPECT_LT(copy.st_blocks, 10000);
    const files::Handle result(open(sandbox.path("to/sparse").c_str(), O_RDONLY));
    char text[7] = {};
    ASSERT_EQ(pread(result.get(), text, 6, size / 2 + 3), 6);
    EXPECT_STREQ(text, "middle");
}

TEST(Copy, FilesOfTheSystemWithoutASize) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    Tool tool(sandbox);
    const files::Handle proc(open("/proc", O_RDONLY | O_DIRECTORY));
    tool.transfer().copy(proc.get(), "version", tool.to.handle->get(), "version");
    EXPECT_EQ(sandbox.read("to/version"), test::read_file("/proc/version"));
}

TEST(Remove, StopsBeforeAnotherFileSystem) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.directory("from/d");
    sandbox.directory("from/d/usb");
    sandbox.file("from/d/usb/photo");
    sandbox.file("from/d/a");
    const auto before = sandbox.tree("from");
    Tool tool(sandbox);
    tool.os.mounted = "usb";
    try {
        tool.transfer().remove(tool.from.handle->get(), "d");
        ADD_FAILURE() << "removed";
    } catch (const Failure& failure) {
        EXPECT_EQ(failure.reason(), "another file system is mounted there");
        EXPECT_EQ(failure.entry, "d/usb");
    }
    EXPECT_EQ(sandbox.tree("from"), before) << "nothing was removed, also not what is beside it";
}

TEST(Remove, WholeTreesButNotWhatLinksLeadTo) {
    const Sandbox sandbox;
    add_tree(sandbox);
    sandbox.file("precious");
    sandbox.link("from/tree/precious", sandbox.path("precious"));
    sandbox.directory("kept");
    sandbox.file("kept/file");
    sandbox.link("from/tree/kept", sandbox.path("kept"));
    chmod(sandbox.path("from/tree/locked").c_str(), 0755);
    Tool tool(sandbox);
    tool.transfer().remove(tool.from.handle->get(), "tree");
    EXPECT_TRUE(sandbox.names("from").empty());
    EXPECT_TRUE(sandbox.exists("precious"));
    EXPECT_TRUE(sandbox.exists("kept/file"));
    EXPECT_EQ(tool.progress.entries, 14U);
}

TEST(Remove, WhatCanBeForeseenPreventsIt) {
    for (const char* call : {"list", "access"}) {
        const Sandbox sandbox;
        add_tree(sandbox);
        Tool tool(sandbox);
        tool.os.broken = {call};
        tool.os.directories_are_file_systems = true;
        const auto before = sandbox.tree("from");
        EXPECT_THROW(tool.transfer().remove(tool.from.handle->get(), "tree"), Failure);
        EXPECT_THROW(tool.transfer().move(tool.from.handle->get(), "tree", tool.to.handle->get(), "tree"), Failure);
        EXPECT_NE(tool.os.last_call(), "write") << "not only after a long copy";
        EXPECT_EQ(sandbox.tree("from"), before);
        EXPECT_TRUE(sandbox.names("to").empty());
    }
}

// Permissions as the system sees them. For root there are none, so this happens as another user.
TEST(Remove, ADirectoryThatMayNotBeChangedPreventsIt) {
    const Sandbox sandbox;
    const std::string temporary = std::filesystem::temp_directory_path().string();
    chmod(sandbox.path("/").c_str(), 0755);
    sandbox.directory("from", 0777);
    sandbox.directory("to", 0777);
    const pid_t child = fork();
    if (child == 0) {
        if (geteuid() == 0 && (setgid(65534) != 0 || setuid(65534) != 0)) _exit(77);
        if (access(temporary.c_str(), W_OK | X_OK) != 0) _exit(77);
        int problems = 0;
        sandbox.directory("from/d");
        sandbox.file("from/d/1");
        sandbox.directory("from/d/closed");
        sandbox.file("from/d/closed/2");
        sandbox.file("from/d/z");
        chmod(sandbox.path("from/d/closed").c_str(), 0555);
        const auto before = sandbox.tree("from/d");
        Tool tool(sandbox);
        tool.os.directories_are_file_systems = true;
        for (const bool move : {false, true}) {
            try {
                if (move) tool.transfer().move(tool.from.handle->get(), "d", tool.to.handle->get(), "d");
                else tool.transfer().remove(tool.from.handle->get(), "d");
                ++problems;
            } catch (const Failure& failure) {
                if (failure.error != EACCES || failure.entry != "d/closed") ++problems;
            }
            if (sandbox.tree("from/d") != before || !sandbox.names("to").empty()) ++problems;
        }
        chmod(sandbox.path("from/d/closed").c_str(), 0755);
        tool.transfer().remove(tool.from.handle->get(), "d");
        if (sandbox.exists("from/d")) ++problems;
        _exit(problems);
    }
    int status = 0;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 77) GTEST_SKIP() << "no other user can work in " << temporary;
    EXPECT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
}

TEST(Trees, DeeperThanTheNumberOfOpenFiles) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("to");
    files::Os os;
    files::Handle place = files::open_directory(os, sandbox.path("from"));
    const int depth = 3000;  // the usual limit is 1024 open files
    for (int level = 0; level < depth; ++level) {
        ASSERT_EQ(os.make_directory(place.get(), "deep", 0755), 0);
        place = files::open_below(os, place.get(), "deep");
    }
    ASSERT_GE(os.close_file(os.open_at(place.get(), "bottom", O_CREAT | O_WRONLY, 0600)), 0);
    Progress progress;
    Transfer transfer(os, progress);
    const files::Place from = sandbox.place("from");
    const files::Place to = sandbox.place("to");
    transfer.copy(from.handle->get(), "deep", to.handle->get(), "copy");
    EXPECT_EQ(transfer.measure(to.handle->get(), "copy").entries, static_cast<std::uint64_t>(depth) + 1);
    transfer.remove(from.handle->get(), "deep");
    transfer.remove(to.handle->get(), "copy");
    EXPECT_TRUE(sandbox.names("from").empty());
    EXPECT_TRUE(sandbox.names("to").empty());
}

// A directory with important files is mounted a second time inside of the one that is to be removed. The number of the
// device does not show this.
TEST(Remove, StopsBeforeADirectoryThatIsMountedTwice) {
    const Sandbox sandbox;
    sandbox.directory("precious");
    sandbox.file("precious/file", "text");
    sandbox.directory("from");
    sandbox.directory("to");
    sandbox.directory("from/d");
    sandbox.file("from/d/a");
    sandbox.directory("from/d/mounted");
    const pid_t child = fork();
    if (child == 0) {
        if (unshare(CLONE_NEWNS) != 0 || mount("none", "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0 ||
            mount(sandbox.path("precious").c_str(), sandbox.path("from/d/mounted").c_str(), nullptr, MS_BIND, nullptr) != 0) {
            _exit(77);
        }
        int problems = 0;
        Tool tool(sandbox);
        tool.os.directories_are_file_systems = true;
        for (const char* name : {"d", "mounted"}) {
            for (const bool move : {false, true}) {
                const files::Place from = sandbox.place(std::string(name) == "d" ? "from" : "from/d");
                try {
                    if (move) tool.transfer().move(from.handle->get(), name, tool.to.handle->get(), name);
                    else tool.transfer().remove(from.handle->get(), name);
                    ++problems;
                } catch (const Failure& failure) {
                    if (failure.reason() != "another file system is mounted there") ++problems;
                }
                if (sandbox.read("precious/file") != "text" || !sandbox.exists("from/d/a")) ++problems;
            }
        }
        if (!sandbox.names("to").empty()) ++problems;
        _exit(problems);
    }
    int status = 0;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 77) GTEST_SKIP() << "mounting is not allowed here";
    EXPECT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
    EXPECT_EQ(sandbox.read("precious/file"), "text");
}

// A small file system in memory that is mounted for this process alone. Not everybody may do that.
TEST(FullDisk, NothingIsLostAndNothingIsLeft) {
    const Sandbox sandbox;
    sandbox.directory("from");
    sandbox.directory("small");
    sandbox.file("from/large", std::string(3 << 20, 'x'));
    const pid_t child = fork();
    if (child == 0) {
        if (unshare(CLONE_NEWNS) != 0 || mount("none", "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0 ||
            mount("tmpfs", sandbox.path("small").c_str(), "tmpfs", 0, "size=1m") != 0) {
            _exit(77);
        }
        files::Os os;
        Progress progress;
        const files::Place from = sandbox.place("from");
        const files::Place small = sandbox.place("small");
        int problems = 0;
        for (const bool move : {false, true}) {
            try {
                Transfer transfer(os, progress);
                if (move) transfer.move(from.handle->get(), "large", small.handle->get(), "large");
                else transfer.copy(from.handle->get(), "large", small.handle->get(), "large");
                ++problems;
            } catch (const Failure& failure) {
                if (failure.error != ENOSPC) ++problems;
            }
            if (!sandbox.names("small").empty() || sandbox.read("from/large").size() != 3 << 20) ++problems;
        }
        // What fits is moved there, between two real file systems.
        test::write_file(sandbox.path("from/little"), "fits");
        Transfer(os, progress).move(from.handle->get(), "little", small.handle->get(), "little");
        if (sandbox.read("small/little") != "fits" || sandbox.exists("from/little")) ++problems;
        _exit(problems);
    }
    int status = 0;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 77) GTEST_SKIP() << "mounting is not allowed here";
    EXPECT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
}

}  // namespace
