// What the keys and commands do. Everything happens in a sandbox, without a terminal.
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include "support/app_rig.hpp"

namespace {

using test::AppRig;
using Names = std::vector<std::string>;

const std::string up = "\x1b[A";
const std::string down = "\x1b[B";
const std::string right = "\x1b[C";
const std::string left = "\x1b[D";
const std::string escape = "\x1b";
const std::string enter = "\r";

struct App : AppRig, testing::Test {
    void files(const Names& names) {
        for (const std::string& name : names) sandbox.file(name, "content of " + name + "\n");
    }
};
using Keys = App;
using RmCommand = App;
using RenameCommand = App;
using DeleteCommand = App;
using CopyAndMoveCommands = App;
using CreateCommands = App;
using UndoKey = App;
using TypedLine = App;
using SearchKeys = App;
using OtherCommands = App;

TEST_F(Keys, MoveTheSelection) {
    files({"a", "b", "c", "d"});
    start();
    keys(down);
    EXPECT_EQ(selected(), "b");
    keys("j");
    EXPECT_EQ(selected(), "c");
    keys(up + "k");
    EXPECT_EQ(selected(), "a");
    keys("G");
    EXPECT_EQ(selected(), "d");
    keys("g");
    EXPECT_EQ(selected(), "a");
    keys("\x1b[F");
    EXPECT_EQ(selected(), "d");
    keys("\x1b[H");
    EXPECT_EQ(selected(), "a");
    keys("\x1b[6~");
    EXPECT_EQ(selected(), "d");
    keys("\x1b[5~");
    EXPECT_EQ(selected(), "a");
    EXPECT_FALSE(app->ended());
}

TEST_F(Keys, WalkThroughTheTree) {
    sandbox.directory("d");
    sandbox.file("d/inside");
    sandbox.link("link", "d");
    start();
    for (const std::string& key : {right, enter, std::string("l")}) {
        keys(key);
        EXPECT_EQ(browser().here().path, sandbox.path("d"));
        EXPECT_EQ(selected(), "inside");
        keys(left);
        EXPECT_EQ(browser().here().path, sandbox.path());
        EXPECT_EQ(selected(), "d");
    }
    keys(down + right);
    EXPECT_EQ(browser().here().path, sandbox.path("link")) << "the way over the link is remembered";
    keys("h");
    EXPECT_EQ(selected(), "link");
    keys(right + "\x7f");
    EXPECT_EQ(browser().here().path, sandbox.path());
    keys("~");
    EXPECT_EQ(browser().here().path, sandbox.home());
    keys("-");
    EXPECT_EQ(browser().here().path, sandbox.path());
}

TEST_F(Keys, WhatCannotBeOpened) {
    sandbox.link("broken", "nowhere");
    sandbox.pipe("pipe");
    start();
    keys(right);
    EXPECT_EQ(last_line(), "open \"broken\": the target \"nowhere\" is missing");
    keys(down + right);
    EXPECT_EQ(last_line(), "open \"pipe\": only directories and files can be opened");
    EXPECT_TRUE(programs.empty());
}

TEST_F(Keys, HiddenEntriesAndOrder) {
    files({"a", ".b"});
    sandbox.file("c", std::string(5000, 'x'));
    start();
    EXPECT_EQ(line(0).substr(line(0).size() - 3), "1/3");
    keys(".");
    EXPECT_EQ(browser().count(), 2U);
    EXPECT_EQ(last_line(), "entries with a dot are hidden");
    keys(".s");
    EXPECT_EQ(last_line(), "sorted by size");
    EXPECT_EQ(browser().entry(0).name, "c");
    keys("ssss");
    EXPECT_EQ(last_line(), "sorted by name");
    EXPECT_EQ(browser().entry(0).name, "a");
    settings.show_hidden = false;
    settings.order.reversed = true;
    start({}, ".b");
    EXPECT_EQ(browser().entry(0).name, "c");
    EXPECT_EQ(last_line(), "\".b\" is hidden; the key . shows it");
}

TEST_F(Keys, EndTheProgram) {
    files({"a"});
    for (const std::string& keys_that_end : {std::string("q"), std::string("\x03"), std::string(":q\r"), std::string(":quit\r"),
                                             std::string(":exit\r"), std::string(":ren\x03"), std::string("?\x03"), std::string("/a\x03")}) {
        start();
        EXPECT_FALSE(app->ended());
        keys(keys_that_end);
        EXPECT_TRUE(app->ended());
    }
    start();
    keys("?q");
    EXPECT_FALSE(app->ended()) << "closes only the help";
    // Pasted text is never taken for keys.
    keys("\x1b[200~q:rm\r\x1b[201~");
    EXPECT_FALSE(app->ended());
    EXPECT_TRUE(sandbox.exists("a"));
}

TEST_F(RmCommand, InAnEmptyDirectoryIsAMessage) {
    start();
    keys(down + up + right + " ");
    for (const char* name : {"rm", "remove", "delete", "rename x", "cp x", "mv x", "chmod 644", "open", "edit"}) {
        command(name);
        EXPECT_NE(message().find("there is no entry"), std::string::npos) << name;
    }
    EXPECT_TRUE(shows("(empty)"));
}

TEST_F(RmCommand, TheLastEntryOfTheListSelectsTheOneBefore) {
    files({"a", "b", "c"});
    start();
    keys("G");
    command("rm");
    EXPECT_EQ(selected(), "b");
    EXPECT_EQ(last_line(), "rm \"c\": in the trash, u takes this back");
    EXPECT_EQ(trashed(), Names{"c"});
    command("remove");
    command("rm");
    EXPECT_EQ(selected(), "<none>");
    EXPECT_TRUE(sandbox.names().empty());
    command("rm");
    EXPECT_EQ(last_line(), "rm: there is no entry");
}

TEST_F(RmCommand, InTheMiddleSelectsTheNextOne) {
    files({"a", "b", "c"});
    start({}, "b");
    command("rm");
    EXPECT_EQ(selected(), "c");
}

TEST_F(RmCommand, MarkedEntriesAndNotTheSelectedOne) {
    files({"a", "b", "c", "d"});
    start();
    keys(" " + down + down + " " + down);
    command("rm");
    EXPECT_EQ(sandbox.names(), (Names{"b", "d"}));
    EXPECT_EQ(last_line(), "rm 2 entries: 2 entries are in the trash, u takes this back");
    EXPECT_EQ(browser().mark_count(), 0U);
    keys("u");
    EXPECT_EQ(sandbox.names(), (Names{"a", "b", "c", "d"}));
}

TEST_F(RmCommand, TheOthersAreStillProcessedIfOneFails) {
    files({"a", "b", "c"});
    start();
    keys(" " + down + " " + down + " ");
    keys(":rm");
    sandbox.remove("b");  // meanwhile, by another program
    keys(enter);
    EXPECT_EQ(trashed(), (Names{"a", "c"}));
    EXPECT_EQ(last_line(), "rm 3 entries: 1 of 3 failed, \"b\": No such file or directory");
}

TEST_F(RmCommand, WhatFailsStaysMarked) {
    files({"a", "b"});
    start();
    keys(" " + down + " ");
    os->broken = {"rename"};
    os->error = EROFS;
    command("rm");
    EXPECT_EQ(last_line(), "rm 2 entries: 2 of 2 failed, \"a\": Read-only file system");
    EXPECT_EQ(browser().mark_count(), 2U);
    keys(down);
    keys(" ");
    command("rm");
    EXPECT_EQ(last_line(), "rm \"a\": Read-only file system");
}

TEST_F(RmCommand, WorksOnTheEntryThatWasVisibleWhenItWasEntered) {
    files({"b", "c"});
    start();
    keys(":rm");
    sandbox.file("a");  // now the first in the list
    refresh();
    keys(enter);
    EXPECT_EQ(sandbox.names(), (Names{"a", "c"}));
}

TEST_F(RmCommand, WithoutATrashOffersToDelete) {
    files({"a", "b"});
    sandbox.file("/home/file");
    settings.trash = sandbox.home() + "/file/Trash";
    start();
    command("rm");
    EXPECT_EQ(last_line().find("\"a\" cannot go to the trash: "), 0U) << last_line();
    EXPECT_NE(line(-1).find("[y/N]"), std::string::npos);
    keys(enter);
    EXPECT_EQ(last_line(), "rm \"a\": nothing was changed");
    EXPECT_TRUE(sandbox.exists("a"));
    command("rm");
    keys("x");
    EXPECT_TRUE(sandbox.exists("a")) << "every other key means no";
    command("rm");
    keys("y");
    EXPECT_EQ(sandbox.names(), Names{"b"});
    EXPECT_EQ(last_line(), "rm \"a\": deleted for good");
}

TEST_F(RenameCommand, ThenTheNextCommandMeansTheSameEntry) {
    files({"a", "b", "c"});
    start();
    command("rename zed");
    EXPECT_EQ(selected(), "zed");
    command("rm");
    EXPECT_EQ(sandbox.names(), (Names{"b", "c"}));
    EXPECT_EQ(trashed(), Names{"zed"});
}

TEST_F(RenameCommand, EveryCharacterCounts) {
    for (const std::string& name : {std::string("b_2.txt"), std::string("my new file"), std::string("größe-日本語.txt"), std::string("-rf"),
                                    std::string("a;b|c&d$e`f`"), std::string("50%s"), std::string("..."), std::string("it's \"so\"")}) {
        files({"a"});
        start();
        command("rename " + name);
        EXPECT_EQ(sandbox.names(), Names{name}) << last_line();
        EXPECT_EQ(sandbox.read(name), "content of a\n");
        sandbox.remove(name);
    }
    files({"a"});
    start();
    command("rename \" with spaces \"");
    EXPECT_EQ(sandbox.names(), Names{" with spaces "});
}

TEST_F(RenameCommand, DoesNotReplaceWithoutAQuestion) {
    files({"a", "b"});
    start();
    command("rename b");
    EXPECT_EQ(last_line(), "\"b\" exists. [r]eplace, [k]eep both, [c]ancel");
    EXPECT_EQ(sandbox.read("b"), "content of b\n");
    keys("x" + down);
    EXPECT_NE(last_line().find("exists"), std::string::npos) << "other keys are ignored";
    keys(enter);
    EXPECT_EQ(last_line(), "rename \"a\" to \"b\": nothing was changed");
    EXPECT_EQ(sandbox.names(), (Names{"a", "b"}));
    command("rename b");
    keys(escape);
    EXPECT_EQ(sandbox.names(), (Names{"a", "b"}));
    command("rename b");
    keys("k");
    EXPECT_EQ(sandbox.names(), (Names{"b", "b (2)"}));
    EXPECT_EQ(selected(), "b (2)");
    EXPECT_EQ(last_line(), "rename \"a\" to \"b\": done, with the name \"b (2)\"");
    command("rename b");
    keys("r");
    EXPECT_EQ(sandbox.names(), Names{"b"});
    EXPECT_EQ(sandbox.read("b"), "content of a\n");
    EXPECT_EQ(trashed(), Names{"b"});
    keys("u");
    EXPECT_EQ(sandbox.read("b"), "content of b\n");
    EXPECT_EQ(sandbox.read("b (2)"), "content of a\n");
}

TEST_F(RenameCommand, WithoutANameOpensTheLineWithThePresentOne) {
    files({"old name "});
    start();
    command("rename");
    EXPECT_EQ(last_line(), ":rename \"old name \"");
    keys("\x7f\x7f" + std::string("s\"") + enter);
    EXPECT_EQ(sandbox.names(), Names{"old names"});
}

TEST_F(RenameCommand, NamesThatAreNone) {
    files({"a"});
    start();
    for (const auto& [name, reason] : std::vector<std::pair<std::string, std::string>>{
             {"b/c", "a name must not contain /"}, {".", "is not a name for an entry"}, {"..", "is not a name for an entry"},
             {"\"\"", "a name is missing"}, {std::string(256, 'x'), "File name too long"}}) {
        command("rename " + name);
        EXPECT_NE(message().find(reason), std::string::npos) << message();
        EXPECT_EQ(sandbox.names(), Names{"a"});
    }
    command("rename a");
    EXPECT_EQ(last_line(), "\"a\" is called so already");
    keys(" ");
    files({"b"});
    refresh();
    keys(down + " ");
    command("rename x");
    EXPECT_EQ(last_line(), "rename works on one entry");
}

TEST_F(DeleteCommand, AsksWithTheNumberOfEntries) {
    sandbox.directory("photos");
    for (int index = 0; index < 12; ++index) sandbox.file("photos/" + std::to_string(index));
    files({"z"});
    start();
    columns = 120;
    resize(24, 120);
    command("delete");
    EXPECT_EQ(last_line(), "Delete \"photos\" with 12 entries inside for good? This cannot be taken back. [y/N]");
    keys(enter);
    EXPECT_EQ(last_line(), "delete: nothing was changed");
    command("delete");
    keys(escape);
    command("delete");
    keys("j");
    EXPECT_EQ(sandbox.names(), (Names{"photos", "z"}));
    command("delete");
    keys("y");
    EXPECT_EQ(sandbox.names(), Names{"z"});
    EXPECT_TRUE(trashed().empty());
    EXPECT_EQ(last_line(), "delete \"photos\": deleted for good");
    keys("u");
    EXPECT_EQ(last_line(), "there is nothing to take back");
    command("delete");
    EXPECT_EQ(last_line(), "Delete \"z\" for good? This cannot be taken back. [y/N]");
}

// The answer belongs to the entry that was counted, not to another one that has the name in the meantime.
TEST_F(DeleteCommand, SparesWhatHasTakenThePlace) {
    files({"a", "b"});
    start();
    command("delete");
    ::rename(sandbox.path("a").c_str(), sandbox.path("moved").c_str());
    sandbox.file("a", "another one");
    keys("y");
    EXPECT_EQ(sandbox.read("a"), "another one");
    EXPECT_TRUE(sandbox.exists("moved"));
    EXPECT_EQ(message(), "delete \"a\": was replaced by another program");
    refresh();
    command("delete");
    keys("y");
    EXPECT_FALSE(sandbox.exists("a"));
}

TEST_F(CopyAndMoveCommands, IntoADirectoryAndToANewName) {
    files({"a", "b"});
    sandbox.directory("d");
    start();
    command("cp d");
    EXPECT_EQ(sandbox.read("d/a"), "content of a\n");
    EXPECT_EQ(last_line(), "cp \"a\" to \"d\": done");
    command("cp e");
    EXPECT_EQ(sandbox.read("e"), "content of a\n");
    EXPECT_EQ(selected(), "e") << "the new entry is selected";
    keys("g");
    command("mv d");
    EXPECT_EQ(last_line(), "\"a\" exists. [r]eplace, [k]eep both, [c]ancel");
    keys("c");
    command("mv ~/moved here");
    EXPECT_EQ(sandbox.read("/home/moved here"), "content of a\n");
    EXPECT_FALSE(sandbox.exists("a"));
    EXPECT_EQ(selected(), "b");
    command("mv missing/x");
    EXPECT_NE(message().find("No such file or directory"), std::string::npos);
    command("cp new/");
    EXPECT_NE(message().find("No such file or directory"), std::string::npos);
    EXPECT_FALSE(sandbox.exists("new"));
}

TEST_F(CopyAndMoveCommands, OntoItselfAndIntoItself) {
    sandbox.directory("a");
    sandbox.directory("a/b");
    sandbox.file("f");
    start();
    const auto before = sandbox.tree();
    command("cp a/b");
    EXPECT_EQ(last_line(), "cp \"a\" to \"a/b\": a directory cannot be put into itself");
    command("mv a");
    EXPECT_EQ(last_line(), "mv \"a\" to \"a\": a directory cannot be put into itself");
    keys("G");
    command("cp f");
    EXPECT_EQ(last_line(), "cp \"f\" to \"f\": source and target are the same");
    command("cp .");
    EXPECT_EQ(last_line(), "cp \"f\" to \".\": source and target are the same");
    EXPECT_EQ(sandbox.tree(), before);
}

TEST_F(CopyAndMoveCommands, SeveralWithAnswersForAll) {
    files({"a", "b", "c"});
    sandbox.directory("d");
    for (const char* name : {"d/a", "d/b", "d/c"}) sandbox.file(name, "old");
    start();
    keys(" ");
    keys(down + down);  // d comes last
    keys("g" + down + " " + down + " ");
    command("cp d");
    EXPECT_EQ(last_line(), "\"a\" exists. [r]eplace, [k]eep both, [c]ancel; R, K, C for all");
    keys("k");
    EXPECT_EQ(last_line().find("\"b\" exists."), 0U);
    keys("R");
    EXPECT_EQ(sandbox.names("d"), (Names{"a", "a (2)", "b", "c"}));
    EXPECT_EQ(sandbox.read("d/a"), "old");
    EXPECT_EQ(sandbox.read("d/b"), "content of b\n");
    EXPECT_EQ(trashed(), (Names{"b", "c"}));
    keys("u");
    EXPECT_EQ(sandbox.names("d"), (Names{"a", "b", "c"}));
    EXPECT_EQ(sandbox.read("d/b"), "old");
}

// What has the wanted name is the directory in which all this happens. In the trash it would take the new entry with it.
TEST_F(CopyAndMoveCommands, TheDirectoryAroundIsNotReplaced) {
    sandbox.directory("d");
    sandbox.directory("d/d");
    sandbox.file("d/d/inner", "1");
    sandbox.file("d/outer", "2");
    start("d");
    const auto before = sandbox.tree();
    for (const std::string command_name : {"mv", "cp"}) {
        command(command_name + " ..");
        EXPECT_EQ(last_line().find("\"d\" exists."), 0U) << last_line();
        keys("r");
        EXPECT_EQ(last_line(), command_name + " \"d\" to \"..\": contains the entry that should replace it");
        EXPECT_EQ(sandbox.tree(), before);
    }
    EXPECT_FALSE(sandbox.exists("/home/.local/share/Trash/files/d"));
}

TEST_F(CreateCommands, DirectoriesAndFiles) {
    files({"m"});
    start();
    command("mkdir a b");
    EXPECT_EQ(selected(), "a b");
    EXPECT_EQ(last_line(), "\"a b\" was created");
    command("touch z");
    EXPECT_EQ(selected(), "z");
    command("touch m");
    EXPECT_EQ(last_line(), "touch \"m\": File exists");
    EXPECT_EQ(sandbox.read("m"), "content of m\n");
    command("mkdir m");
    EXPECT_EQ(last_line(), "mkdir \"m\": File exists");
    command("mkdir a/b");
    EXPECT_EQ(last_line(), "mkdir \"a/b\": a name must not contain /");
    command("mkdir");
    EXPECT_EQ(last_line(), "mkdir needs an argument: mkdir NAME");
    os->broken = {"mkdir"};
    os->error = ENOSPC;
    command("mkdir new");
    EXPECT_EQ(last_line(), "mkdir \"new\": No space left on device");
    os->broken.clear();
    keys("uu");
    EXPECT_EQ(sandbox.names(), Names{"m"});
}

TEST_F(UndoKey, ManyStepsBackwards) {
    files({"0"});
    start();
    for (int step = 1; step <= 120; ++step) command("rename " + std::to_string(step));
    EXPECT_EQ(sandbox.names(), Names{"120"});
    for (int step = 0; step < 100; ++step) keys("u");
    EXPECT_EQ(sandbox.names(), Names{"20"});
    EXPECT_EQ(last_line(), "taken back: rename \"20\" to \"21\"");
    keys("u");
    EXPECT_EQ(last_line(), "there is nothing to take back");
    EXPECT_EQ(selected(), "20");
    // The limit holds for every kind of step.
    for (int step = 1; step <= 110; ++step) command("chmod " + std::string(step % 2 == 0 ? "644" : "600"));
    for (int step = 0; step < 100; ++step) command("undo");
    command("undo");
    EXPECT_EQ(last_line(), "there is nothing to take back");
}

// A move to another file system makes new files with other numbers. The steps before it must still find theirs.
TEST_F(UndoKey, StepsBeforeAMoveToAnotherFileSystem) {
    sandbox.directory("disk");
    sandbox.directory("tree");
    sandbox.file("tree/a", "text");
    start({}, "tree");
    keys("l");
    command("rename b");
    keys("h");
    command("rename wood");
    os->directories_are_file_systems = true;
    command("mv disk");
    ASSERT_EQ(sandbox.read("disk/wood/b"), "text") << message();
    // They take the numbers that are free now, otherwise the way back could get the same ones by chance.
    for (int index = 0; index < 20; ++index) sandbox.file("/home/" + std::to_string(index));
    for (int step = 0; step < 3; ++step) {
        keys("u");
        EXPECT_EQ(message().find("taken back"), 0U) << message();
    }
    EXPECT_EQ(sandbox.read("tree/a"), "text");
    EXPECT_TRUE(sandbox.names("disk").empty());
}

TEST_F(UndoKey, IfThePlaceIsTakenItCanBeTriedAgain) {
    files({"a"});
    start();
    command("rename b");
    files({"a"});
    keys("u");
    EXPECT_EQ(last_line(), "taking back rename \"a\" to \"b\": \"a\": File exists");
    EXPECT_EQ(sandbox.names(), (Names{"a", "b"}));
    sandbox.remove("a");
    keys("u");
    EXPECT_EQ(sandbox.names(), Names{"a"});
}

TEST_F(TypedLine, EmptyUnknownAndSimilar) {
    files({"a"});
    start();
    command("");
    command("   ");
    EXPECT_EQ(app->state().message, std::nullopt);
    command("renmae b");
    EXPECT_EQ(last_line(), "unknown command \"renmae\"; did you mean \"rename\"?");
    command("xyzzy");
    EXPECT_EQ(last_line(), "unknown command \"xyzzy\"; :help lists all");
    command("rm a");
    EXPECT_EQ(last_line(), "rm takes no argument") << "otherwise somebody would expect that \"a\" is removed";
    command("  mkdir d");
    EXPECT_TRUE(sandbox.exists("d"));
}

TEST_F(TypedLine, EscapeGivesUp) {
    files({"a"});
    start();
    keys(":rm" + escape);
    keys(enter);
    EXPECT_TRUE(sandbox.exists("a"));
    EXPECT_EQ(programs.size(), 1U) << "Enter opened the file and did not run the command";
}

TEST_F(TypedLine, EarlierLines) {
    files({"a"});
    start();
    command("mkdir x1");
    command("mkdir x2");
    keys(":half" + up);
    EXPECT_EQ(last_line(), ":mkdir x2");
    keys(up + up + up);
    EXPECT_EQ(last_line(), ":mkdir x1");
    keys(down + down);
    EXPECT_EQ(last_line(), ":half") << "what was typed before is not lost";
    keys(down + escape);
}

TEST_F(TypedLine, CompletesCommandsAndNames) {
    files({"file one", "file two", "other", ".hidden", "größe-1", "größe-2"});
    sandbox.directory("directory");
    sandbox.file("directory/inside");
    start({}, "other");
    keys(":ren\t");
    EXPECT_EQ(last_line(), ":rename");
    keys("fi\t");
    EXPECT_EQ(last_line(), ":rename file");
    keys("\t");
    EXPECT_EQ(line(-2), "file one  file two");
    keys("o\t");
    EXPECT_EQ(last_line(), ":rename file one");
    keys("\x15" "cd di\t");
    EXPECT_EQ(last_line(), ":cd directory/");
    keys("\t");
    EXPECT_EQ(last_line(), ":cd directory/inside");
    keys("\x15" "cd zzz\t");
    EXPECT_EQ(line(-2), "nothing begins with this");
    keys("\x15" "cd g\t");
    EXPECT_EQ(last_line(), ":cd größe-");
    keys("\x15" "cp .h\t");
    EXPECT_EQ(last_line(), ":cp .hidden");
    keys("\x15" "cp ~/\t" + escape);
    keys(":m\t");
    EXPECT_EQ(line(-2), "messages  mkdir  mv");
    keys("\x15" "cd /no-such-directory/\t");
    EXPECT_EQ(line(-2), "nothing begins with this");
    keys("\x15\t");
    EXPECT_NE(line(-2).find("rename"), std::string::npos);
}

TEST_F(TypedLine, WhatIsShownIsWhatIsExecuted) {
    files({"a"});
    start();
    const std::string name = "0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 END";
    keys(":rename " + name);
    EXPECT_NE(last_line().find("6789 END"), std::string::npos) << "the cursor stays visible";
    keys("\x1b[H");
    EXPECT_EQ(last_line().find(":rename 0123"), 0U);
    resize(10, 30);
    keys("\x1b[F");
    EXPECT_NE(last_line().find("6789 END"), std::string::npos);
    keys(enter);
    EXPECT_EQ(sandbox.names(), Names{name});
}

TEST_F(SearchKeys, WhileTypingAndFurther) {
    files({"alpha", "beta", "Gamma", "gamut", "zeta"});
    start();
    keys("/ga");
    EXPECT_EQ(selected(), "Gamma");
    keys("mu");
    EXPECT_EQ(selected(), "gamut");
    keys("\x7f\x7f" + enter);
    EXPECT_EQ(selected(), "Gamma");
    keys("n");
    EXPECT_EQ(selected(), "gamut");
    keys("n");
    EXPECT_EQ(selected(), "Gamma") << "begins again at the top";
    keys("N");
    EXPECT_EQ(selected(), "gamut");
    keys("/xyz");
    EXPECT_EQ(line(-2), "no entry contains \"xyz\"");
    EXPECT_EQ(selected(), "gamut");
    keys("\x15" "alp");
    EXPECT_EQ(selected(), "alpha");
    keys(escape);
    EXPECT_EQ(selected(), "gamut") << "Esc goes back";
}

TEST_F(SearchKeys, NothingSearchedYet) {
    start();
    keys("n");
    EXPECT_EQ(last_line(), "nothing has been searched yet; the key is /");
    keys("/x" + enter + "n");
    EXPECT_EQ(last_line(), "no entry contains \"x\"");
}

TEST_F(SearchKeys, FilterUntilEscape) {
    files({"one.txt", "two.txt", "three.c"});
    start({}, "two.txt");
    keys("f.TXT");
    EXPECT_EQ(browser().count(), 2U);
    EXPECT_EQ(selected(), "two.txt");
    keys(enter);
    EXPECT_NE(line(0).find("filter: .TXT"), std::string::npos);
    EXPECT_EQ(browser().count(), 2U);
    keys("fx" + enter);
    EXPECT_TRUE(shows("(no match)"));
    keys(escape);
    EXPECT_EQ(browser().count(), 3U);
    keys("fone" + escape);
    EXPECT_EQ(browser().count(), 3U);
}

TEST_F(OtherCommands, CdGoesToPathsAndHome) {
    sandbox.directory("a b");
    sandbox.file("f");
    start();
    command("cd a b");
    EXPECT_EQ(browser().here().path, sandbox.path("a b"));
    command("cd ..");
    EXPECT_EQ(browser().here().path, sandbox.path());
    EXPECT_EQ(browser().selected()->name, "a b");
    command("cd");
    EXPECT_EQ(browser().here().path, sandbox.home());
    command("cd -");
    EXPECT_EQ(browser().here().path, sandbox.path());
    command("cd ~");
    EXPECT_EQ(browser().here().path, sandbox.home());
    command("cd " + sandbox.path());
    command("cd missing");
    EXPECT_EQ(last_line(), "cd \"missing\": No such file or directory");
    command("cd f");
    EXPECT_EQ(last_line(), "cd \"f\": Not a directory");
    EXPECT_EQ(browser().here().path, sandbox.path());
    settings.home.clear();
    start();
    keys("~");
    EXPECT_EQ(last_line(), "there is no home directory");
}

TEST_F(OtherCommands, Chmod) {
    files({"a", "b"});
    start();
    command("chmod u+x");
    EXPECT_EQ(test::status(sandbox.path("a")).st_mode & 0777, 0744U);
    EXPECT_NE(line(1).find("a*"), std::string::npos);
    command("chmod 9");
    EXPECT_EQ(last_line(), "chmod: \"9\" is neither like 644 nor like u+x");
    keys(" " + down + " ");
    command("chmod 600");
    EXPECT_EQ(last_line(), "chmod 600: 2 entries changed");
    keys("u");
    EXPECT_EQ(test::status(sandbox.path("a")).st_mode & 0777, 0744U);
    EXPECT_EQ(test::status(sandbox.path("b")).st_mode & 0777, 0644U);
}

TEST_F(OtherCommands, SortAndSet) {
    sandbox.file("big", std::string(3000, 'x'));
    files({"a", ".b"});
    sandbox.directory("z");
    start();
    command("sort size");
    EXPECT_EQ(selected(), "a");
    EXPECT_EQ(last_line(), "sorted by size");
    command("sort name reverse");
    EXPECT_EQ(browser().entry(0).name, "z");
    command("sort wrong");
    EXPECT_NE(message().find("\"wrong\" is none of"), std::string::npos);
    command("sort name");
    command("set dirsfirst nohidden bytes");
    EXPECT_EQ(browser().entry(0).name, "z");
    EXPECT_EQ(browser().count(), 3U);
    EXPECT_EQ(last_line(), "nohidden dirsfirst bytes");
    keys("G");
    EXPECT_NE(last_line().find(" 3000 "), std::string::npos) << last_line();
    command("set colour");
    EXPECT_NE(message().find("\"colour\" is none of"), std::string::npos);
    command("set nodirsfirst hidden nobytes");
    EXPECT_EQ(browser().count(), 4U);
    command("set");
    EXPECT_EQ(last_line(), "hidden nodirsfirst nobytes") << "without an argument the present settings";
}

TEST_F(OtherCommands, HelpAndMessages) {
    files({"a"});
    start();
    keys("?");
    EXPECT_EQ(line(0), "Help  (Esc closes)");
    keys("\x1b[6~");
    EXPECT_NE(all().find("PageUp"), 0U);
    keys("G");
    EXPECT_EQ(last_line().find("line "), 0U);
    keys("g" + escape);
    EXPECT_NE(line(0), "Help  (Esc closes)");
    command("help rename");
    EXPECT_EQ(last_line(), "rename NAME: gives the entry a new name in this directory");
    command("help nothing");
    EXPECT_EQ(last_line(), "there is no command \"nothing\"");
    command("messages");
    EXPECT_TRUE(shows("rename NAME: gives the entry")) << all();
    keys("q");
    command("help");
    EXPECT_EQ(line(0), "Help  (Esc closes)");
}

TEST_F(OtherCommands, Programs) {
    files({"a b;c", "-x"});
    settings.visual = "my-editor '--with option'";
    settings.editor = "other";
    start({}, "a b;c");
    keys(enter);
    ASSERT_EQ(programs.size(), 1U);
    EXPECT_EQ(programs[0].arguments, (Names{"my-editor", "--with option", "a b;c"}));
    EXPECT_EQ(programs[0].directory.path, sandbox.path());
    keys("g" + std::string("l"));
    EXPECT_EQ(programs[1].arguments.back(), "./-x") << "not taken for an option";
    command("shell");
    EXPECT_EQ(programs[2].arguments, Names{"/bin/sh"});
    command("open");
    EXPECT_EQ(programs[3].arguments, (Names{"xdg-open", "./-x"}));
    program_problem = "No such file or directory";
    command("edit");
    EXPECT_EQ(last_line(), "edit \"-x\": my-editor: No such file or directory");
    settings.visual = "'";
    start();
    keys(enter);
    EXPECT_NE(message().find("a quotation mark is missing"), std::string::npos);
    settings.visual = " ";
    settings.editor.clear();
    start();
    keys(enter);
    EXPECT_EQ(programs.back().arguments[0], "less");
}

// Without the directory in front of it, the desktop would open an address or write a letter instead of showing the file.
TEST_F(OtherCommands, OpenTakesANameForNothingElse) {
    files({"mailto:somebody"});
    start();
    command("open");
    ASSERT_EQ(programs.size(), 1U);
    EXPECT_EQ(programs[0].arguments, (Names{"xdg-open", "./mailto:somebody"}));
}

TEST_F(OtherCommands, ReadOnly) {
    files({"a"});
    sandbox.directory("d");
    settings.read_only = true;
    settings.visual = "editor";
    start();
    const auto before = sandbox.tree();
    for (const char* line : {"rm", "remove", "delete", "rename b", "mkdir x", "touch x", "cp x", "mv x", "chmod 600", "open", "edit",
                             "shell", "undo"}) {
        command(line);
        EXPECT_NE(message().find("is switched off by --read-only"), std::string::npos) << line;
    }
    keys("u");
    EXPECT_NE(message().find("switched off"), std::string::npos);
    keys(enter);
    ASSERT_EQ(programs.size(), 1U);
    EXPECT_EQ(programs[0].arguments, (Names{"less", "a"})) << "shown, not edited";
    EXPECT_TRUE(programs[0].look_only);
    EXPECT_EQ(sandbox.tree(), before);
    EXPECT_NE(line(0).find("[read-only]"), std::string::npos);
    command("cd d");
    EXPECT_EQ(browser().here().path, sandbox.path("d"));
}

TEST_F(OtherCommands, TheDirectoryDisappears) {
    sandbox.directory("d");
    sandbox.file("d/a");
    start("d");
    keys(":rm");
    sandbox.remove("d");
    refresh();
    EXPECT_EQ(browser().here().path, sandbox.path());
    EXPECT_FALSE(message().empty());
    keys(enter);
    EXPECT_NE(message().find("No such file or directory"), std::string::npos) << last_line();
    keys("j");
    EXPECT_TRUE(shows("(empty)"));
}

TEST_F(OtherCommands, NamesThatLookTheSame) {
    sandbox.file("x\x80", "first");
    sandbox.file("x\x81", "second");
    start();
    EXPECT_EQ(line(1).substr(0, 60).find("x\uFFFD") != std::string::npos, true);
    keys(down);
    command("rename second");
    EXPECT_EQ(sandbox.read("second"), "second");
    EXPECT_EQ(sandbox.read("x\x80"), "first");
    command("rm");
    EXPECT_EQ(sandbox.names(), Names{"x\x80"});
}

}  // namespace
