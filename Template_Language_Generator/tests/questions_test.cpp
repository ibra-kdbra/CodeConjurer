// The questions, on a pseudo terminal that the test opens itself.
#include <gtest/gtest.h>
#include <signal.h>

#include <algorithm>

#include "core/license.hpp"
#include "support.hpp"

using namespace support;

namespace {

// The last characters of each question in their order, for a licence with a holder.
const std::vector<std::string> all_questions = {
    "Name of the project: ", "Description, one line: ", "Language\n", "Standard\n", "Kind\n", "Linking\n",
    "Build files\n", "With a first test\n", "License\n", "Copyright holder", "Create a new directory\n",
    "Create a git repository\n", "Create the project? [Y/n] "};

// Answers the questions until "stop" appears. "special" gives answers that are not the default.
void answer_until(TerminalSession& session, const std::string& stop, const std::map<std::string, std::string>& special = {}) {
    for (const std::string& question : all_questions) {
        session.wait_for(question);
        if (question == stop) {
            return;
        }
        const auto answer = special.find(question);
        if (answer != special.end()) {
            session.type(answer->second + "\n");
        } else {
            session.type(question == all_questions[0] ? "demo\n"
                         : question == "License\n"    ? "MIT\n"
                         : question == "Copyright holder" ? "Jane\n"
                                                         : "\n");
        }
    }
}

struct Entry {
    std::string number;
    std::string text;
};

// Reads the menu from the screen: "  12) text  explanation".
std::vector<Entry> read_menu(const std::string& screen) {
    std::vector<Entry> result;
    std::size_t begin = 0;
    for (std::size_t end = 0; (end = screen.find('\n', begin)) != std::string::npos; begin = end + 1) {
        const std::string line = screen.substr(begin, end - begin);
        const std::size_t bracket = line.find(") ");
        if (bracket == std::string::npos) {
            continue;
        }
        const std::string text = line.substr(bracket + 2);
        result.push_back({line.substr(line.find_first_not_of(' '), bracket - line.find_first_not_of(' ')), text.substr(0, text.find(' '))});
    }
    return result;
}

}  // namespace

TEST(Questions, AllDefaults) {
    const TemporaryDirectory work;
    TerminalSession session({"--no-config", "--author", "Jane"}, {work.path()});
    session.wait_for("Name of the project: ");
    session.type("Weather Station\n");
    session.wait_for("Description, one line: ");
    session.type("\n");
    for (const char* question : {"Language\n", "Standard\n", "Kind\n", "Linking\n", "Build files\n", "With a first test\n",
                                 "License\n", "Create a new directory\n", "Create a git repository\n"}) {
        session.wait_for(question);
        EXPECT_NE(session.wait_for("Choice ").find("(default)"), std::string::npos) << question;
        session.type("\n");
    }
    const std::string summary = session.wait_for("Create the project? [Y/n] ");
    for (const char* line : {"Directory     Weather-Station\n", "Name          Weather Station\n", "Language      C11\n",
                             "Kind          executable, dynamic\n", "Build files   both\n", "Tests         yes\n",
                             "License       Unlicense\n", "Repository    with a first commit\n"}) {
        EXPECT_NE(summary.find(line), std::string::npos) << line << summary;
    }
    EXPECT_FALSE(fs::exists(work / "Weather-Station"));
    session.type("\n");
    EXPECT_EQ(session.wait_for_end(), 0);
    EXPECT_EQ(session.output().rfind("Created Weather-Station\n", 0), 0U);
    EXPECT_TRUE(session.settings_are_intact());
    EXPECT_TRUE(fs::exists(work / "Weather-Station/.git"));

    // The same as with options.
    fs::remove_all(work / "Weather-Station/.git");
    const auto with_questions = snapshot(work / "Weather-Station");
    fs::remove_all(work / "Weather-Station");
    EXPECT_EQ(run_cgen({"Weather Station", "--no-config"}, {work.path()}).status, 0);
    EXPECT_EQ(snapshot(work / "Weather-Station"), with_questions);
}

// Every number of every menu, compared with the text that is shown beside it.
TEST(Questions, EveryNumberMeansTheTextBesideIt) {
    const TemporaryDirectory work;
    const std::vector<std::pair<std::string, std::string>> menus = {
        {"Language\n", "Language      "},
        {"Standard\n", "Language      "},
        {"Linking\n", "Kind          library, "},
        {"Build files\n", "Build files   "},
        {"With a first test\n", "Tests         "}};
    for (const auto& [question, label] : menus) {
        for (int number = 1, count = 1; number <= count; ++number) {
            TerminalSession session({"demo", "--no-config", "--type=library"}, {work.path()});
            session.wait_for("one line: ");
            session.type("\n");
            std::string text;
            for (const auto& [other, unused] : menus) {
                session.wait_for(other);
                const std::vector<Entry> menu = read_menu(session.wait_for("Choice "));
                if (other == question) {
                    count = static_cast<int>(menu.size());
                    ASSERT_EQ(menu[static_cast<std::size_t>(number - 1)].number, std::to_string(number));
                    text = menu[static_cast<std::size_t>(number - 1)].text;
                    // The number and the text are the same answer.
                    session.type((number % 2 == 0 ? std::to_string(number) : text) + "\n");
                } else {
                    session.type("\n");
                }
            }
            session.wait_for("License\n");
            session.type("none\n");
            session.wait_for("Copyright holder");
            session.type("\n");
            session.wait_for("new directory\n");
            session.type("yes\n");
            session.wait_for("git repository\n");
            session.type("no\n");
            const std::string summary = session.wait_for("[Y/n] ");
            EXPECT_NE(summary.find(label + text), std::string::npos) << label << text << "\n" << summary;
            session.type("n");
            EXPECT_EQ(session.wait_for_end(), 1);
        }
    }
    EXPECT_TRUE(snapshot(work.path()).empty());
}

TEST(Questions, KindDirectoryAndRepositoryByNumber) {
    const std::vector<std::pair<std::string, std::string>> kinds = {{"1", "executable"}, {"2", "library"}};
    const std::vector<std::pair<std::string, std::string>> repositories = {
        {"1", "with a first commit"}, {"2", "without a commit"}, {"3", "no"}};
    for (const auto& [kind, shown_kind] : kinds) {
        for (const auto& [repository, shown_repository] : repositories) {
            const TemporaryDirectory work;
            TerminalSession session({"--no-config"}, {work.path()});
            answer_until(session, all_questions.back(), {{"Kind\n", kind},
                                                         {"Create a new directory\n", kind},
                                                         {"Create a git repository\n", repository}});
            for (const std::string& text : {"Kind          " + shown_kind + ",", "Repository    " + shown_repository + "\n",
                                            std::string(kind == "1" ? "Directory     demo\n" : "Directory     the working directory\n")}) {
                EXPECT_NE(session.screen().find(text), std::string::npos) << text << session.screen();
            }
            session.type("y");
            EXPECT_EQ(session.wait_for_end(), 0);
            const fs::path project = kind == "1" ? work / "demo" : work.path();
            EXPECT_EQ(fs::exists(project / "include"), kind == "2");
            EXPECT_EQ(fs::exists(project / ".git"), repository != "3");
            EXPECT_EQ(fs::exists(project / ".git/refs/heads/main"), repository == "1");
        }
    }
}

// The file holds the text of the licence that was shown beside the number.
TEST(Questions, EveryLicence) {
    const TemporaryDirectory work;
    const std::vector<std::string> given = {"--no-config", "--description=", "--lang=c",  "--std=11",
                                            "--type=executable", "--linking=dynamic", "--build=make", "--no-tests",
                                            "--no-git", "--year=2031", "--author=Jane Doe", "--output=."};
    std::size_t count = 1;
    for (std::size_t number = 1; number <= count; ++number) {
        std::vector<std::string> arguments = given;
        const std::string name = "p" + std::to_string(number);
        arguments.push_back(name);
        TerminalSession session(arguments, {work.path()});
        session.wait_for("License\n");
        const std::vector<Entry> menu = read_menu(session.wait_for("Choice "));
        count = menu.size();
        ASSERT_EQ(menu[number - 1].number, std::to_string(number));
        session.type(std::to_string(number) + "\n");
        session.wait_for("[Y/n] ");
        session.type("y");
        ASSERT_EQ(session.wait_for_end(), 0);
        const std::string id = menu[number - 1].text;
        if (id == "none") {
            EXPECT_FALSE(fs::exists(work / name / "LICENSE"));
            continue;
        }
        EXPECT_NE(read_file(work / name / "src/main.c").find("SPDX-License-Identifier: " + id + " "), std::string::npos) << id;
        // Words that appear only in this text or family of texts.
        const std::map<std::string, std::string> marks = {
            {"Unlicense", "free and unencumbered software released into the public domain"},
            {"CC0-1.0", "CC0 1.0 Universal"},
            {"MIT", "Permission is hereby granted, free of charge"},
            {"ISC", "ISC License"},
            {"0BSD", "Copyright (C) 2031 by Jane Doe"},
            {"BSD-1-Clause", "2031 Jane Doe. All rights reserved."},
            {"BSD-2-Clause", "2. Redistributions in binary form"},
            {"BSD-3-Clause", "3. Neither the name of the copyright holder"},
            {"Apache-2.0", "Apache License\n                           Version 2.0"},
            {"MPL-2.0", "Mozilla Public License Version 2.0"},
            {"LGPL-3.0", "GNU LESSER GENERAL PUBLIC LICENSE\n                       Version 3"},
            {"AGPL-3.0", "GNU AFFERO GENERAL PUBLIC LICENSE\n                       Version 3"},
            {"GPL-2.0", "GNU GENERAL PUBLIC LICENSE\n                       Version 2"},
            {"GPL-3.0", "GNU GENERAL PUBLIC LICENSE\n                       Version 3"},
        };
        const std::string family = id.substr(0, std::min(id.find("-only"), id.find("-or-later")));
        ASSERT_EQ(marks.count(family), 1U) << id;
        EXPECT_NE(read_file(work / name / "LICENSE").find(marks.at(family)), std::string::npos) << id;
    }
    EXPECT_EQ(count, cgen::all_licenses().size());
}

TEST(Questions, WrongAnswersAreRepeatedWithAReason) {
    const TemporaryDirectory work;
    write_file(work / "taken/file", "");
    TerminalSession session({"--no-config"}, {work.path()});
    const std::vector<std::pair<std::string, std::string>> names = {
        {"", "is empty"}, {"C#demo", "contains '#'"}, {"it's", "contains '''"}, {"taken", "taken exists already"},
        {"\xff", "not valid UTF-8"}, {std::string(1001, 'x'), "longer than 1000"}, {std::string(65, 'x'), "65 characters"}};
    for (const auto& [answer, reason] : names) {
        session.wait_for("Name of the project: ");
        session.type(answer + "\n");
        session.wait_for(reason);
    }
    session.wait_for("Name of the project: ");
    session.type("  demo  \n");
    session.wait_for("one line: ");
    session.type(std::string(1001, 'x') + "\n");
    session.wait_for("longer than 1000 bytes");
    session.wait_for("one line: ");
    session.type(std::string(1000, 'x') + "\n");
    session.wait_for("Language\n");
    for (const char* answer : {"+2", "02", "2 1", "2x", "*", "3", "0", "-1", "rust"}) {
        session.wait_for("Choice [1]: ");
        session.type(std::string(answer) + "\n");
        session.wait_for("is not in the list");
    }
    session.wait_for("Choice [1]: ");
    session.type("c+\n");
    session.wait_for("Standard\n");
    session.wait_for("C++17 (default)");
    session.wait_for("Choice [3]: ");
    session.type("c++\n");
    session.wait_for("fits to C++11 and C++14");
}

TEST(Questions, OrdinaryCharacters) {
    const TemporaryDirectory work;
    TerminalSession session({"demo", "--no-config", "--lang=c", "--std=11", "--type=executable", "--linking=dynamic", "--build=make",
                             "--tests", "--license=MIT", "--output=.", "--no-git"},
                            {work.path()});
    session.wait_for("one line: ");
    session.type("  a\\b \"q\" 'r' $(id) %s é C:\\data\\new `x`  \n");
    session.wait_for("Copyright holder");
    session.type("José \\ \"x\" $HOME %d\n");
    session.wait_for("[Y/n] ");
    session.type("Y");
    ASSERT_EQ(session.wait_for_end(), 0);
    EXPECT_NE(read_file(work / "demo/README.md").find("\na\\b \"q\" 'r' $(id) %s é C:\\data\\new \\`x\\`\n"), std::string::npos);
    EXPECT_NE(read_file(work / "demo/LICENSE").find(" José \\ \"x\" $HOME %d\n"), std::string::npos);
}

TEST(Questions, EndOfInputAndInterruptAtEveryQuestion) {
    const TemporaryDirectory work;
    for (const std::string& question : all_questions) {
        for (const bool interrupt : {false, true}) {
            TerminalSession session({"--no-config"}, {work.path()});
            answer_until(session, question);
            session.type(interrupt ? "\x03" : "\x04");
            EXPECT_EQ(session.wait_for_end(), interrupt ? 128 + SIGINT : 1) << question;
            EXPECT_TRUE(session.settings_are_intact()) << question;
            EXPECT_EQ(session.output(), "") << question;
            if (!interrupt) {
                EXPECT_NE(session.screen().find("\ncgen: the input ended"), std::string::npos) << question;
            }
        }
    }
    EXPECT_TRUE(snapshot(work.path()).empty());
}

TEST(Questions, RefusedSummary) {
    const TemporaryDirectory work;
    TerminalSession session({"--no-config"}, {work.path()});
    answer_until(session, all_questions.back());
    session.type("x");
    session.wait_for("press y or n");
    session.wait_for("[Y/n] ");
    session.type("n");
    EXPECT_EQ(session.wait_for_end(), 1);
    EXPECT_TRUE(session.settings_are_intact());
    EXPECT_TRUE(snapshot(work.path()).empty());
}

TEST(Questions, NoQuestionForGivenOptions) {
    const TemporaryDirectory work;
    TerminalSession session({"demo", "--no-config", "--description=", "--lang=c", "--std=11", "--type=library", "--linking=both",
                             "--build=make", "--tests", "--license=Unlicense", "--output=.", "--no-git"},
                            {work.path()});
    EXPECT_EQ(session.wait_for("Create the project? [Y/n] ").find("Choice"), std::string::npos);
    session.type("y");
    EXPECT_EQ(session.wait_for_end(), 0);
}

TEST(Questions, YesAsksNothing) {
    const TemporaryDirectory work;
    TerminalSession session({"demo", "--yes", "--no-config"}, {work.path()});
    EXPECT_EQ(session.wait_for_end(), 0);
    EXPECT_EQ(session.screen(), "");
    TerminalSession without_name({"--yes", "--no-config"}, {work.path()});
    EXPECT_EQ(without_name.wait_for_end(), 2);
}

TEST(Questions, ErrorsBeforeTheFirstQuestion) {
    const TemporaryDirectory work;
    fs::create_directories(work / "taken/x");
    TerminalSession taken({"taken", "--no-config"}, {work.path()});
    EXPECT_EQ(taken.wait_for_end(), 1);
    EXPECT_EQ(taken.screen(), "cgen: taken exists already\n");
    for (const std::vector<std::string>& arguments :
         std::vector<std::vector<std::string>>{{"a/b"}, {"--linking=both"}, {"--std=20"}, {"--output=missing"}, {"--type=library", "m"}}) {
        TerminalSession session(arguments, {work.path()});
        EXPECT_EQ(session.wait_for_end(), 2);
        EXPECT_EQ(session.screen().rfind("cgen: ", 0), 0U) << session.screen();
    }
}

TEST(Questions, SettingsFileGivesTheDefaults) {
    const TemporaryDirectory work;
    write_file(work / "config", "lang = c++\nstd = 20\ntype = library\nlinking = both\nbuild = make\nlicense = ISC\n"
                                "author = Jane\ntests = no\ngit = none\noutput = sub\n");
    fs::create_directory(work / "sub");
    TerminalSession session({"demo", "--config", "config"}, {work.path()});
    session.wait_for("one line: ");
    session.type("\n");
    for (const char* text : {"C++ (default)", "C++20 (default)", "library (default)", "both (default)", "make (default)",
                             "no (default)", "ISC License (default)", "[Jane]", "yes (default)", "no (default)"}) {
        session.wait_for(text);
        session.type("\n");
    }
    session.wait_for("Directory     sub/demo\n");
    session.wait_for("[Y/n] ");
    session.type("y");
    EXPECT_EQ(session.wait_for_end(), 0);
    EXPECT_TRUE(fs::exists(work / "sub/demo/include/demo/demo.hpp"));
}

TEST(Questions, NoNewDirectory) {
    const TemporaryDirectory work;
    TerminalSession session({"--no-config"}, {work.path()});
    answer_until(session, all_questions.back(), {{"Create a new directory\n", "no"}, {"Create a git repository\n", "empty"}});
    session.type("\n");
    EXPECT_EQ(session.wait_for_end(), 0);
    EXPECT_TRUE(fs::exists(work / "README.md"));
    EXPECT_TRUE(fs::exists(work / ".git"));
}

TEST(Questions, NoQuestionAboutGitInsideOfARepository) {
    const TemporaryDirectory work;
    if (run({"git", "init", "--quiet", work.path()}, {{}, clean_environment()}).status != 0) {
        GTEST_SKIP() << "git is not installed";
    }
    TerminalSession session({"demo", "--no-config", "--description=", "--lang=c", "--std=11", "--type=executable",
                             "--linking=dynamic", "--build=make", "--tests", "--license=Unlicense"},
                            {work.path()});
    session.wait_for("Create a new directory\n");
    session.type("\n");
    session.wait_for("No git repository will be created: the place belongs to a git repository already.\n");
    session.wait_for("[Y/n] ");
    session.type("y");
    EXPECT_EQ(session.wait_for_end(), 0);
    EXPECT_FALSE(fs::exists(work / "demo/.git"));
}

// The answers before this question are not lost.
TEST(Questions, CommitWithoutNameAndAddress) {
    const TemporaryDirectory work;
    if (!has_program("git")) {
        GTEST_SKIP() << "git is not installed";
    }
    Surroundings setup{work.path(), {{"GIT_AUTHOR_NAME", ""}, {"GIT_AUTHOR_EMAIL", ""}, {"GIT_COMMITTER_NAME", ""}, {"GIT_COMMITTER_EMAIL", ""}}};
    setup.without = {"EMAIL"};
    TerminalSession session({"--no-config"}, setup);
    answer_until(session, all_questions.back(), {{"Create a git repository\n", "yes\nempty"}});
    EXPECT_NE(session.screen().find("a commit needs your name and mail address"), std::string::npos) << session.screen();
    session.type("y");
    EXPECT_EQ(session.wait_for_end(), 0);
    EXPECT_TRUE(fs::exists(work / "demo/.git"));
}

TEST(Questions, NameOfALibraryOfTheSystem) {
    const TemporaryDirectory work;
    TerminalSession session({"m", "--no-config", "--description=", "--lang=c", "--std=11"}, {work.path()});
    session.wait_for("Kind\n");
    session.type("library\n");
    session.wait_for("would hide libm of the system");
    session.wait_for("Name of the project: ");
    session.type("dl\n");
    session.wait_for("would hide libdl");
    session.wait_for("Name of the project: ");
    session.type("mathematics\n");
    session.wait_for("Linking\n");
}
