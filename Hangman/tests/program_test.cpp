// Starts the program as a user would, and checks its output and the way it ends.
#include "scratch_directory.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

struct Result {
    int status = -1; // 1000 + signal if the program was killed
    std::string out;
    std::string err;
};

class Program : public testing::Test {
protected:
    Result run(std::vector<std::string> arguments, const std::string& input = "", const std::string& output = "",
               const std::string& start = "/") {
        scratch.write("in", input);
        const std::string outPath = output.empty() ? scratch.path("out") : output;
        const pid_t child = fork();
        if (child == 0) {
            dup2(open((inputPath.empty() ? scratch.path("in") : inputPath).c_str(), O_RDONLY), 0);
            dup2(open(outPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600), 1);
            dup2(open(scratch.path("err").c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600), 2);
            unsetenv("DISPLAY");
            unsetenv("XDG_DATA_HOME");
            unsetenv("XDG_CONFIG_HOME");
            setenv("HOME", scratch.path("home").c_str(), 1);
            std::vector<char*> argv{const_cast<char*>(HANGMAN_PROGRAM)};
            for (std::string& argument : arguments) {
                argv.push_back(argument.data());
            }
            argv.push_back(nullptr);
            if (chdir(start.c_str()) == 0) {
                execv(HANGMAN_PROGRAM, argv.data());
            }
            _exit(127);
        }
        Result result;
        int status = 0;
        if (child > 0 && waitpid(child, &status, 0) == child) {
            result.status = WIFEXITED(status) ? WEXITSTATUS(status) : 1000 + WTERMSIG(status);
        }
        result.out = output.empty() ? scratch.read("out") : "";
        result.err = scratch.read("err");
        return result;
    }

    std::string inputPath; // read by the program instead of the text for `input`
    ScratchDirectory scratch;
};

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_F(Program, AWonGame) {
    const std::string list = scratch.write("words.csv", "T-shirt,Light clothes\n");
    const Result result = run({"--terminal", "--words", list, "--seed", "1"}, "t\ne\nE\ns\nh\ni\nr\n");
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(result.err, "");
    EXPECT_EQ(result.out, "Hangman. Words: " + list + " (1)\n"
                          "Type one letter or the whole word per line. Also: :hint, :giveup, :quit\n"
                          "\n"
                          "Round 1, 6 letters\n"
                          "Hint:   Light clothes\n"
                          "Word:   _ - _ _ _ _ _\n"
                          "Errors: 0 of 6\n"
                          "\"t\" is in the word.\n"
                          "Word:   T - _ _ _ _ t\n"
                          "Errors: 0 of 6, letters: t\n"
                          "\"e\" is not in the word.\n"
                          "Word:   T - _ _ _ _ t\n"
                          "Errors: 1 of 6, letters: t e\n"
                          "\"E\" was already guessed.\n"
                          "Word:   T - _ _ _ _ t\n"
                          "Errors: 1 of 6, letters: t e\n"
                          "\"s\" is in the word.\n"
                          "Word:   T - s _ _ _ t\n"
                          "Errors: 1 of 6, letters: t e s\n"
                          "\"h\" is in the word.\n"
                          "Word:   T - s h _ _ t\n"
                          "Errors: 1 of 6, letters: t e s h\n"
                          "\"i\" is in the word.\n"
                          "Word:   T - s h i _ t\n"
                          "Errors: 1 of 6, letters: t e s h i\n"
                          "\"r\" is in the word.\n"
                          "Word:   T - s h i r t\n"
                          "Errors: 1 of 6, letters: t e s h i r\n"
                          "You win! The word is \"T-shirt\": 45 points.\n"
                          "\n"
                          "Round 2, 6 letters\n"
                          "Hint:   Light clothes\n"
                          "Word:   _ - _ _ _ _ _\n"
                          "Errors: 0 of 6\n"
                          "\n"
                          "Rounds won: 1, lost: 0, best series: 1, points: 45\n");
}

TEST_F(Program, ALostGame) {
    const std::string list = scratch.write("words.csv", "harbour\n");
    const Result result = run({"--terminal", "--words", list, "--errors", "3"}, "x\r\nport\r\n\r\ny\r\n");
    EXPECT_EQ(result.status, 0);
    EXPECT_TRUE(contains(result.out, "\"port\" is not the word."));
    EXPECT_TRUE(contains(result.out, "Errors: 3 of 3"));
    EXPECT_TRUE(contains(result.out, "You lose! The word was \"harbour\"."));
    EXPECT_TRUE(contains(result.out, "Rounds won: 0, lost: 1"));
}

TEST_F(Program, EndOfInputInTheMiddle) {
    const std::string list = scratch.write("words.csv", "harbour\n");
    for (const char* input : {"", "h", "h\n", "h\nx\n"}) {
        const Result result = run({"--terminal", "--words", list}, input);
        EXPECT_EQ(result.status, 0) << input;
        EXPECT_TRUE(contains(result.out, "Rounds won: 0, lost: 0")) << "a round that did not end does not count";
    }
}

TEST_F(Program, SameSeedSameOutput) {
    std::string input;
    for (int i = 0; i < 30; ++i) {
        input += "e\na\n:giveup\n";
    }
    const Result first = run({"--terminal", "--seed", "7"}, input);
    const Result second = run({"--terminal", "--seed", "7"}, input);
    const Result other = run({"--terminal", "--seed", "8"}, input);
    EXPECT_EQ(first.status, 0);
    EXPECT_EQ(first.out, second.out) << "although the statistics were saved in between";
    EXPECT_NE(first.out, other.out);
}

TEST_F(Program, CommandsInTheTerminal) {
    const std::string list = scratch.write("words.csv", "harbour,Ships are safe here\nspoon\n");
    const Result result = run({"--terminal", "--words", list, "--no-hint", "--max-length", "7", "--min-length", "6"},
                              ":hint\n:hint\n:dance\n5\n?!\n\xFF\n:giveup\n:quit\nh\n");
    EXPECT_EQ(result.status, 0);
    EXPECT_TRUE(contains(result.out, "Hint:   hidden"));
    EXPECT_TRUE(contains(result.out, "The hint costs one error.\nHint:   Ships are safe here"));
    EXPECT_TRUE(contains(result.out, "Unknown command \":dance\""));
    EXPECT_TRUE(contains(result.out, "\"5\" is no letter."));
    EXPECT_TRUE(contains(result.out, "\"?!\" has no letters."));
    EXPECT_TRUE(contains(result.out, "not valid UTF-8"));
    EXPECT_TRUE(contains(result.out, "You gave up. The word was \"harbour\"."));
    EXPECT_FALSE(contains(result.out, "\"h\" is")) << "nothing is read after :quit";
}

TEST_F(Program, OutputThatCannotBeWritten) {
    if (access("/dev/full", W_OK) != 0) {
        GTEST_SKIP() << "there is no /dev/full";
    }
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{"--terminal"}, {"--help"}, {"--version"}, {"--list-info"}}) {
        const Result result = run(arguments, "a\nb\n", "/dev/full");
        EXPECT_EQ(result.status, 1) << arguments[0];
        EXPECT_TRUE(contains(result.err, "standard output"));
    }
}

TEST_F(Program, ReaderThatClosesThePipe) {
    int ends[2];
    ASSERT_EQ(pipe(ends), 0);
    close(ends[0]);
    const Result result = run({"--terminal"}, "a\n", "/dev/fd/" + std::to_string(ends[1]));
    close(ends[1]);
    EXPECT_LT(result.status, 1000) << "killed by signal " << result.status - 1000;
}

TEST_F(Program, InputWithoutLineEnds) {
    const Result result = run({"--terminal"}, std::string(300000, 'a'));
    EXPECT_EQ(result.status, 1);
    EXPECT_TRUE(contains(result.err, "too long"));
}

TEST_F(Program, InputThatCannotBeRead) {
    inputPath = scratch.path();
    const Result result = run({"--terminal"});
    EXPECT_EQ(result.status, 1);
    EXPECT_EQ(result.err, "hangman: cannot read standard input\n");
}

TEST_F(Program, StatisticsAreSavedUnlessForbidden) {
    const std::string list = scratch.write("words.csv", "ab\n");
    run({"--terminal", "--words", list, "--no-save"}, "a\nb\n");
    EXPECT_FALSE(std::filesystem::exists(scratch.path("home")));
    run({"--terminal", "--words", list}, "a\nb\n:giveup\n");
    EXPECT_EQ(scratch.read("home/.local/share/hangman/statistics.txt"),
              "hangman statistics 1\nwon 1\nlost 1\nseries 0\nbest 1\npoints 20\nopen ab\nend\n");
    scratch.write("home/.local/share/hangman/statistics.txt", "won everything");
    const Result damaged = run({"--terminal", "--words", list}, "a\nb\n");
    EXPECT_EQ(damaged.status, 0);
    EXPECT_TRUE(contains(damaged.err, "damaged"));
    EXPECT_EQ(scratch.read("home/.local/share/hangman/statistics.txt.damaged-1"), "won everything");
}

TEST_F(Program, StatisticsThatCannotBeSaved) {
    const std::string list = scratch.write("words.csv", "ab\n");
    scratch.write("home", "a file");
    const Result result = run({"--terminal", "--words", list}, "a\nb\na\nb\n");
    EXPECT_EQ(result.status, 1);
    EXPECT_TRUE(contains(result.out, "Rounds won: 2")) << "the game goes on";
    EXPECT_EQ(std::count(result.err.begin(), result.err.end(), '\n'), 1);
}

TEST_F(Program, CheckingAList) {
    const std::string good = scratch.write("good.csv", "Word,Hint,Category\nspoon,,Kitchen\nSPOON,For soup,Kitchen\ncat,,Animals\n");
    Result result = run({"--check", good});
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(result.out, "List:         " + good + "\nWords:        2\nCategories:   2\n  Kitchen: 1\n  Animals: 1\n"
                          "Merged lines: 1\nFaulty lines: 0\n");
    const std::string bad = scratch.write("bad.csv", "spoon\n1234\n\"cup\n");
    result = run({"--check", bad});
    EXPECT_EQ(result.status, 3);
    EXPECT_TRUE(contains(result.out, "Faulty lines: 2"));
    EXPECT_TRUE(contains(result.err, bad + ":2: "));
    EXPECT_TRUE(contains(result.err, bad + ":3: "));
    EXPECT_EQ(run({"--check", scratch.write("empty.csv", "")}).status, 3);
    EXPECT_EQ(run({"--check", scratch.path("missing.csv")}).status, 1);
    EXPECT_EQ(run({"--check", scratch.path()}).status, 1);
    EXPECT_EQ(run({"--check", "/dev/zero"}).status, 3);
    EXPECT_EQ(run({"--check", "-"}, "spoon\n").status, 0);
}

TEST_F(Program, WhereTheWordsComeFrom) {
    EXPECT_TRUE(contains(run({"--list-info"}).out, "List:         built-in list"));
    const std::string personal = scratch.write("home/.config/hangman/words.csv", "spoon\n");
    EXPECT_TRUE(contains(run({"--list-info"}).out, "List:         " + personal + "\nWords:        1"));
    EXPECT_TRUE(contains(run({"--list-info", "--words", "-"}, "cup\nfork\n").out, "List:         standard input\nWords:        2"));
    const std::string own = scratch.write("own.csv", "cup\n");
    EXPECT_TRUE(contains(run({"--list-info", "--words", own}).out, "List:         " + own));
    EXPECT_TRUE(contains(run({"--list-info", "--words", "own.csv"}, "", "", scratch.path()).out, "own.csv\nWords:        1"));
}

TEST_F(Program, ListsWithoutAUsableWord) {
    const std::string list = scratch.write("words.csv", "Word,Hint\n1234,x\n");
    Result result = run({"--terminal", "--words", list});
    EXPECT_EQ(result.status, 3);
    EXPECT_TRUE(contains(result.err, "no usable word"));
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(run({"--terminal", "--min-length", "39"}).status, 3);
    result = run({"--terminal", "--words", scratch.path("missing.csv")});
    EXPECT_EQ(result.status, 1);
    EXPECT_TRUE(contains(result.err, "missing.csv: No such file or directory"));
}

TEST_F(Program, Categories) {
    Result result = run({"--terminal", "--category", "music"}, ":giveup\n");
    EXPECT_EQ(result.status, 0);
    EXPECT_TRUE(contains(result.out, "(16)"));
    result = run({"--terminal", "--category", "Cars"});
    EXPECT_EQ(result.status, 2);
    EXPECT_TRUE(contains(result.err, "\n  Animals\n"));
    EXPECT_TRUE(contains(result.err, "\n  Sport\n"));
}

TEST_F(Program, WrongUse) {
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{"--colour"}, {"words.csv"}, {"--errors", "0"}, {"--words"}}) {
        const Result result = run(arguments);
        EXPECT_EQ(result.status, 2);
        EXPECT_EQ(result.out, "");
        EXPECT_TRUE(contains(result.err, "hangman --help"));
    }
}

TEST_F(Program, WithoutADisplay) {
    const Result result = run({});
    EXPECT_EQ(result.status, 1);
    EXPECT_TRUE(contains(result.err, "hangman --terminal"));
}

TEST_F(Program, StrangeListsNeverKillTheProgram) {
    std::string bytes;
    for (int i = 0; i < 40000; ++i) {
        bytes += static_cast<char>((i * 7919 + i / 251) % 256);
    }
    const std::string list = scratch.write("bytes.csv", bytes);
    for (const char* option : {"--check", "--words"}) {
        const Result result = run({"--terminal", option, list}, "a\nb\nc\n");
        EXPECT_LT(result.status, 1000) << "killed by signal " << result.status - 1000;
    }
}
