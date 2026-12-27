#include "cli.hpp"

#include <gtest/gtest.h>

#include "scratch_file.hpp"

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <streambuf>

namespace {

struct Result {
    int status;
    std::string out;
    std::string err;
};

Result run(const std::vector<std::string>& arguments, const std::string& input = "", bool terminal = false) {
    std::istringstream in(input);
    std::ostringstream out;
    std::ostringstream err;
    const int status = run_program(arguments, in, out, err, terminal);
    return {status, out.str(), err.str()};
}

/// Input that seems to have no end. After `most` parts, far more than a test wants, it fails, so that a program that
/// never stops does not fill the memory.
class Endless : public std::streambuf {
public:
    Endless(std::string part, std::size_t most) : part_(std::move(part)), most_(most) {}
    std::size_t parts_read() const { return parts_; }

protected:
    int underflow() override {
        if (++parts_ > most_) throw std::runtime_error("read on and on");
        setg(part_.data(), part_.data(), part_.data() + part_.size());
        return traits_type::to_int_type(part_.front());
    }

private:
    std::string part_;
    std::size_t most_;
    std::size_t parts_ = 0;
};

/// Takes some characters and then nothing more, like a disk that becomes full.
struct Narrow : std::streambuf {
    int room = 100;
    int overflow(int c) override { return room-- > 0 ? traits_type::not_eof(c) : traits_type::eof(); }
};

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

} // namespace

TEST(Cli, HelpAndVersion) {
    for (const char* option : {"-h", "--help"}) {
        const Result result = run({option});
        EXPECT_EQ(result.status, success);
        EXPECT_TRUE(contains(result.out, "usage:"));
    }
    EXPECT_TRUE(contains(run({"convert", "--help"}).out, "usage:"));
    EXPECT_TRUE(contains(run({"--version"}).out, "regauto "));
    // Behind "--" it is an expression.
    EXPECT_TRUE(contains(run({"convert", "--to", "min", "--", "--help"}).out, "Minimal DFA of --help"));
}

TEST(Cli, WrongUsageHasStatusTwo) {
    const std::vector<std::vector<std::string>> cases = {
        {},
        {"draw", "p"},
        {"convert", "p", "q"},
        {"convert", "--to"},
        {"convert", "--to", "nothing", "p"},
        {"convert", "--format", "svg", "p"},
        {"convert", "--syntax", "perl", "p"},
        {"convert", "--complete=yes", "p"},
        {"convert", "--complete", "--to", "nfa", "p"},
        {"convert", "--format", "plain", "--to", "nfa", "p"},
        {"convert", "--format", "plain", "--to", "all", "p"},
        {"convert", "--trace", "p"},
        {"convert", "--max-states", "many", "p"},
        {"convert", "--max-states", "-1", "p"},
        {"convert", "--max-states", "0", "p"},
        {"convert", "--max-states", "", "p"},
        {"convert", "--max-states", "99999999999999999999999999", "p"},
        {"convert", "--alphabet", "", "p"},
        {"convert", "--alphabet", "z-a", "p"},
        {"convert", "-x", "p"},
        {"match", "--format", "dot", "p", "p"},
        {"match", "--words", "file", "p", "p"},
        {"compare", "p", "q", "r"},
    };
    for (const auto& arguments : cases) {
        const Result result = run(arguments);
        EXPECT_EQ(result.status, wrong_input) << (arguments.empty() ? "" : arguments.back());
        EXPECT_TRUE(result.out.empty());
        EXPECT_FALSE(result.err.empty());
    }
}

TEST(Cli, MalformedExpressionIsShownWithAMarker) {
    const Result result = run({"convert", "p|*q"});
    EXPECT_EQ(result.status, wrong_input);
    EXPECT_TRUE(result.out.empty());
    EXPECT_EQ(result.err, "regauto: nothing to repeat at character 3\n  p|*q\n    ^\nhint: write \\* for the sign itself\n");
    EXPECT_TRUE(contains(run({"compare", "p", "q)"}).err, "second expression: "));
}

TEST(Cli, ConvertShowsWhatWasAskedFor) {
    const std::string all = run({"convert", "p(qp)*"}).out;
    for (const char* title : {"Epsilon-NFA of", "\nNFA of", "\nDFA of", "\nMinimal DFA of"})
        EXPECT_TRUE(contains(all, title)) << title;
    const std::string one = run({"convert", "-t", "dfa", "p(qp)*"}).out;
    EXPECT_EQ(one.find("DFA of p(qp)*"), 0u);
    EXPECT_FALSE(contains(one, "Minimal"));
    EXPECT_TRUE(contains(run({"convert", "--to=min", "--format=dot", "p"}).out, "digraph minimal_DFA {"));
    EXPECT_EQ(run({"convert", "--format", "plain", "xy*|z"}).out,
              "3\n1 2 3 \n3\nx y z \n1\n2\n2 3 \n3\n1 x 2\n1 z 3\n2 y 2\n");
    const std::string array = run({"convert", "--format", "json", "p"}).out;
    EXPECT_EQ(array.front(), '[');
    EXPECT_EQ(array.substr(array.size() - 2), "]\n");
    EXPECT_TRUE(contains(run({"convert", "-t", "min", "--complete", "-a", "pq", "p"}).out, "3 states"));
}

TEST(Cli, ExpressionCanComeFromTheInput) {
    for (const char* input : {"p q\n", "p q\r\n", "p q", "p q\nanother line\n"})
        for (const std::vector<std::string>& arguments :
             {std::vector<std::string>{"convert", "-t", "min"}, std::vector<std::string>{"convert", "-t", "min", "-"}}) {
            const Result result = run(arguments, input);
            EXPECT_EQ(result.status, success);
            EXPECT_EQ(result.out.find("Minimal DFA of p q\n"), 0u) << result.out;
            EXPECT_TRUE(result.err.empty());
        }
    EXPECT_EQ(run({"convert"}, "").status, wrong_input);
    const Result empty_line = run({"convert"}, "\n");
    EXPECT_EQ(empty_line.status, wrong_input);
    EXPECT_TRUE(contains(empty_line.err, "the expression is empty"));
}

TEST(Cli, InputThatCannotBeReadHasStatusThree) {
    // A stream whose source reports an error, unlike one that ends.
    struct Broken : std::streambuf {
        int underflow() override { throw std::runtime_error("no such device"); }
    };
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{"convert"}, std::vector<std::string>{"match", "p"}}) {
        Broken source;
        std::istream in(&source);
        std::ostringstream out;
        std::ostringstream err;
        EXPECT_EQ(run_program(arguments, in, out, err, false), not_possible);
        EXPECT_EQ(err.str(), "regauto: cannot read standard input\n");
    }
}

TEST(Cli, PromptAppearsOnATerminalOnly) {
    const Result result = run({"convert", "-t", "min"}, "p\n", true);
    EXPECT_EQ(result.err, "expression: ");
    EXPECT_FALSE(contains(result.out, "expression: "));
}

TEST(Cli, Match) {
    Result result = run({"match", "(pq)*", "", "pq"});
    EXPECT_EQ(result.status, success);
    EXPECT_EQ(result.out, "accepted  ε\naccepted  \"pq\"\n");

    result = run({"match", "-a", "pq", "(pq)*", "pq", "pp", "p", "px"});
    EXPECT_EQ(result.status, negative);
    EXPECT_EQ(result.out, "accepted  \"pq\"\n"
                          "rejected  \"pp\"  stuck at symbol 2, \"p\": no transition from state 1\n"
                          "rejected  \"p\"  ends in state 1, not accepting\n"
                          "rejected  \"px\"  symbol 2, \"x\", is not in the alphabet\n");
}

TEST(Cli, MatchGivesTheSameAnswerWithEveryAutomaton) {
    for (const char* kind : {"enfa", "nfa", "dfa", "min"}) {
        EXPECT_EQ(run({"match", "--use", kind, "(p|q)*pq?", "qqp", "pq"}).status, success) << kind;
        EXPECT_EQ(run({"match", "--use", kind, "(p|q)*pq?", "qq"}).status, negative) << kind;
    }
}

TEST(Cli, WordsComeFromTheInputLineByLine) {
    const Result result = run({"match", "p*"}, "p\n\npp\r\nq");
    EXPECT_EQ(result.status, negative);
    EXPECT_EQ(result.out, "accepted  \"p\"\naccepted  ε\naccepted  \"pp\"\n"
                          "rejected  \"q\"  stuck at symbol 1, \"q\": no transition from state 0\n");
    EXPECT_EQ(run({"match", "p*"}, "").status, wrong_input);
    // The expression first, then the words.
    EXPECT_EQ(run({"match"}, "p*\npp\n").out, "accepted  \"pp\"\n");
    EXPECT_EQ(run({"match", "p*", "\xFF"}).status, wrong_input);
}

TEST(Cli, WordsFromAFile) {
    const ScratchFile file;
    std::ofstream(file.name(), std::ios::binary) << "p\r\n\r\n";
    EXPECT_EQ(run({"match", "--words", file.name(), "p*"}).out, "accepted  \"p\"\naccepted  ε\n");
    // The file may be replaced by the answers.
    EXPECT_EQ(run({"match", "--words", file.name(), "--output", file.name(), "p*"}).status, success);
    std::ifstream answers(file.name());
    std::string line;
    std::getline(answers, line);
    EXPECT_EQ(line, "accepted  \"p\"");
    EXPECT_EQ(run({"match", "--words", file.name() + "_does_not_exist", "p*"}).status, not_possible);
}

TEST(Cli, EveryAnswerIsThereBeforeTheNextWordIsRead) {
    // Hands out one line at a time and notes what the program has written by then.
    struct Dialogue : std::streambuf {
        std::ostringstream out;
        std::vector<std::string> lines{"p*\n", "p\n", "q\n"};
        std::vector<std::string> written;
        std::size_t next = 0;
        int underflow() override {
            written.push_back(out.str());
            if (next == lines.size()) return traits_type::eof();
            std::string& line = lines[next++];
            setg(line.data(), line.data(), line.data() + line.size());
            return traits_type::to_int_type(line.front());
        }
    } dialogue;
    std::istream in(&dialogue);
    std::ostringstream err;
    EXPECT_EQ(run_program({"match"}, in, dialogue.out, err, false), negative);
    ASSERT_GE(dialogue.written.size(), 4u);
    EXPECT_EQ(dialogue.written[1], "");
    EXPECT_EQ(dialogue.written[2], "accepted  \"p\"\n");
    EXPECT_TRUE(contains(dialogue.written[3], "rejected  \"q\""));
}

TEST(Cli, MatchStopsWhenNobodyReadsTheAnswers) {
    Narrow narrow;
    Endless words("p\n", 100000);
    std::istream in(&words);
    std::ostream out(&narrow);
    std::ostringstream err;
    EXPECT_EQ(run_program({"match", "p*"}, in, out, err, false), not_possible);
    EXPECT_EQ(err.str(), "regauto: cannot write to standard output\n");
    EXPECT_LT(words.parts_read(), 20u);
}

TEST(Cli, AnAnswerIsKeptWhenALaterWordIsWrong) {
    const Result result = run({"match", "p*"}, "p\n\xFF\npp\n");
    EXPECT_EQ(result.status, wrong_input);
    EXPECT_EQ(result.out, "accepted  \"p\"\n");
    EXPECT_TRUE(contains(result.err, "word 2: invalid UTF-8"));
}

TEST(Cli, ALineWithoutEndIsRefused) {
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{"convert"}, std::vector<std::string>{"match", "p*"}}) {
        Endless source(std::string(1 << 16, 'p'), 1000);
        std::istream in(&source);
        std::ostringstream out;
        std::ostringstream err;
        EXPECT_EQ(run_program(arguments, in, out, err, false), not_possible);
        EXPECT_EQ(err.str(), "regauto: a line of the input is longer than 16 MiB\n"
                             "hint: the limit can be raised with --max-line\n");
        EXPECT_LT(source.parts_read(), 300u);
    }
    // Exactly at the limit, and around the size of the parts in which lines are read.
    const std::string word(std::size_t{1} << 20, 'p');
    EXPECT_EQ(run({"match", "--max-line", "1", "p*"}, word + "\n").status, success);
    EXPECT_EQ(run({"match", "--max-line", "1", "p*"}, word + "p\n").status, not_possible);
    EXPECT_EQ(run({"match", "--max-line", "2", "p*"}, word + "p\n").status, success);
    for (std::size_t size = 4090; size < 4100; ++size)
        for (const char* end : {"\n", "\r\n", ""}) {
            const Result result = run({"match", "p{" + std::to_string(size) + "}q?"}, std::string(size, 'p') + end + "\n");
            EXPECT_EQ(result.out.find("accepted  \"p"), 0u) << size;
            EXPECT_EQ(contains(result.out, "rejected  ε"), *end != '\0') << size;
        }
    // A zero byte is a symbol like any other.
    EXPECT_EQ(run({"match", "p\\x00q"}, std::string("p\0q\n", 4)).status, success);
}

TEST(Cli, MessagesDoNotRepeatCommandsForTheTerminal) {
    const std::string clear = "\x1B[2J\xFF";
    const std::vector<std::vector<std::string>> cases = {
        {clear},
        {"convert", "--" + clear},
        {"convert", "--to", clear, "p"},
        {"convert", "--format", clear, "p"},
        {"convert", "--syntax", clear, "p"},
        {"convert", "--max-states", clear, "p"},
        {"convert", "--alphabet", clear, "p"},
        {"convert", clear},
        {"match", "p", clear},
        {"match", "--words", "no/" + clear, "p"},
        {"convert", "--output", "no/" + clear, "p"},
    };
    for (const auto& arguments : cases) {
        const Result result = run(arguments);
        EXPECT_GE(result.status, wrong_input);
        EXPECT_TRUE(contains(result.err, "\\x1B[2J")) << result.err;
        EXPECT_EQ(result.err.find('\x1B'), std::string::npos);
        EXPECT_EQ(result.err.find('\xFF'), std::string::npos);
    }
    EXPECT_TRUE(contains(run({"convert", "--to", "grün rot", "p"}).err, "\"grün rot\""));
}

TEST(Cli, TraceShowsEveryStep) {
    EXPECT_EQ(run({"match", "--trace", "--use", "nfa", "pq*", "pqp"}).out,
              "rejected  \"pqp\"  stuck at symbol 3, \"p\": no transition from state 2\n"
              "  start {0}\n"
              "  \"p\" -> {1}\n"
              "  \"q\" -> {2}\n");
}

TEST(Cli, Compare) {
    EXPECT_EQ(run({"compare", "(p|q)*", "(p*q*)*"}).out, "equivalent\n");
    const Result result = run({"compare", "(pp)*|(ppp)*", "()|pp+"});
    EXPECT_EQ(result.status, negative);
    EXPECT_EQ(result.out, "not equivalent: \"ppppp\" is accepted only by the second expression\n");
    EXPECT_EQ(run({"compare"}, "p*\np+\n").out, "not equivalent: ε is accepted only by the first expression\n");
    EXPECT_EQ(run({"compare", "p*"}, "p*\n").out, "equivalent\n");
    EXPECT_EQ(run({"compare", "p*"}, "").status, wrong_input);
}

TEST(Cli, TextbookNotation) {
    EXPECT_EQ(run({"match", "-s", "textbook", "a.b+$", "ab", ""}).status, success);
    EXPECT_EQ(run({"convert", "-s", "textbook", "a."}).status, wrong_input);
}

TEST(Cli, LimitsHaveStatusThreeAndNameTheOption) {
    const struct {
        std::vector<std::string> arguments;
        const char* option;
    } cases[] = {
        {{"convert", "(p|q)*p(p|q){20}"}, "--max-states"},
        {{"convert", "p{10001}"}, "--max-repeat"},
        {{"convert", "((p{1000}){1000}){1000}"}, "--max-size"},
        {{"convert", "--max-transitions", "5", "pqpqpq"}, "--max-transitions"},
    };
    for (const auto& item : cases) {
        const Result result = run(item.arguments);
        EXPECT_EQ(result.status, not_possible);
        EXPECT_TRUE(result.out.empty()); // although the first automata could be built
        EXPECT_TRUE(contains(result.err, item.option)) << result.err;
    }
    EXPECT_EQ(run({"convert", "--max-repeat", "10001", "-t", "min", "p{10001}"}).status, success);
}

TEST(Cli, OutputFile) {
    const ScratchFile scratch;
    const std::string& name = scratch.name();
    const Result result = run({"convert", "-o", name, "-t", "min", "p"});
    EXPECT_EQ(result.status, success);
    EXPECT_TRUE(result.out.empty());
    std::ifstream file(name);
    std::string line;
    std::getline(file, line);
    EXPECT_EQ(line, "Minimal DFA of p");
    file.close();
    // A failed run leaves the file alone.
    EXPECT_EQ(run({"convert", "-o", name, "("}).status, wrong_input);
    file.open(name);
    std::getline(file, line);
    EXPECT_EQ(line, "Minimal DFA of p");
    EXPECT_EQ(run({"match", "-o", name, "p", "p", "\xFF"}).status, wrong_input);
    file.seekg(0);
    std::getline(file, line);
    EXPECT_EQ(line, "Minimal DFA of p");
    EXPECT_EQ(run({"convert", "-o", name + "/no/such/directory", "p"}).status, not_possible);
}

TEST(Cli, WriteErrorsAreNoticed) {
    std::istringstream in;
    std::ostringstream out;
    std::ostringstream err;
    out.setstate(std::ios::badbit);
    EXPECT_EQ(run_program({"convert", "p"}, in, out, err, false), not_possible);
    EXPECT_EQ(run_program({"--help"}, in, out, err, false), not_possible);
    // Also in the middle of a result.
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{"convert", "pqr"}, std::vector<std::string>{"match", "p", std::string(200, 'q')},
          std::vector<std::string>{"--help"}}) {
        Narrow narrow;
        std::ostream device(&narrow);
        EXPECT_EQ(run_program(arguments, in, device, err, false), not_possible) << arguments.front();
    }
}
