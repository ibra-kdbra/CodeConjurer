// Renaming, moving, copying and removing with all their rules, and taking them back.
#include "model/operations.hpp"

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include "support/sandbox.hpp"
#include "support/special_os.hpp"

namespace {

using model::Action;
using model::Change;
using model::IfTaken;
using model::Operations;
using model::Outcome;
using test::Sandbox;
using State = Outcome::State;

struct Rig {
    Rig() : trash(os, sandbox.trash()), operations(os, trash, progress) {}
    Outcome perform(Action action, const std::string& from, const std::string& name, const std::string& to = {},
                    const std::string& new_name = {}, IfTaken if_taken = IfTaken::ask) {
        return operations.perform({action, sandbox.place(from), name, sandbox.place(to), new_name, if_taken});
    }
    Outcome rename(const std::string& name, const std::string& new_name, IfTaken if_taken = IfTaken::ask) {
        return perform(Action::rename, {}, name, {}, new_name, if_taken);
    }
    std::vector<std::string> trashed() { return sandbox.names("/home/.local/share/Trash/files"); }

    const Sandbox sandbox;
    test::SpecialOs os;
    files::Trash trash;
    files::Progress progress;
    Operations operations;
};

TEST(Rename, AndBack) {
    Rig rig;
    rig.sandbox.file("a", "text");
    const Outcome outcome = rig.rename("a", "b c\n");
    EXPECT_EQ(outcome.state, State::done);
    EXPECT_EQ(outcome.final_name, "b c\n");
    EXPECT_EQ(rig.sandbox.names(), std::vector<std::string>{"b c\n"});
    const model::TakenBack back = rig.operations.take_back(outcome.changes);
    EXPECT_TRUE(back.failures.empty());
    EXPECT_TRUE(back.remaining.empty());
    EXPECT_EQ(back.name, "a");
    EXPECT_EQ(back.directory, rig.sandbox.path());
    EXPECT_EQ(rig.sandbox.read("a"), "text");
}

TEST(Rename, OntoAnExistingEntry) {
    for (const char* kind : {"file", "directory", "broken link"}) {
        SCOPED_TRACE(kind);
        Rig rig;
        rig.sandbox.file("a", "new");
        if (std::string(kind) == "file") rig.sandbox.file("b", "old");
        if (std::string(kind) == "directory") rig.sandbox.directory("b");
        if (std::string(kind) == "broken link") rig.sandbox.link("b", "nowhere");
        const auto before = rig.sandbox.tree();
        const Outcome refused = rig.rename("a", "b");
        EXPECT_EQ(refused.state, State::taken);
        EXPECT_EQ(refused.failure.reason(), "File exists");
        EXPECT_EQ(rig.sandbox.tree(), before);

        const Outcome replaced = rig.rename("a", "b", IfTaken::replace);
        EXPECT_EQ(replaced.state, State::done);
        EXPECT_EQ(rig.sandbox.read("b"), "new");
        EXPECT_EQ(rig.sandbox.names(), std::vector<std::string>{"b"});
        EXPECT_EQ(rig.trashed(), std::vector<std::string>{"b"}) << "the old one is not lost";
        EXPECT_TRUE(rig.operations.take_back(replaced.changes).failures.empty());
        EXPECT_EQ(rig.sandbox.tree(), before);

        const Outcome both = rig.rename("a", "b", IfTaken::keep_both);
        EXPECT_EQ(both.state, State::done);
        EXPECT_EQ(both.final_name, "b (2)");
        EXPECT_EQ(rig.sandbox.read("b (2)"), "new");
        EXPECT_TRUE(rig.sandbox.exists("b"));
    }
}

TEST(Rename, OnlyTheCase) {
    for (const bool ignores_case : {false, true}) {
        Rig rig;
        rig.sandbox.file("readme", "text");
        rig.os.ignores_case = ignores_case;
        const Outcome outcome = rig.rename("readme", "README");
        EXPECT_EQ(outcome.state, State::done) << outcome.failure.reason();
        EXPECT_EQ(rig.sandbox.names(), std::vector<std::string>{"README"});
        EXPECT_EQ(rig.sandbox.read("README"), "text");
        EXPECT_TRUE(rig.operations.take_back(outcome.changes).failures.empty()) << ignores_case;
        EXPECT_EQ(rig.sandbox.names(), std::vector<std::string>{"readme"});
    }
}

// Two names of the same file. rename() of the system does nothing here and calls that a success.
TEST(Rename, OntoAHardLinkOfTheSameFile) {
    Rig rig;
    rig.sandbox.file("a", "text");
    ASSERT_EQ(link(rig.sandbox.path("a").c_str(), rig.sandbox.path("A").c_str()), 0);
    ASSERT_EQ(link(rig.sandbox.path("a").c_str(), rig.sandbox.path("b").c_str()), 0);
    EXPECT_EQ(rig.rename("a", "b").state, State::taken);
    EXPECT_EQ(rig.rename("a", "A").state, State::taken);
    EXPECT_EQ(rig.sandbox.names().size(), 3U);
    EXPECT_EQ(rig.rename("a", "b", IfTaken::replace).state, State::done);
    EXPECT_EQ(rig.sandbox.names(), (std::vector<std::string>{"A", "b"}));
}

TEST(Rename, ReasonsAreThoseOfTheSystem) {
    Rig rig;
    rig.sandbox.file("a");
    EXPECT_EQ(rig.rename("missing", "b").failure.reason(), "No such file or directory");
    EXPECT_EQ(rig.rename("a", std::string(256, 'x')).failure.reason(), "File name too long");
    EXPECT_EQ(rig.rename("a", "a").failure.reason(), "source and target are the same");
    rig.os.broken = {"rename"};
    rig.os.error = EROFS;
    EXPECT_EQ(rig.rename("a", "b").failure.reason(), "Read-only file system");
    EXPECT_EQ(rig.sandbox.names(), std::vector<std::string>{"a"});
}

TEST(Move, IntoADirectoryAndBack) {
    for (const bool other_file_system : {false, true}) {
        Rig rig;
        rig.os.directories_are_file_systems = other_file_system;
        rig.sandbox.directory("d");
        rig.sandbox.directory("tree");
        rig.sandbox.file("tree/file", "text", 0600);
        rig.sandbox.link("tree/link", "file");
        const auto before = rig.sandbox.tree("tree", true);
        const Outcome outcome = rig.perform(Action::move, {}, "tree", "d", "tree");
        EXPECT_EQ(outcome.state, State::done) << outcome.failure.reason();
        EXPECT_FALSE(rig.sandbox.exists("tree"));
        EXPECT_EQ(rig.sandbox.tree("d/tree", true), before);
        EXPECT_TRUE(rig.operations.take_back(outcome.changes).failures.empty());
        EXPECT_EQ(rig.sandbox.tree("tree", true), before);
        EXPECT_TRUE(rig.sandbox.names("d").empty());
    }
}

TEST(IntoItself, IsRefusedAndNothingIsCreated) {
    Rig rig;
    rig.sandbox.directory("a");
    rig.sandbox.directory("a/b");
    rig.sandbox.file("a/file");
    rig.sandbox.link("link", "a/b");
    const auto before = rig.sandbox.tree();
    for (const Action action : {Action::copy, Action::move}) {
        for (const char* target : {"a", "a/b", "link"}) {
            const Outcome outcome = rig.perform(action, {}, "a", target, "a");
            EXPECT_EQ(outcome.state, State::failed);
            EXPECT_EQ(outcome.failure.reason(), "a directory cannot be put into itself");
        }
        EXPECT_EQ(rig.perform(action, "a", "file", "a", "file").failure.reason(), "source and target are the same");
        // "b" would have to go to the trash, together with the entry that should take its place.
        const Outcome contains = rig.perform(action, "a", "file", {}, "a", IfTaken::replace);
        EXPECT_EQ(contains.state, State::failed);
        EXPECT_EQ(contains.failure.reason(), "contains the entry that should replace it");
    }
    EXPECT_EQ(rig.sandbox.tree(), before);
    // A name that only begins in the same way is no problem.
    rig.sandbox.directory("ab");
    EXPECT_EQ(rig.perform(Action::copy, {}, "a", "ab", "a").state, State::done);
}

TEST(Copy, NextToTheOriginalAndBack) {
    Rig rig;
    rig.sandbox.file("photo.tar.gz", "text");
    EXPECT_EQ(rig.perform(Action::copy, {}, "photo.tar.gz", {}, "photo.tar.gz").failure.reason(), "source and target are the same");
    const Outcome outcome = rig.perform(Action::copy, {}, "photo.tar.gz", {}, "copy");
    EXPECT_EQ(outcome.state, State::done);
    const Outcome both = rig.perform(Action::copy, {}, "photo.tar.gz", {}, "copy", IfTaken::keep_both);
    EXPECT_EQ(both.final_name, "copy (2)");
    // What was created goes to the trash and is not removed for good: something may have been written into it.
    test::write_file(rig.sandbox.path("copy"), "work of an hour");
    EXPECT_TRUE(rig.operations.take_back(outcome.changes).failures.empty());
    EXPECT_FALSE(rig.sandbox.exists("copy"));
    EXPECT_EQ(rig.sandbox.read("/home/.local/share/Trash/files/copy"), "work of an hour");
}

TEST(Copy, OfALinkIsALink) {
    Rig rig;
    rig.sandbox.directory("d");
    rig.sandbox.directory("to");
    rig.sandbox.link("link", "d");
    rig.sandbox.link("loop", "loop");
    EXPECT_EQ(rig.perform(Action::copy, {}, "link", "to", "link").state, State::done);
    EXPECT_EQ(rig.perform(Action::copy, {}, "loop", "to", "loop").state, State::done);
    EXPECT_EQ(rig.sandbox.tree("to"), (std::vector<std::string>{"/ 0755 ", "link -> d ", "loop -> loop "}));
}

TEST(Copy, OfASocketIsLeftOut) {
    Rig rig;
    rig.sandbox.directory("to");
    rig.sandbox.socket("s");
    const Outcome outcome = rig.perform(Action::copy, {}, "s", "to", "s");
    EXPECT_EQ(outcome.left_out, std::vector<std::string>{"s"});
    EXPECT_TRUE(outcome.changes.empty());
    EXPECT_TRUE(rig.sandbox.names("to").empty());
}

TEST(Replace, WhatFailsPutsTheOldOneBack) {
    // The new one cannot be renamed to its final name after the old one has gone to the trash.
    for (int step = 1;; ++step) {
        Rig rig;
        rig.sandbox.directory("to");
        rig.sandbox.file("a", "new");
        rig.sandbox.file("to/a", "old");
        rig.os.fail_at = step;
        const Outcome outcome = rig.perform(Action::move, {}, "a", "to", "a", IfTaken::replace);
        SCOPED_TRACE("step " + std::to_string(step) + ": " + rig.os.last_call());
        const bool in_trash = rig.sandbox.exists("/home/.local/share/Trash/files/a");
        if (outcome.state == State::done) {
            EXPECT_EQ(rig.sandbox.read("to/a"), "new");
            EXPECT_TRUE(in_trash);
        } else {
            EXPECT_EQ(rig.sandbox.read("a"), "new");
            EXPECT_EQ(rig.sandbox.read("to/a"), "old");
            EXPECT_FALSE(in_trash);
        }
        if (rig.os.calls < step) {
            EXPECT_EQ(outcome.state, State::done);
            break;
        }
    }
}

// If even that is not possible, it can be taken back later.
TEST(Replace, WhatCannotBePutBackStaysInTheTrash) {
    Rig rig;
    rig.sandbox.directory("to");
    rig.sandbox.file("a", "new");
    rig.sandbox.file("to/a", "old");
    rig.os.before_call = [&](int) {
        if (rig.sandbox.exists("/home/.local/share/Trash/files/a")) rig.os.broken = {"rename"};
    };
    const Outcome outcome = rig.perform(Action::move, {}, "a", "to", "a", IfTaken::replace);
    EXPECT_EQ(outcome.state, State::failed);
    EXPECT_EQ(rig.sandbox.read("a"), "new");
    EXPECT_FALSE(rig.sandbox.exists("to/a"));
    rig.os.before_call = nullptr;
    rig.os.broken.clear();
    EXPECT_TRUE(rig.operations.take_back(outcome.changes).failures.empty());
    EXPECT_EQ(rig.sandbox.read("to/a"), "old");
}

TEST(Replace, IsAskedBeforeALongCopyAndNotAfterIt) {
    Rig rig;
    rig.sandbox.directory("to");
    rig.sandbox.file("a", "new");
    rig.sandbox.file("to/a", "old");
    bool wrote = false;
    rig.os.before_call = [&](int) { wrote = wrote || rig.os.last_call() == "write"; };
    EXPECT_EQ(rig.perform(Action::copy, {}, "a", "to", "a").state, State::taken);
    EXPECT_FALSE(wrote);
}

TEST(Replace, WithoutATrashNothingIsReplaced) {
    Rig rig;
    rig.sandbox.file("/home/file");
    files::Trash none(rig.os, rig.sandbox.home() + "/file/Trash");
    Operations operations(rig.os, none, rig.progress);
    rig.sandbox.file("a", "new");
    rig.sandbox.file("b", "old");
    const Outcome outcome = operations.perform({Action::rename, rig.sandbox.place(), "a", rig.sandbox.place(), "b", IfTaken::replace});
    EXPECT_EQ(outcome.state, State::failed);
    EXPECT_EQ(outcome.failure.reason().find("cannot be replaced: "), 0U) << outcome.failure.reason();
    EXPECT_EQ(rig.sandbox.read("a"), "new");
    EXPECT_EQ(rig.sandbox.read("b"), "old");
    EXPECT_EQ(operations.perform({Action::trash, rig.sandbox.place(), "a", {}, {}, IfTaken::ask}).state, State::no_trash);
}

TEST(TrashAndBack, WithContentPermissionsAndTimes) {
    Rig rig;
    rig.sandbox.directory("d", 0750);
    rig.sandbox.file("d/file", "text", 0600);
    rig.sandbox.pipe("d/pipe");
    const auto before = rig.sandbox.tree({}, true);
    const Outcome outcome = rig.perform(Action::trash, {}, "d");
    EXPECT_EQ(outcome.state, State::done);
    EXPECT_TRUE(rig.sandbox.names().empty());
    const model::TakenBack back = rig.operations.take_back(outcome.changes);
    EXPECT_TRUE(back.failures.empty());
    EXPECT_EQ(back.name, "d");
    auto after = rig.sandbox.tree({}, true);
    after[0] = before[0];  // the directory around it has changed twice
    EXPECT_EQ(after, before);
    EXPECT_TRUE(rig.sandbox.names("/home/.local/share/Trash/info").empty());
}

TEST(TakingBack, IfThePlaceIsTaken) {
    Rig rig;
    rig.sandbox.file("a", "first");
    const Outcome outcome = rig.perform(Action::trash, {}, "a");
    rig.sandbox.file("a", "second");
    const model::TakenBack back = rig.operations.take_back(outcome.changes);
    ASSERT_EQ(back.failures.size(), 1U);
    EXPECT_EQ(back.failures[0].reason(), "File exists");
    EXPECT_EQ(rig.sandbox.read("a"), "second");
    ASSERT_EQ(back.remaining.size(), 1U) << "it can be tried again";
    rig.sandbox.remove("a");
    EXPECT_TRUE(rig.operations.take_back(back.remaining).failures.empty());
    EXPECT_EQ(rig.sandbox.read("a"), "first");
}

TEST(TakingBack, OnlyTheSameEntry) {
    Rig rig;
    rig.sandbox.file("a", "mine");
    const Outcome outcome = rig.rename("a", "b");
    rig.sandbox.remove("b");
    EXPECT_EQ(rig.operations.take_back(outcome.changes).failures.at(0).reason(), "No such file or directory");
    // The number of the old file may be given to the next one, so another one is created in between.
    rig.sandbox.file("other");
    rig.sandbox.file("b", "of somebody else");
    if (test::status(rig.sandbox.path("b")).st_ino != outcome.changes[0].number) {
        const model::TakenBack back = rig.operations.take_back(outcome.changes);
        EXPECT_EQ(back.failures.at(0).reason(), "is not the same entry any more");
        EXPECT_TRUE(back.remaining.empty());
        EXPECT_EQ(rig.sandbox.read("b"), "of somebody else");
    }
}

// The directory may come back, for example with a disk that is plugged in again. What is in the trash must stay within
// reach until then.
TEST(TakingBack, IfTheOldDirectoryIsMissing) {
    Rig rig;
    rig.sandbox.directory("d");
    rig.sandbox.file("d/a", "text");
    const Outcome outcome = rig.perform(Action::trash, "d", "a");
    ::rename(rig.sandbox.path("d").c_str(), rig.sandbox.path("away").c_str());
    const model::TakenBack back = rig.operations.take_back(outcome.changes);
    ASSERT_EQ(back.failures.size(), 1U);
    EXPECT_EQ(back.failures[0].reason(), "No such file or directory");
    ASSERT_EQ(back.remaining.size(), 1U) << "it can be tried again";
    ::rename(rig.sandbox.path("away").c_str(), rig.sandbox.path("d").c_str());
    EXPECT_TRUE(rig.operations.take_back(back.remaining).failures.empty());
    EXPECT_EQ(rig.sandbox.read("d/a"), "text");
}

TEST(TakingBack, IfADirectoryMayNotBeEntered) {
    const test::Unprivileged user;
    if (!user.problem.empty()) GTEST_SKIP() << user.problem;
    for (const char* closed : {"from", "to"}) {
        for (const mode_t mode : {0, 0400, 0600}) {
            SCOPED_TRACE(std::string(closed) + " " + std::to_string(mode));
            Rig rig;
            rig.sandbox.directory("from");
            rig.sandbox.directory("to");
            rig.sandbox.file("from/a", "text");
            const Outcome outcome = rig.perform(Action::move, "from", "a", "to", "a");
            ASSERT_EQ(outcome.changes.size(), 1U);
            const std::string path = rig.sandbox.path(closed);
            chmod(path.c_str(), mode);
            const model::TakenBack back = rig.operations.take_back(outcome.changes);
            ASSERT_EQ(back.failures.size(), 1U);
            EXPECT_EQ(back.failures[0].entry, path);
            EXPECT_EQ(back.failures[0].reason(), "Permission denied");
            ASSERT_EQ(back.remaining.size(), 1U) << "it can be tried again";
            chmod(path.c_str(), 0755);
            EXPECT_EQ(rig.sandbox.read("to/a"), "text");
            EXPECT_TRUE(rig.operations.take_back(back.remaining).failures.empty());
            EXPECT_EQ(rig.sandbox.read("from/a"), "text");
        }
    }
}

TEST(TakingBack, SeveralChangesInReverseOrder) {
    Rig rig;
    rig.sandbox.file("a", "1");
    rig.sandbox.file("b", "2");
    std::vector<Change> changes;
    for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{{"a", "c"}, {"b", "a"}, {"c", "b"}}) {
        const Outcome outcome = rig.rename(from, to);
        ASSERT_EQ(outcome.state, State::done);
        changes.insert(changes.end(), outcome.changes.begin(), outcome.changes.end());
    }
    EXPECT_EQ(rig.sandbox.read("a"), "2");
    const model::TakenBack back = rig.operations.take_back(changes);
    EXPECT_EQ(back.done, 3U);
    EXPECT_EQ(rig.sandbox.read("a"), "1");
    EXPECT_EQ(rig.sandbox.read("b"), "2");
}

TEST(Create, DirectoriesAndFiles) {
    Rig rig;
    const files::Place place = rig.sandbox.place();
    EXPECT_EQ(rig.operations.make_directory(place, "d").state, State::done);
    const Outcome file = rig.operations.make_file(place, "a b");
    EXPECT_EQ(file.state, State::done);
    EXPECT_EQ(rig.sandbox.read("a b"), "");
    rig.sandbox.link("broken", "would-be-created");
    test::write_file(rig.sandbox.path("a b"), "content");
    for (const char* name : {"d", "a b", "broken"}) {
        EXPECT_EQ(rig.operations.make_directory(place, name).failure.reason(), "File exists");
        EXPECT_EQ(rig.operations.make_file(place, name).failure.reason(), "File exists");
    }
    EXPECT_EQ(rig.sandbox.names(), (std::vector<std::string>{"a b", "broken", "d"}));
    EXPECT_EQ(rig.sandbox.read("a b"), "content");
    rig.os.broken = {"mkdir"};
    rig.os.error = ENOSPC;
    EXPECT_EQ(rig.operations.make_directory(place, "new").failure.reason(), "No space left on device");
}

TEST(SetPermissions, AndBack) {
    Rig rig;
    rig.sandbox.file("a", "", 0640);
    rig.sandbox.link("link", "a");
    const files::Place place = rig.sandbox.place();
    const Outcome outcome = rig.operations.set_permissions(place, "a", 0755);
    EXPECT_EQ(test::status(rig.sandbox.path("a")).st_mode & 07777, 0755U);
    EXPECT_EQ(rig.operations.set_permissions(place, "link", 0600).state, State::failed) << "would change the target";
    EXPECT_EQ(test::status(rig.sandbox.path("a")).st_mode & 07777, 0755U);
    EXPECT_TRUE(rig.operations.take_back(outcome.changes).failures.empty());
    EXPECT_EQ(test::status(rig.sandbox.path("a")).st_mode & 07777, 0640U);
}

TEST(Cancelling, BeforeTheEndLeavesTheOriginal) {
    Rig rig;
    rig.sandbox.directory("to");
    rig.sandbox.directory("d");
    for (int index = 0; index < 20; ++index) rig.sandbox.file("d/" + std::to_string(index), "text");
    const auto before = rig.sandbox.tree("d");
    rig.os.before_call = [&](int call) { rig.progress.cancelled = call > 60; };
    EXPECT_EQ(rig.perform(Action::copy, {}, "d", "to", "d").state, State::cancelled);
    EXPECT_EQ(rig.sandbox.tree("d"), before);
    EXPECT_TRUE(rig.sandbox.names("to").empty());
}

TEST(NumberedNames, KeepTheEnding) {
    EXPECT_EQ(model::numbered_name("photo.jpg", 2), "photo (2).jpg");
    EXPECT_EQ(model::numbered_name("photo.tar.gz", 3), "photo (3).tar.gz");
    EXPECT_EQ(model::numbered_name("notes", 2), "notes (2)");
    EXPECT_EQ(model::numbered_name(".config", 2), ".config (2)");
    EXPECT_EQ(model::numbered_name("Mr. Smith wrote this", 2), "Mr. Smith wrote this (2)");
    EXPECT_EQ(model::numbered_name("a.b.c", 2), "a.b (2).c");
    EXPECT_EQ(model::numbered_name("a.", 2), "a. (2)");
    EXPECT_EQ(model::numbered_name("a", 2), "a (2)");
    EXPECT_EQ(model::numbered_name(".", 2), ". (2)");
    const std::string longest = model::numbered_name(std::string(251, 'x') + ".txt", 10);
    EXPECT_EQ(longest.size(), 255U);
    EXPECT_EQ(longest.substr(longest.size() - 9), " (10).txt");
    std::string umlauts;
    while (umlauts.size() < 254) umlauts += "ü";
    EXPECT_EQ(model::numbered_name(umlauts, 2).size(), 254U) << "cut between two characters";
}

}  // namespace
