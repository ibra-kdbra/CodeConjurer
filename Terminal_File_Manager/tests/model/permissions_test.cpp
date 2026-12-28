// The argument of chmod, compared with what the command of the system does.
#include "model/permissions.hpp"

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <random>

#include "support/pty_program.hpp"
#include "support/sandbox.hpp"

namespace {

using model::parse_permissions;

std::string result(std::string_view text, mode_t old_mode, bool is_directory = false) {
    const auto mode = parse_permissions(text, old_mode, is_directory, 022);
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, "%04o", static_cast<unsigned>(mode.value_or(0)));
    return mode ? buffer : "none";
}

TEST(Permissions, NumbersAndLetters) {
    EXPECT_EQ(result("644", 0777), "0644");
    EXPECT_EQ(result("0", 0777), "0000");
    EXPECT_EQ(result("4755", 0644), "4755");
    EXPECT_EQ(result("u+x", 0644), "0744");
    EXPECT_EQ(result("go-w,u=rw", 0777), "0655");
    EXPECT_EQ(result("a=r", 0777), "0444");
    EXPECT_EQ(result("+w", 0444), "0644") << "the umask counts if nobody is named";
    EXPECT_EQ(result("a+w", 0444), "0666");
    EXPECT_EQ(result("a+X", 0644), "0644");
    EXPECT_EQ(result("a+X", 0744), "0755");
    EXPECT_EQ(result("a+X", 0644, true), "0755");
    EXPECT_EQ(result("g=u", 0640), "0660");
    EXPECT_EQ(result("u+s,g+s,+t", 0755), "7755");
    EXPECT_EQ(result("u-x+r", 0300), "0600");
    EXPECT_EQ(result("755", 02700, true), "2755");
}

TEST(Permissions, WhatMeansNothing) {
    for (const char* text : {"", "8", "00644", "77777", "x", "u", "u+q", "u+x,", ",u+x", "u x", "rwx", "0x1", "u+x go-w", "\xff",
                             "64 4"}) {
        EXPECT_EQ(result(text, 0644), "none") << text;
    }
}

TEST(Permissions, AsTheCommandOfTheSystem) {
    if (access("/usr/bin/chmod", X_OK) != 0 && access("/bin/chmod", X_OK) != 0) GTEST_SKIP() << "no chmod here";
    const test::Sandbox sandbox;
    sandbox.file("file");
    sandbox.directory("directory");
    const mode_t mask = umask(0);
    umask(mask);
    std::mt19937 random(11);
    const auto pick = [&](const std::string& letters) { return letters.substr(random() % letters.size(), 1); };
    for (int round = 0; round < 300; ++round) {
        std::string text;
        for (unsigned part = 0; part <= random() % 3; ++part) {
            if (part > 0) text += ",";
            for (unsigned count = random() % 3; count > 0; --count) text += pick("ugoa");
            text += pick("+-=");
            if (random() % 5 == 0) text += pick("ugo");
            else for (unsigned count = random() % 4; count > 0; --count) text += pick("rwxXst");
        }
        const bool is_directory = random() % 2 == 0;
        const std::string path = sandbox.path(is_directory ? "directory" : "file");
        // The bits that the kernel itself removes for users without privileges are left out.
        const mode_t old_mode = random() % 01000;
        ASSERT_EQ(chmod(path.c_str(), old_mode), 0);
        test::ProgramSetup setup;
        setup.arguments = {"/bin/chmod", "--", text, path};
        const test::Output output = test::run(setup);
        // Status 1 without a change: the umask kept some bits, which chmod reports in addition.
        const auto ours = parse_permissions(text, old_mode, is_directory, mask);
        ASSERT_TRUE(ours) << text << " " << output.err;
        EXPECT_EQ(test::status(path).st_mode & 07777, *ours) << text << " for " << std::oct << old_mode << output.err;
    }
}

}  // namespace
