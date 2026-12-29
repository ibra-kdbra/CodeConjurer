#include "chess3d/rules/pgn.hpp"

#include <algorithm>
#include <cstdlib>

namespace chess {

namespace {

constexpr std::size_t lineWidth = 80;

bool isSpace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }
bool isDigit(int c) { return c >= '0' && c <= '9'; }
bool isLetter(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool isSymbol(int c) { return isDigit(c) || isLetter(c) || c == '_' || c == '+' || c == '#' || c == '=' || c == ':' || c == '-' || c == '/'; }

bool resultOf(std::string_view text, Result& result) {
    for (Result r : {Result::Open, Result::WhiteWins, Result::BlackWins, Result::Draw}) {
        if (text == resultText(r)) {
            result = r;
            return true;
        }
    }
    return false;
}

/// "!" and "?" after a move have numbers of their own.
int glyphOf(std::string_view marks) {
    static constexpr std::string_view known[] = {"!", "?", "!!", "??", "!?", "?!"};
    for (int i = 0; i < 6; ++i)
        if (marks == known[i]) return i + 1;
    return 0;
}

std::string describeCharacter(int c) {
    if (c > 32 && c < 127) return std::string("'") + static_cast<char>(c) + "'";
    static constexpr char digits[] = "0123456789abcdef";
    return std::string("0x") + digits[(c >> 4) & 15] + digits[c & 15];
}

/// Collects words into lines of limited length.
class LineWriter {
public:
    void word(std::string_view text) {
        while (!text.empty()) {
            if (!line_.empty() && line_.size() + 1 + text.size() > lineWidth) endLine();
            const std::size_t length = fitting(text, lineWidth);
            if (!line_.empty()) line_ += ' ';
            line_ += text.substr(0, length);
            text.remove_prefix(length);
        }
    }

    void comment(std::string_view text) {
        // A closing brace would end the comment; the other form of comment goes to the end of the line.
        const bool toLineEnd = text.find('}') != std::string_view::npos;
        std::vector<std::string_view> words;
        std::size_t i = 0;
        while (i < text.size()) {
            while (i < text.size() && isSpace(text[i])) ++i;
            const std::size_t start = i;
            while (i < text.size() && !isSpace(text[i])) ++i;
            if (i > start) words.push_back(text.substr(start, i - start));
        }
        if (words.empty()) return;
        if (toLineEnd) {
            endLine();
            line_ = ";";
            for (std::string_view w : words) {
                while (line_.size() > 1 && line_.size() + 1 + w.size() > lineWidth) {
                    endLine();
                    line_ = ";";
                }
                while (w.size() > lineWidth - 2) {
                    const std::size_t length = fitting(w, lineWidth - 2);
                    line_ = "; " + std::string(w.substr(0, length));
                    w.remove_prefix(length);
                    endLine();
                    line_ = ";";
                }
                line_ += ' ';
                line_ += w;
            }
            endLine();
            return;
        }
        for (std::size_t n = 0; n < words.size(); ++n) {
            std::string w{words[n]};
            if (n == 0) w.insert(w.begin(), '{');
            if (n + 1 == words.size()) w += '}';
            word(w);
        }
    }

    void endLine() {
        if (!line_.empty()) text_ += line_ + '\n';
        line_.clear();
    }

    std::string take() {
        endLine();
        return std::move(text_);
    }

private:
    /// How much of a word goes into one line. A word that is too long for any line is broken, but not inside a character.
    static std::size_t fitting(std::string_view text, std::size_t most) {
        std::size_t length = std::min(text.size(), most);
        while (length < text.size() && length > 1 && (static_cast<unsigned char>(text[length]) & 0xc0) == 0x80) --length;
        return length;
    }

    std::string line_;
    std::string text_;
};

std::string tagLine(std::string_view name, std::string_view value) {
    std::string line = "[" + std::string(name) + " \"";
    for (char c : value) {
        if (c == '"' || c == '\\') line += '\\';
        line += static_cast<unsigned char>(c) < 32 ? ' ' : c;
    }
    return line + "\"]\n";
}

}  // namespace

std::string PgnError::text() const {
    std::string where = "game " + std::to_string(game);
    if (ply > 0) where += ", move " + std::to_string(moveNumber) + (side == Color::White ? " (White)" : " (Black)");
    return where + ", line " + std::to_string(line) + ": " + message;
}

PgnReader::PgnReader(std::istream& input, bool keepNotes) : input_(input), buffer_(1 << 16), keepNotes_(keepNotes) {
    // A byte order mark in front of the first game means nothing.
    if (peek() == 0xef) {
        const std::size_t start = position_;
        if (filled_ >= 3 && static_cast<unsigned char>(buffer_[1]) == 0xbb && static_cast<unsigned char>(buffer_[2]) == 0xbf)
            position_ = start + 3;
    }
}

int PgnReader::peek() {
    if (position_ == filled_) {
        if (!input_.good()) return endOfFile;
        input_.read(buffer_.data(), static_cast<std::streamsize>(buffer_.size()));
        filled_ = static_cast<std::size_t>(input_.gcount());
        position_ = 0;
        if (filled_ == 0) return endOfFile;
    }
    return static_cast<unsigned char>(buffer_[position_]);
}

int PgnReader::get() {
    const int c = peek();
    if (c == endOfFile) return c;
    ++position_;
    lineStart_ = c == '\n';
    if (c == '\n') ++line_;
    return c;
}

void PgnReader::skipLine() {
    for (int c = get(); c != '\n' && c != endOfFile;) c = get();
}

PgnReader::Status PgnReader::fail(std::string message) {
    error_.game = games_ + 1;
    if (error_.line == 0) error_.line = line_;
    error_.message = std::move(message);
    return Status::Error;
}

/// Reads [Name "value"]; the bracket is the next character.
bool PgnReader::readTag(Game::Tags& tags) {
    const auto damaged = [this](const char* what) {
        fail(std::string("damaged tag: ") + what);
        return false;
    };
    const auto skipSpaces = [this] {
        while (isSpace(peek()) && peek() != '\n') get();
    };
    get();
    skipSpaces();
    std::string name;
    while (isLetter(peek()) || isDigit(peek()) || peek() == '_') {
        name += static_cast<char>(get());
        if (name.size() > 255) return damaged("the name is too long");
    }
    if (name.empty()) return damaged("the name is missing");
    skipSpaces();
    if (peek() != '"') return damaged("the value must begin with a quotation mark");
    get();
    std::string value;
    for (;;) {
        int c = peek();
        if (c == endOfFile || c == '\n') return damaged("the closing quotation mark is missing");
        get();
        if (c == '"') break;
        if (c == '\\' && (peek() == '"' || peek() == '\\')) c = get();
        if (c != '\r') value += static_cast<char>(c);
    }
    skipSpaces();
    if (peek() != ']') return damaged("the closing bracket is missing");
    get();
    if (tags.size() >= maximumTags) return damaged("a game has more than 1000 tags");
    const auto known = std::find_if(tags.begin(), tags.end(), [&](const auto& tag) { return tag.first == name; });
    if (known != tags.end())
        known->second = std::move(value);
    else
        tags.emplace_back(std::move(name), std::move(value));
    return true;
}

/// Reads {...} or ;... and adds the text to what is already there.
bool PgnReader::readComment(std::string& comment) {
    const int startLine = line_;
    const int close = get() == '{' ? '}' : '\n';
    bool space = !comment.empty();
    for (;;) {
        const int c = get();
        if (c == close || (c == endOfFile && close == '\n')) return true;
        if (c == endOfFile) {
            error_.line = startLine;
            fail("the comment that begins here is not closed");
            return false;
        }
        if (!keepNotes_) continue;
        if (isSpace(c) || c < 32) {
            space = !comment.empty();
            continue;
        }
        if (space) comment += ' ';
        space = false;
        comment += static_cast<char>(c);
    }
}

bool PgnReader::skipSideLine() {
    const int startLine = line_;
    std::uint64_t depth = 0;
    std::string nothing;
    const bool keep = keepNotes_;
    keepNotes_ = false;
    do {
        const int c = peek();
        if (c == endOfFile) {
            error_.line = startLine;
            fail("the side line that begins here is not closed");
            return false;
        }
        if (c == '{' || c == ';') {
            if (!readComment(nothing)) return false;
            continue;
        }
        if (c == '%' && lineStart_) {
            skipLine();
            continue;
        }
        get();
        if (c == '(') ++depth;
        if (c == ')') --depth;
    } while (depth > 0);
    keepNotes_ = keep;
    return true;
}

std::string PgnReader::readSymbol() {
    std::string symbol;
    while (isSymbol(peek())) {
        const char c = static_cast<char>(get());
        if (symbol.size() < 40) symbol += c;
    }
    return symbol;
}

PgnReader::Status PgnReader::next(Game& game) {
    Game::Tags tags;
    bool begun = false;  // the moves have begun, no more tags belong to this game
    bool anything = false;
    std::string comment;

    const auto begin = [&]() -> bool {
        if (begun) return true;
        begun = anything = true;
        Position start;
        for (const auto& [name, value] : tags) {
            if (name != "FEN") continue;
            std::string reason;
            const auto position = Position::fromFen(value, reason);
            if (!position) {
                fail("the FEN tag is wrong: " + reason);
                return false;
            }
            start = *position;
        }
        game = Game{start};
        game.openingComment = std::move(comment);
        comment.clear();
        return true;
    };
    const auto addComment = [&] {
        if (!begun || comment.empty()) return;
        std::string& place = game.plyCount() ? game.lastPly()->comment : game.openingComment;
        if (!place.empty()) place += ' ';
        place += comment;
        comment.clear();
    };
    const auto finish = [&](Result result, bool stated) {
        ++games_;
        for (auto& [name, value] : tags) {
            if (name == "Result" && !stated) resultOf(value, result);
            if (name != "Result" && name != "FEN" && name != "SetUp") game.tags.emplace_back(std::move(name), std::move(value));
        }
        game.setRecordedResult(result);
        return Status::Game;
    };

    for (;;) {
        const int c = peek();
        if (c == endOfFile) {
            if (input_.bad()) return fail("the file cannot be read");
            if (!anything) return Status::End;
            if (!begin()) return Status::Error;
            return finish(Result::Open, false);
        }
        if (isSpace(c)) {
            get();
            continue;
        }
        if (c == '%' && lineStart_) {
            skipLine();
            continue;
        }
        if (c == '[') {
            if (begun) return finish(Result::Open, false);
            // A comment before the first tag of a game belongs to the file or to the game before.
            if (!anything) comment.clear();
            anything = true;
            if (!readTag(tags)) return Status::Error;
            continue;
        }
        // Notes alone do not make a game: many programs write something behind the result.
        if (c == '{' || c == ';') {
            if (!readComment(comment)) return Status::Error;
            addComment();
            continue;
        }
        if (c == '(') {
            if (!skipSideLine()) return Status::Error;
            continue;
        }
        if (c == '$' || c == '!' || c == '?') {
            int glyph = 0;
            if (c == '$') {
                get();
                if (!isDigit(peek())) return fail("a number is missing after $");
                while (isDigit(peek())) glyph = std::min(1000, glyph * 10 + (get() - '0'));
            } else {
                std::string marks;
                while (peek() == '!' || peek() == '?') {
                    const char mark = static_cast<char>(get());
                    if (marks.size() < 3) marks += mark;
                }
                glyph = glyphOf(marks);
            }
            if (keepNotes_ && glyph > 0 && glyph <= 255 && begun && game.lastPly()) game.lastPly()->glyphs.push_back(glyph);
            continue;
        }
        if (!begin()) return Status::Error;
        if (c == '.') {
            get();
            continue;
        }
        if (c == '*') {
            get();
            return finish(Result::Open, true);
        }
        if (!isSymbol(c)) return fail("unexpected character " + describeCharacter(c));

        const int symbolLine = line_;
        std::string symbol = readSymbol();
        if (std::all_of(symbol.begin(), symbol.end(), [](char d) { return isDigit(d); })) continue;  // a move number
        Result result = Result::Open;
        if (resultOf(symbol, result)) return finish(result, true);
        // "exd6 e.p.", also written "exd6e.p." or "exd6 ep". The position itself says whether a capture is en passant.
        if (symbol == "ep") continue;
        if (symbol.back() == 'e' && peek() == '.') {
            while (isLetter(peek()) || peek() == '.' || peek() == '+' || peek() == '#') get();
            symbol.pop_back();
            if (symbol.empty()) continue;
        }
        error_.line = symbolLine;
        error_.ply = game.plyCount() + 1;
        error_.side = game.position().turn();
        error_.moveNumber = game.start().moveNumber() + (game.plyCount() + index(game.start().turn())) / 2;
        std::string reason;
        const Move move = parseMove(game.position(), symbol, reason);
        if (!move) return fail(symbol + ": " + reason);
        if (!game.replay(move)) return fail("the game is longer than " + std::to_string(Game::maximumPlies) + " half-moves");
        error_ = PgnError{};
    }
}

std::string writePgn(const Game& game) {
    std::string text;
    const auto standard = [&](const char* name, const char* fallback) {
        const std::string value = game.tag(name);
        text += tagLine(name, value.empty() ? fallback : value);
    };
    standard("Event", "?");
    standard("Site", "?");
    standard("Date", "????.??.??");
    standard("Round", "?");
    standard("White", "?");
    standard("Black", "?");
    text += tagLine("Result", resultText(game.result()));
    if (!(game.start() == Position{})) {
        text += tagLine("SetUp", "1");
        text += tagLine("FEN", game.start().fen());
    }
    for (const auto& [name, value] : game.tags) {
        static constexpr std::string_view written[] = {"Event", "Site", "Date", "Round", "White", "Black", "Result", "SetUp", "FEN"};
        if (std::find(std::begin(written), std::end(written), name) == std::end(written)) text += tagLine(name, value);
    }
    text += '\n';

    LineWriter lines;
    lines.comment(game.openingComment);
    bool needsNumber = true;
    int number = game.start().moveNumber();
    Color side = game.start().turn();
    for (const Ply& ply : game.plies()) {
        if (side == Color::White)
            lines.word(std::to_string(number) + ".");
        else if (needsNumber)
            lines.word(std::to_string(number) + "...");
        lines.word(ply.san);
        for (int glyph : ply.glyphs) lines.word("$" + std::to_string(glyph));
        lines.comment(ply.comment);
        needsNumber = !ply.comment.empty();
        if (side == Color::Black) ++number;
        side = opposite(side);
    }
    lines.word(resultText(game.result()));
    return text + lines.take() + '\n';
}

}  // namespace chess
