#include <gtest/gtest.h>
#include <unistd.h>

#include "folder.hpp"
#include "process.hpp"

namespace {

using test::content;
using test::Folder;
using test::write;

Outcome editor(const std::vector<std::string>& arguments, const RunSetup& setup = {}) {
    return run_program(EDITOR_PATH, arguments, setup);
}

const char* const divider = "V1 a 0 12\nR1 a m 2\nR2 m 0 4\n";

unsigned number_at(const std::string& file, std::size_t at) {
    unsigned number = 0;
    for (std::size_t i = 4; i-- > 0;) number = number << 8 | static_cast<unsigned char>(file[at + i]);
    return number;
}

TEST(EditorProgram, Screenshot) {
    const Folder folder;
    write(folder / "a.net", divider);
    const Outcome outcome = editor({"--screenshot", folder / "a.bmp", "--size", "700x500", folder / "a.net"});
    EXPECT_EQ(outcome.code, 0) << outcome.err;
    EXPECT_EQ(outcome.out, "");
    EXPECT_EQ(outcome.err, "");
    const std::string picture = content(folder / "a.bmp");
    ASSERT_EQ(picture.size(), 54U + 700 * 500 * 3);
    EXPECT_EQ(number_at(picture, 18), 700U);
    EXPECT_EQ(number_at(picture, 22), 500U);

    // The window really shows something, and not always the same.
    EXPECT_EQ(editor({"--screenshot", folder / "empty.bmp", "--size", "700x500"}).code, 0);
    EXPECT_EQ(editor({"--screenshot", folder / "b.bmp", "--size", "700x500", "--select", "r2", folder / "a.net"}).code, 0);
    const std::string empty = content(folder / "empty.bmp");
    EXPECT_EQ(empty.size(), picture.size());
    EXPECT_NE(empty, picture);
    EXPECT_NE(content(folder / "b.bmp"), picture);
    EXPECT_NE(empty, empty.substr(0, 54) + std::string(empty.size() - 54, empty[54]));
    EXPECT_EQ(folder.files(), 4U);
    EXPECT_EQ(content(folder / "a.net"), divider);
}

// Neither X11 nor Wayland can be reached: the latter looks for a socket in XDG_RUNTIME_DIR even if nobody names one.
RunSetup without_display() {
    RunSetup setup;
    setup.without_variables = {"DISPLAY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "XDG_RUNTIME_DIR", "SDL_VIDEODRIVER"};
    return setup;
}

TEST(EditorProgram, WithoutADisplayItEndsWithAMessage) {
    // SDL is able to open a window that nobody can see. The editor would wait there for ever.
    const Folder folder;
    write(folder / "a.net", divider);
    RunSetup nothing = without_display();
    RunSetup nobody_answers = without_display();
    nobody_answers.variables = {{"DISPLAY", ":/no/such/display"}, {"WAYLAND_DISPLAY", folder / "no-socket"}};
    RunSetup empty_choice = without_display();
    empty_choice.variables = {{"SDL_VIDEODRIVER", ""}};
    RunSetup x11_chosen = without_display();
    x11_chosen.variables = {{"SDL_VIDEODRIVER", "x11"}};
    for (const RunSetup& setup : {nothing, nobody_answers, empty_choice, x11_chosen}) {
        const Outcome outcome = editor({folder / "a.net"}, setup);
        ASSERT_EQ(outcome.code, 1) << outcome.signal << outcome.err;
        EXPECT_EQ(outcome.out, "");
        EXPECT_NE(outcome.err.find("nodewise-editor: error: cannot "), std::string::npos) << outcome.err;
    }
    EXPECT_NE(editor({}, nothing).err.find("found no display"), std::string::npos);
}

TEST(EditorProgram, AScreenshotNeedsNoDisplay) {
    const Folder folder;
    write(folder / "a.net", divider);
    std::string first;
    for (const char* const driver : {"", "x11", "wayland", "offscreen", "no-such-driver"}) {
        RunSetup setup = without_display();
        setup.variables = {{"SDL_VIDEODRIVER", driver}};
        const Outcome outcome = editor({"--screenshot", folder / "a.bmp", folder / "a.net"}, setup);
        EXPECT_EQ(outcome.code, 0) << "'" << driver << "': " << outcome.err;
        const std::string picture = content(folder / "a.bmp");
        if (first.empty()) first = picture;
        EXPECT_EQ(picture.size(), 54U + 1000 * 700 * 3);
        EXPECT_TRUE(picture == first) << "'" << driver << "' changes the picture";
    }
}

TEST(EditorProgram, WrongUse) {
    const Folder folder;
    write(folder / "a.net", divider);
    write(folder / "bad.net", "V1 a 0 x\n");
    write(folder / "controlled.net", "V1 a 0 1\nR1 a 0 1\nE1 b 0 a 0 1\nR2 b 0 1\n");
    const std::string shot = folder / "x.bmp";
    const std::vector<std::vector<std::string>> cases = {
        {"--nonsense"}, {"--screenshot"}, {"--size", "700", "--screenshot", shot}, {"--size", "100x100", "--screenshot", shot},
        {"--size", "700x500x", "--screenshot", shot}, {"--size", "9000x500", "--screenshot", shot}, {"--size", "x", "--screenshot", shot},
        {"--screenshot", shot, "a", "b"}, {"--screenshot", shot, ""}, {"--screenshot", shot, "--select", "R9", folder / "a.net"}};
    for (const std::vector<std::string>& arguments : cases) {
        const Outcome outcome = editor(arguments);
        EXPECT_EQ(outcome.code, 2) << outcome.err;
        EXPECT_NE(outcome.err.find("nodewise-editor: error: "), std::string::npos);
    }
    EXPECT_EQ(editor({"--screenshot", shot, folder / "missing.net"}).code, 4);
    EXPECT_EQ(editor({"--screenshot", folder / "missing/x.bmp", folder / "a.net"}).code, 4);
    const Outcome bad = editor({"--screenshot", shot, folder / "bad.net"});
    EXPECT_EQ(bad.code, 3);
    EXPECT_NE(bad.err.find("bad.net:1:8: error:"), std::string::npos) << bad.err;
    const Outcome controlled = editor({"--screenshot", shot, folder / "controlled.net"});
    EXPECT_EQ(controlled.code, 3);
    EXPECT_NE(controlled.err.find("no symbol for E1"), std::string::npos) << controlled.err;
    EXPECT_EQ(folder.files(), 3U);
}

TEST(EditorProgram, HelpAndVersion) {
    EXPECT_EQ(editor({"--version"}).out, "nodewise-editor " PROGRAM_VERSION "\n");
    const Outcome help = editor({"--help"});
    EXPECT_EQ(help.code, 0);
    EXPECT_NE(help.out.find("--screenshot"), std::string::npos);
}

TEST(EditorProgram, AFullDiskIsAnError) {
    if (access("/dev/full", W_OK) != 0) GTEST_SKIP() << "/dev/full is not available";
    EXPECT_EQ(editor({"--screenshot", "/dev/full"}).code, 4);
}

}  // namespace
