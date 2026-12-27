#include "terminal.h"

#include "unicode.h"

#include <istream>
#include <ostream>
#include <streambuf>

namespace hangman {
namespace {

constexpr std::size_t kLongestLine = 64 * 1024;

enum class LineResult { Line, End, Endless };

// std::getline would collect a line without end until the memory is full.
LineResult readLine(std::istream& in, std::string& line) {
    line.clear();
    using Traits = std::istream::traits_type;
    while (true) {
        const auto next = in.rdbuf()->sbumpc();
        if (Traits::eq_int_type(next, Traits::eof())) {
            return line.empty() ? LineResult::End : LineResult::Line;
        }
        const char c = Traits::to_char_type(next);
        if (c == '\n') {
            return LineResult::Line;
        }
        if (line.size() == kLongestLine) {
            return LineResult::Endless;
        }
        line += c;
    }
}

std::string plural(std::uint64_t count, const std::string& what) {
    return std::to_string(count) + " " + what + (count == 1 ? "" : "s");
}

class TerminalGame {
public:
    TerminalGame(Session& session, std::ostream& out) : session_(session), out_(out) {}

    void introduce(const std::string& listName) {
        out_ << "Hangman. Words: " << printable(listName) << " (" << session_.entries().size() << ")\n"
             << "Type one letter or the whole word per line. Also: :hint, :giveup, :quit\n";
    }

    void announceRound() {
        out_ << "\nRound " << session_.roundNumber() << ", " << plural(count(session_.round().letterCount()), "letter")
             << "\n";
        showHint();
        showWord();
    }

    void showSummary() {
        const Statistics& today = session_.today();
        out_ << "\nRounds won: " << today.won << ", lost: " << today.lost << ", best series: " << today.bestSeries
             << ", points: " << today.points << "\n";
    }

    // Returns false when the player wants to stop.
    bool line(std::string text) {
        while (!text.empty() && (text.back() == '\r' || text.back() == ' ' || text.back() == '\t')) {
            text.pop_back();
        }
        text.erase(0, text.find_first_not_of(" \t"));
        if (text.empty()) {
            return true;
        }
        if (text.front() == ':') {
            return command(text);
        }
        const auto decoded = decodeUtf8(text);
        if (!decoded) {
            out_ << "This is not valid UTF-8.\n";
            return true;
        }
        guess(*decoded);
        finishRound();
        return true;
    }

private:
    static std::uint64_t count(int value) { return static_cast<std::uint64_t>(value); }

    bool command(const std::string& text) {
        if (text == ":quit") {
            return false;
        }
        if (text == ":giveup") {
            session_.giveUp();
        } else if (text == ":hint") {
            switch (session_.askForHint()) {
            case HintRequest::Shown:
                out_ << "The hint costs one error.\n";
                showHint();
                showWord();
                break;
            case HintRequest::NoneInList:
                out_ << "The list has no hint for this word.\n";
                break;
            case HintRequest::AlreadyVisible:
            case HintRequest::Ignored:
                showHint();
                break;
            }
        } else {
            out_ << "Unknown command \"" << printable(text) << "\". There are :hint, :giveup and :quit.\n";
        }
        finishRound();
        return true;
    }

    void guess(const std::u32string& typed) {
        const std::vector<Cell> cells = splitCells(typed);
        const std::string shown = "\"" + printable(encodeUtf8(typed)) + "\"";
        const bool isLetterGuess = cells.size() == 1;
        const Guess result = isLetterGuess ? session_.guessLetter(cells.front().letter) : session_.guessWord(typed);
        switch (result) {
        case Guess::Right:
            out_ << shown << (isLetterGuess ? " is in the word.\n" : " is the word.\n");
            break;
        case Guess::Wrong:
            out_ << shown << (isLetterGuess ? " is not in the word.\n" : " is not the word.\n");
            break;
        case Guess::Repeated:
            out_ << shown << " was already guessed.\n";
            break;
        case Guess::Ignored:
            out_ << shown << (isLetterGuess ? " is no letter.\n" : " has no letters.\n");
            break;
        }
        showWord();
    }

    void showHint() {
        const Round& round = session_.round();
        if (!round.hintVisible() && !round.hint().empty()) {
            out_ << "Hint:   hidden, :hint shows it and costs one error\n";
        } else {
            out_ << "Hint:   " << (round.hint().empty() ? "no hint" : round.hint()) << "\n";
        }
    }

    void showWord() {
        const Round& round = session_.round();
        out_ << "Word:  ";
        for (std::size_t i = 0; i < round.cells().size(); ++i) {
            out_ << ' ' << (round.isKnown(i) ? encodeUtf8(round.cells()[i].shown) : "_");
        }
        out_ << "\nErrors: " << round.errors() << " of " << round.maxErrors();
        if (!round.guessed().empty()) {
            out_ << ", letters:";
            for (char32_t key : round.guessed()) {
                std::string letter;
                appendUtf8(letter, key);
                out_ << ' ' << letter;
            }
        }
        out_ << "\n";
    }

    void finishRound() {
        const Round& round = session_.round();
        if (round.outcome() == Outcome::Running) {
            return;
        }
        if (round.outcome() == Outcome::Won) {
            out_ << "You win! The word is \"" << round.word() << "\": " << round.points() << " points.\n";
        } else {
            out_ << (round.gaveUp() ? "You gave up." : "You lose!") << " The word was \"" << round.word() << "\".\n";
        }
        session_.nextRound();
        announceRound();
    }

    Session& session_;
    std::ostream& out_;
};

} // namespace

TerminalEnd playInTerminal(Session& session, const std::string& listName, bool isInteractive, std::istream& in,
                           std::ostream& out) {
    TerminalGame game(session, out);
    game.introduce(listName);
    game.announceRound();
    std::string line;
    TerminalEnd end = TerminalEnd::Finished;
    while (true) {
        if (isInteractive) {
            out << "> ";
        }
        out.flush();
        if (!out) {
            return TerminalEnd::BadOutput;
        }
        const LineResult result = readLine(in, line);
        if (result == LineResult::Endless) {
            end = TerminalEnd::BadInput;
            break;
        }
        if (result == LineResult::End || !game.line(line)) {
            break;
        }
    }
    game.showSummary();
    out.flush();
    return out ? end : TerminalEnd::BadOutput;
}

} // namespace hangman
