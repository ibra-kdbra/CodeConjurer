// The trash, compared with the specification of freedesktop.org.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>

#include "files/trash.hpp"
#include "support/sandbox.hpp"
#include "support/special_os.hpp"

namespace {

using files::Failure;
using files::Trash;
using test::Sandbox;

TEST(TrashCan, FileAndNoteAsInTheSpecification) {
    const Sandbox sandbox;
    sandbox.file("a b%ü\n", "text");
    files::Os os;
    Trash trash(os, sandbox.trash());
    const files::Place work = sandbox.place();
    const files::Trashed trashed = trash.put(work.handle->get(), work.path, "a b%ü\n");
    EXPECT_FALSE(sandbox.exists("a b%ü\n"));
    EXPECT_EQ(test::read_file(sandbox.trash() + "/files/a b%ü\n"), "text");
    EXPECT_EQ(trashed.directory, sandbox.trash() + "/files");
    const std::string note = test::read_file(sandbox.trash() + "/info/a b%ü\n.trashinfo");
    const std::size_t date = std::min(note.find("DeletionDate="), note.size());
    EXPECT_EQ(note.substr(0, date), "[Trash Info]\nPath=" + work.path + "/a%20b%25%C3%BC%0A\n");
    std::string form = note.substr(date);
    std::replace_if(form.begin(), form.end(), [](char c) { return c >= '0' && c <= '9'; }, '0');
    EXPECT_EQ(form, "DeletionDate=0000-00-00T00:00:00\n");
    EXPECT_EQ(test::status(sandbox.trash() + "/info").st_mode & 0777, 0700U);
    trash.forget(trashed);
    EXPECT_TRUE(sandbox.names("/home/.local/share/Trash/info").empty());
}

TEST(TrashCan, EqualNamesGetNumbers) {
    const Sandbox sandbox;
    files::Os os;
    Trash trash(os, sandbox.trash());
    const files::Place work = sandbox.place();
    for (int round = 1; round <= 3; ++round) {
        sandbox.file("a", std::to_string(round));
        trash.put(work.handle->get(), work.path, "a");
    }
    sandbox.file("/home/.local/share/Trash/files/a.4", "without a note");
    sandbox.directory("a");
    trash.put(work.handle->get(), work.path, "a");
    EXPECT_EQ(sandbox.names("/home/.local/share/Trash/files"), (std::vector<std::string>{"a", "a.2", "a.3", "a.4", "a.5"}));
    EXPECT_EQ(sandbox.names("/home/.local/share/Trash/info"),
              (std::vector<std::string>{"a.2.trashinfo", "a.3.trashinfo", "a.5.trashinfo", "a.trashinfo"}));
    EXPECT_EQ(sandbox.read("/home/.local/share/Trash/files/a.2"), "2");
}

TEST(TrashCan, NamesOfTheGreatestLength) {
    const Sandbox sandbox;
    files::Os os;
    Trash trash(os, sandbox.trash());
    const files::Place work = sandbox.place();
    std::string name;
    while (name.size() < 254) name += "ü";
    sandbox.file(name, "long");
    const files::Trashed trashed = trash.put(work.handle->get(), work.path, name);
    EXPECT_EQ(trashed.name.size() % 2, 0U) << "cut between two characters";
    EXPECT_EQ(test::read_file(files::join(trashed.directory, trashed.name)), "long");
}

TEST(TrashCan, LinksAreThrownAwayAsLinks) {
    const Sandbox sandbox;
    sandbox.directory("d");
    sandbox.file("d/kept");
    sandbox.link("link", "d");
    files::Os os;
    Trash trash(os, sandbox.trash());
    const files::Place work = sandbox.place();
    trash.put(work.handle->get(), work.path, "link");
    EXPECT_FALSE(sandbox.exists("link"));
    EXPECT_TRUE(sandbox.exists("d/kept"));
}

TEST(TrashCan, WhateverFailsTheEntryStaysAndNoNoteIsLeft) {
    for (int step = 1;; ++step) {
        const Sandbox sandbox;
        sandbox.file("a", "text");
        test::SpecialOs os;
        Trash trash(os, sandbox.trash());
        const files::Place work = sandbox.place();
        os.fail_at = step;
        bool failed = false;
        try {
            trash.put(work.handle->get(), work.path, "a");
        } catch (const Failure&) {
            failed = true;
        }
        SCOPED_TRACE("step " + std::to_string(step) + ": " + os.last_call());
        const bool has_notes = sandbox.exists("/home/.local/share/Trash/info");
        const std::size_t notes = has_notes ? sandbox.names("/home/.local/share/Trash/info").size() : 0;
        EXPECT_EQ(sandbox.exists("a"), failed);
        EXPECT_EQ(notes, failed ? 0U : 1U);
        if (os.calls < step) {
            EXPECT_FALSE(failed);
            break;
        }
    }
}

TEST(TrashCan, WithoutAUsableTrash) {
    const Sandbox sandbox;
    sandbox.file("a", "text");
    sandbox.file("/home/file");
    files::Os os;
    const files::Place work = sandbox.place();
    Trash trash(os, sandbox.home() + "/file/Trash");
    try {
        trash.put(work.handle->get(), work.path, "a");
        ADD_FAILURE();
    } catch (const Failure& failure) {
        EXPECT_EQ(failure.error, EXDEV);
        EXPECT_NE(failure.reason().find("Not a directory"), std::string::npos) << failure.reason();
    }
    EXPECT_EQ(sandbox.read("a"), "text");
}

TEST(TrashCan, WhatIsInTheTrashStaysThere) {
    const Sandbox sandbox;
    sandbox.file("a");
    files::Os os;
    Trash trash(os, sandbox.trash());
    const files::Place work = sandbox.place();
    trash.put(work.handle->get(), work.path, "a");
    const files::Place inside = sandbox.place("/home/.local/share/Trash/files");
    EXPECT_THROW(trash.put(inside.handle->get(), inside.path, "a"), Failure);
    const files::Place home = sandbox.place("/home");
    EXPECT_THROW(trash.put(home.handle->get(), home.path, ".local"), Failure) << "contains the trash";
    EXPECT_TRUE(sandbox.exists("/home/.local/share/Trash/files/a"));
}

// Pretends that the home directory lies on another file system, and that the sandbox is the top of its own.
class TwoFileSystems : public files::Os {
public:
    explicit TwoFileSystems(const Sandbox& sandbox) : home_(test::status(sandbox.home()).st_ino), top_(sandbox.path("/")) {}
    int stat_at(int directory, const std::string& name, struct stat& result, bool follow) override {
        const int status = Os::stat_at(directory, name, result, follow);
        if (result.st_ino == home_ || name.rfind(top_ + "/home", 0) == 0) result.st_dev += 1000;
        if (name[0] == '/' && name.rfind(top_, 0) != 0) result.st_dev += 2000;
        return status;
    }

private:
    ino_t home_;
    std::string top_;
};

// The sandbox itself expects that nothing is added next to its two directories.
struct Cleaner {
    const Sandbox& sandbox;
    ~Cleaner() {
        sandbox.remove("/.Trash");
        sandbox.remove("/.Trash-" + std::to_string(geteuid()));
        sandbox.remove("/way");
    }
};

TEST(TrashCan, OnAnotherFileSystem) {
    const Sandbox sandbox;
    TwoFileSystems os(sandbox);
    Trash trash(os, sandbox.trash());
    const files::Place work = sandbox.place();
    const std::string user = std::to_string(geteuid());
    // Neither a link nor a directory without the sticky bit is trusted.
    sandbox.directory("extra-shared", 0777);
    const Cleaner cleaner{sandbox};
    sandbox.link("/.Trash", sandbox.path("extra-shared"));
    sandbox.file("a", "1");
    EXPECT_EQ(trash.put(work.handle->get(), work.path, "a").directory, sandbox.path("/.Trash-" + user + "/files"));
    EXPECT_NE(sandbox.read("/.Trash-" + user + "/info/a.trashinfo").find("\nPath=work/a\n"), std::string::npos)
        << "relative to the top directory";
    sandbox.remove("/.Trash");
    sandbox.directory("/.Trash", 0777);
    sandbox.file("a", "2");
    EXPECT_EQ(trash.put(work.handle->get(), work.path, "a").name, "a.2") << "no sticky bit";
    chmod(sandbox.path("/.Trash").c_str(), 01777);
    sandbox.file("a", "3");
    EXPECT_EQ(trash.put(work.handle->get(), work.path, "a").directory, sandbox.path("/.Trash/" + user + "/files"));
    sandbox.remove("/.Trash");

    // Another user of a shared disk may have been faster, to get at what is thrown away.
    sandbox.remove("/.Trash-" + user);
    sandbox.link("/.Trash-" + user, sandbox.path("extra-shared"));
    sandbox.file("a", "4");
    try {
        trash.put(work.handle->get(), work.path, "a");
        ADD_FAILURE() << "given to somebody else";
    } catch (const Failure& failure) {
        EXPECT_NE(failure.reason().find("does not belong to this user"), std::string::npos) << failure.reason();
    }
    EXPECT_EQ(sandbox.read("a"), "4");
    EXPECT_TRUE(sandbox.names("extra-shared").empty());
}

// Another program changes a link in the path of the directory, after the trash was found and before the note is written.
TEST(TrashCan, APathThatChangesMeanwhile) {
    const Sandbox sandbox;
    sandbox.directory("deep");
    sandbox.file("deep/a", "text");
    sandbox.link("/way", sandbox.path("deep"));
    const Cleaner cleaner{sandbox};
    const files::Place place = sandbox.place("/way");
    class Changing : public TwoFileSystems {
    public:
        explicit Changing(const Sandbox& sandbox) : TwoFileSystems(sandbox), sandbox_(sandbox) {}
        int stat_at(int directory, const std::string& name, struct stat& result, bool follow) override {
            if (name == sandbox_.path("/.Trash")) {
                sandbox_.remove("/way");
                sandbox_.link("/way", "/");
            }
            return TwoFileSystems::stat_at(directory, name, result, follow);
        }

    private:
        const Sandbox& sandbox_;
    } os(sandbox);
    Trash trash(os, sandbox.trash());
    const std::string own = "/.Trash-" + std::to_string(geteuid());
    EXPECT_NO_THROW({ EXPECT_EQ(trash.put(place.handle->get(), place.path, "a").directory, sandbox.path(own + "/files")); });
    EXPECT_EQ(sandbox.read(own + "/files/a"), "text");
    EXPECT_NE(sandbox.read(own + "/info/a.trashinfo").find("\nPath=work/deep/a\n"), std::string::npos);
}

TEST(TrashCan, EncodingOfPaths) {
    EXPECT_EQ(files::percent_encoded("/a-b_c.d~e/1"), "/a-b_c.d~e/1");
    EXPECT_EQ(files::percent_encoded("\xff\n=;"), "%FF%0A%3D%3B");
}

}  // namespace
