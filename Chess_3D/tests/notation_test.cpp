#include <sstream>

#include "chess3d/rules/pgn.hpp"
#include "helpers.hpp"

using namespace chess;

namespace {

std::string refusal(const std::string& fen) {
    std::string error;
    return Position::fromFen(fen, error) ? "accepted" : error;
}

bool mentions(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

/// Reads all games of a text; the result is the message of the first error or "ok N".
std::string readAll(const std::string& text, std::vector<Game>* games = nullptr) {
    std::istringstream stream(text);
    PgnReader reader(stream);
    for (;;) {
        Game game;
        const auto status = reader.next(game);
        if (status == PgnReader::Status::Error) return reader.error().text();
        if (status == PgnReader::Status::End) return "ok " + std::to_string(reader.games());
        if (games) games->push_back(game);
    }
}

}  // namespace

TEST(fen, refusals) {
    const std::string end = " w - - 0 1";
    const struct {
        const char* fen;
        const char* reason;
    } rows[] = {
        {"", "fields"},
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR", "fields"},
        {"4k3/8/8/8/8/8/8/4K3 w - - 0", "fields"},
        {"4k3/8/8/8/8/8/8/4K3 w - - 0 1 x", "fields"},
        {"4k2/8/8/8/8/8/8/4K3 w - - 0 1", "rank 8 has 7"},
        {"4k4/8/8/8/8/8/8/4K3 w - - 0 1", "rank 8 has more than 8"},
        {"4k3/8/8/8/8/8/8/4K4 w - - 0 1", "rank 1 has more than 8"},
        {"4k3/8/8/8/8/8/8/4K2 w - - 0 1", "rank 1 has 7"},
        {"4k3/8/8/8/8/8/4K3 w - - 0 1", "ranks"},
        {"4k3/8/8/8/8/8/8/8/4K3 w - - 0 1", "more than 8 ranks"},
        {"4k3/8/8/8/8/8/8/4K3/ w - - 0 1", "more than 8 ranks"},
        {"4x3/8/8/8/8/8/8/4K3 w - - 0 1", "unknown piece 'x'"},
        {"4k3/9/8/8/8/8/8/4K3 w - - 0 1", "unknown piece '9'"},
        {"4k3/44/8/8/8/8/8/4K3 w - - 0 1", "two digits"},
        {"8/8/8/8/8/8/8/4K3 w - - 0 1", "Black has 0 kings"},
        {"4k3/8/8/8/8/8/8/3KK3 w - - 0 1", "White has 2 kings"},
        {"4k2P/8/8/8/8/8/8/4K3 w - - 0 1", "pawn"},
        {"4k3/8/8/8/8/8/8/4K2p w - - 0 1", "pawn"},
        {"4k3/8/8/8/8/8/8/4K3 x - - 0 1", "side to move"},
        {"4k3/4R3/8/8/8/8/8/4K3 w - - 0 1", "Black is in check"},
        {"4k3/8/8/8/8/8/8/3qK3 b - - 0 1", "White is in check"},
        {"4k3/8/8/8/8/8/8/4K3 w K - 0 1", "castling right 'K'"},
        {"4k3/8/8/8/8/8/8/3K3R w K - 0 1", "castling right 'K'"},
        {"r3k3/8/8/8/8/8/8/4K3 w k - 0 1", "castling right 'k'"},
        {"4k3/8/8/8/8/8/8/4K2R w KK - 0 1", "twice"},
        {"4k3/8/8/8/8/8/8/4K2R w X - 0 1", "unknown castling right"},
        {"4k3/8/8/8/8/8/8/4K3 w - e9 0 1", "en passant"},
        {"4k3/8/8/8/8/8/8/4K3 w - ee 0 1", "en passant"},
        {"4k3/8/8/3pP3/8/8/8/4K3 w - d3 0 1", "wrong rank"},
        {"4k3/8/8/4P3/8/8/8/4K3 w - d6 0 1", "no pawn"},
        {"4k3/8/3n4/3pP3/8/8/8/4K3 w - d6 0 1", "not empty"},
        {"4k3/3n4/8/3pP3/8/8/8/4K3 w - d6 0 1", "not empty"},
        {"4k3/8/8/8/8/8/8/4K3 w - - x 1", "half-move counter"},
        {"4k3/8/8/8/8/8/8/4K3 w - - -1 1", "half-move counter"},
        {"4k3/8/8/8/8/8/8/4K3 w - - 0 -1", "move number"},
        {"4k3/8/8/8/8/8/8/4K3 w - - 10001 1", "half-move counter"},
        {"4k3/8/8/8/8/8/8/4K3 w - - 0 99999999999999999999999", "move number"},
    };
    for (const auto& row : rows) {
        const std::string reason = refusal(row.fen);
        if (!mentions(reason, row.reason)) check::report(__FILE__, __LINE__, std::string(row.fen) + ": " + reason);
    }
    CHECK(mentions(refusal(std::string(201, 'k')), "200"));
}

TEST(fen, forms) {
    CHECK_EQUAL(Position().fen(), "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    CHECK_EQUAL(fromFen("  4k3/8/8/8/8/8/8/R3K2R   b   QK   -  ").fen(), "4k3/8/8/8/8/8/8/R3K2R b KQ - 0 1");
    CHECK_EQUAL(fromFen("4k3/8/8/8/8/8/8/4K3 w - - 10000 10000").fen(), "4k3/8/8/8/8/8/8/4K3 w - - 10000 10000");
    // Nobody can capture there: accepted, but not written.
    CHECK_EQUAL(fromFen("rnbqkbnr/pppp1ppp/8/4p3/8/8/PPPPPPPP/RNBQKBNR w KQkq e6 0 2").fen(), "rnbqkbnr/pppp1ppp/8/4p3/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 2");
    CHECK_EQUAL(fromFen("4k3/8/8/K2pP2r/8/8/8/8 w - d6 0 1").fen(), "4k3/8/8/K2pP2r/8/8/8/8 w - - 0 1");
    CHECK_EQUAL(fromFen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1").fen(), "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
}

TEST(fen, random_input_never_crashes) {
    Dice dice(3);
    const std::string signs = "rnbqkpRNBQKP12345678/ wb-KQkqabcdefgh0 ";
    const std::string good = "r3k2r/1ppq1ppp/p1n1bn2/3pp3/1b1PP3/P1N1BN2/1PPQ1PPP/R3K2R w KQkq - 2 9";
    for (int i = 0; i < 20000; ++i) {
        std::string text = good;
        for (int n = 1 + dice.below(4); n > 0; --n) text[static_cast<std::size_t>(dice.below(static_cast<int>(text.size())))] = signs[static_cast<std::size_t>(dice.below(static_cast<int>(signs.size())))];
        std::string error;
        const auto position = Position::fromFen(text, error);
        CHECK(position || !error.empty());
        if (position) CHECK(fromFen(position->fen()) == *position);
    }
}

TEST(san, distinction) {
    const Position p = fromFen("3r2k1/5ppp/8/8/3N4/1N3N2/5PPP/R4RK1 w - - 0 1");
    CHECK_EQUAL(toSan(p, moveOf(p, "b3d2")), "Nbd2");
    CHECK_EQUAL(toSan(p, moveOf(p, "f3d2")), "Nfd2");
    CHECK_EQUAL(toSan(p, moveOf(p, "f3e5")), "Ne5");
    CHECK_EQUAL(toSan(p, moveOf(p, "a1d1")), "Rad1");
    CHECK_EQUAL(toSan(p, moveOf(p, "f1d1")), "Rfd1");
    const Position queens = fromFen("5k2/8/8/8/4Q2Q/8/8/K6Q w - - 0 1");
    CHECK_EQUAL(toSan(queens, moveOf(queens, "h4e1")), "Qh4e1");
    CHECK_EQUAL(toSan(queens, moveOf(queens, "h1e1")), "Q1e1");
    CHECK_EQUAL(toSan(queens, moveOf(queens, "e4e1")), "Qee1");
    // A pinned knight cannot go there, so nothing has to be distinguished.
    const Position pinned = fromFen("4k3/8/8/8/1b6/2N5/8/4K1N1 w - - 0 1");
    CHECK_EQUAL(toSan(pinned, moveOf(pinned, "g1e2")), "Ne2");
}

TEST(san, special_moves) {
    const Position p = fromFen("1n3k2/P7/8/8/8/8/8/R3K2R w KQ - 0 1");
    CHECK_EQUAL(toSan(p, moveOf(p, "e1g1")), "O-O+");
    CHECK_EQUAL(toSan(p, moveOf(p, "e1c1")), "O-O-O");
    CHECK_EQUAL(toSan(p, moveOf(p, "a7a8n")), "a8=N");
    CHECK_EQUAL(toSan(p, moveOf(p, "a7b8q")), "axb8=Q+");
    CHECK_EQUAL(toCoordinates(moveOf(p, "axb8=R+")), "a7b8r");
    const Position e = fromFen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    CHECK_EQUAL(toSan(e, moveOf(e, "e5d6")), "exd6");
}

TEST(san, input_forms) {
    const Position p = fromFen("1n3k2/P7/8/8/8/5N2/8/R3K2R w KQ - 0 1");
    const auto same = [&](const char* text, const char* coordinates) {
        std::string error;
        const Move m = parseMove(p, text, error);
        if (!m || toCoordinates(m) != coordinates) check::report(__FILE__, __LINE__, std::string(text) + ": " + error);
    };
    for (const char* text : {"O-O", "0-0", "O-O+", "e1g1", "0-0!?"}) same(text, "e1g1");
    for (const char* text : {"O-O-O", "0-0-0", "e1c1"}) same(text, "e1c1");
    for (const char* text : {"axb8=Q", "axb8=Q+", "axb8Q", "ab8=Q", "a7b8q", "a7xb8=Q", "axb8=q"}) same(text, "a7b8q");
    for (const char* text : {"Ne5", "Nfe5", "N3e5", "Nf3e5", "Nf3-e5", "f3e5", "f3-e5", "Ne5!!"}) same(text, "f3e5");
    const auto refused = [&](const char* text, const char* reason) {
        std::string error;
        if (parseMove(p, text, error) || !mentions(error, reason)) check::report(__FILE__, __LINE__, std::string(text) + ": " + error);
    };
    refused("", "form");
    refused("hello", "form");
    refused("Nf9", "form");
    refused("a8", "promotion is missing");
    refused("a7a8", "promotion is missing");
    refused("a8=K", "queen, rook, bishop or knight");
    refused("Kg1", "not legal");
    refused("b8", "not legal");
    refused("Nxe5", "not legal");  // there is nothing to capture
    refused("e4e5", "no piece on e4");
    refused("f8f7", "turn of White");
    const Position two = fromFen("4k3/8/8/8/8/8/8/N1N1K3 w - - 0 1");
    std::string error;
    CHECK(!parseMove(two, "Nb3", error));
    CHECK(mentions(error, "ambiguous: Nab3 or Ncb3"));
}

TEST(san, every_move_can_be_read_again) {
    Dice dice(9);
    for (int i = 0; i < 300; ++i) {
        const Position p = randomPosition(dice, dice.below(80));
        MoveList moves;
        p.legalMoves(moves);
        std::vector<std::string> names;
        for (Move m : moves) {
            const std::string san = toSan(p, m);
            CHECK(moveOf(p, san) == m);
            CHECK(moveOf(p, toCoordinates(m)) == m);
            for (const std::string& other : names) CHECK(other != san);
            names.push_back(san);
        }
    }
}

TEST(pgn, round_trip) {
    Game game(fromFen("4k3/8/8/8/8/8/4P3/4K3 b - - 0 7"));
    playAll(game, "Kd7 e4 Ke6 Kd2");
    game.setTag("White", "A \"quoted\" name \\ with a backslash");
    game.setTag("Annotator", "somebody");
    game.annotate("A comment {with braces} and a very long word: " + std::string(200, 'x'), {1, 14});
    game.openingComment = "Before the first move";
    game.resign(Color::Black);
    const std::string text = writePgn(game);
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) CHECK(line.size() <= 80);
    CHECK(mentions(text, "[Result \"1-0\"]"));
    CHECK(mentions(text, "[SetUp \"1\"]\n[FEN \"4k3/8/8/8/8/8/4P3/4K3 b - - 0 7\"]"));
    CHECK(mentions(text, "7... Kd7 8. e4 Ke6 9. Kd2 $1 $14"));
    std::vector<Game> games;
    CHECK_EQUAL(readAll(text, &games), "ok 1");
    CHECK_EQUAL(games.size(), 1U);
    const Game& copy = games.at(0);
    CHECK(copy.position() == game.position());
    CHECK_EQUAL(copy.tag("White"), "A \"quoted\" name \\ with a backslash");
    CHECK_EQUAL(copy.tag("Annotator"), "somebody");
    CHECK_EQUAL(copy.openingComment, "Before the first move");
    CHECK(copy.plies().back().glyphs == (std::vector<int>{1, 14}));
    CHECK(mentions(copy.plies().back().comment, "A comment {with braces} and a very long word: xxx"));
    CHECK(copy.result() == Result::WhiteWins && copy.ending() == Ending::Recorded);
    // A second time nothing changes any more.
    std::vector<Game> again;
    readAll(writePgn(copy), &again);
    CHECK_EQUAL(writePgn(again.at(0)), writePgn(copy));
}

TEST(pgn, everything_a_file_may_contain) {
    const std::string text =
        "\xef\xbb\xbf% a line for other programs\r\n[Event \"One\"]\r\n[Site \"\"]\r\n\r\n1.e4! {good} e5 ; the rest of the line ) } 2. Qh5\r\n"
        "(1... c5 2. Nf3 (2. c3 {nested ) } d5) d6) 2.Nf3 $13 Nc6 3 Bb5 a6?! 4. Bxc6 dxc6 1/2-1/2\r\n\r\n"
        "[Event \"Two\"]\n[White \"a\"] [Black \"b\"]\n\n1. d4 *\n1. c4 e5 0-1 [Event \"Four\"]\n[Result \"1-0\"]\n1. e4";
    std::vector<Game> games;
    CHECK_EQUAL(readAll(text, &games), "ok 4");
    CHECK_EQUAL(games.size(), 4U);
    CHECK_EQUAL(games[0].plyCount(), 8);
    CHECK(games[0].result() == Result::Draw);
    CHECK_EQUAL(games[0].plies()[0].comment, "good");
    CHECK_EQUAL(games[0].plies()[1].comment, "the rest of the line ) } 2. Qh5");
    CHECK(games[0].plies()[0].glyphs == std::vector<int>{1});
    CHECK(games[0].plies()[2].glyphs == std::vector<int>{13});
    CHECK(games[0].plies()[5].glyphs == std::vector<int>{6});
    CHECK_EQUAL(games[1].tag("Black"), "b");
    CHECK(games[1].result() == Result::Open);
    CHECK(games[2].result() == Result::BlackWins);
    CHECK(games[3].result() == Result::WhiteWins);
    std::vector<Game> passing;
    CHECK_EQUAL(readAll("1. e4 a6 2. e5 d5 3. exd6 e.p. *", &passing), "ok 1");
    CHECK_EQUAL(passing[0].plyCount(), 5);
    CHECK_EQUAL(readAll(""), "ok 0");
    CHECK_EQUAL(readAll("\n\n  \n"), "ok 0");
}

TEST(pgn, notes_outside_the_moves_are_not_games) {
    std::vector<Game> games;
    CHECK_EQUAL(readAll("{made by a program}\n[Event \"One\"]\n\n{first} 1. e4 e5 {x} 1-0 {White won on time}\n; bye\n\n[Event \"Two\"]\n\n1. d4 1/2-1/2 $18 (1. c4)\n{end}\n", &games),
                "ok 2");
    CHECK_EQUAL(games.size(), 2U);
    CHECK_EQUAL(games.at(0).openingComment, "first");
    CHECK_EQUAL(games.at(0).plies()[1].comment, "x");
    CHECK_EQUAL(games.at(1).tag("Event"), "Two");
    CHECK_EQUAL(games.at(1).openingComment, "");
    CHECK_EQUAL(games.at(1).plyCount(), 1);
    CHECK_EQUAL(readAll("{only a note}"), "ok 0");
    // Without tags a comment in front of the moves belongs to them.
    games.clear();
    CHECK_EQUAL(readAll("{hello} {world} 1. e4 *", &games), "ok 1");
    CHECK_EQUAL(games.at(0).openingComment, "hello world");
}

TEST(pgn, lines_for_other_programs) {
    std::vector<Game> games;
    CHECK_EQUAL(readAll("1. e4 (1. d4\n% ) ( odd {\n d5) e5\n% 2. a3\n2. Nf3 *", &games), "ok 1");
    CHECK_EQUAL(games.at(0).plyCount(), 3);
}

TEST(pgn, en_passant_in_words) {
    for (const char* text : {"exd6 e.p.", "exd6e.p.", "exd6 ep", "exd6 e.p.+", "exd6"}) {
        std::vector<Game> games;
        CHECK_EQUAL(readAll("1. e4 a6 2. e5 d5 3. " + std::string(text) + " cxd6 *", &games), "ok 1");
        CHECK_EQUAL(games.at(0).plyCount(), 6);
    }
}

TEST(pgn, long_words_are_not_broken_inside_a_character) {
    for (const char* brace : {"", "}"}) {
        Game game;
        playAll(game, "e4");
        std::string word;
        for (int i = 0; i < 100; ++i) word += "\xe2\x99\x98";
        game.annotate("x" + word + brace);
        std::istringstream lines(writePgn(game));
        std::string line;
        while (std::getline(lines, line)) {
            CHECK(line.size() <= 80);
            // No line begins or ends in the middle of the three bytes.
            CHECK(line.empty() || (static_cast<unsigned char>(line[line.size() > 2 && line[0] == ';' ? 2 : 0]) & 0xc0) != 0x80);
        }
    }
}

TEST(pgn, games_that_go_on_after_a_draw_by_the_rules) {
    std::string moves;
    for (int i = 0; i < 20; ++i) moves += "Nc3 Nc6 Nb1 Nb8 ";
    CHECK_EQUAL(readAll(moves + "e4 1-0"), "ok 1");
}

TEST(pgn, damage_is_reported_with_the_line) {
    CHECK_EQUAL(readAll("1. e4 e5\n2. Nf3 Nc6\n3. Bb5 Bb5"), "game 1, move 3 (Black), line 3: Bb5: the move is not legal in this position");
    CHECK_EQUAL(readAll("1. e4 *\n\n1. e4 e5 2. Ke3"), "game 2, move 2 (White), line 3: Ke3: the move is not legal in this position");
    CHECK_EQUAL(readAll("[FEN \"4k3/8/8/8/8/8/8/4K3 b - - 0 30\"]\nKe7 Ke2 Kf9"), "game 1, move 31 (Black), line 2: Kf9: this is not the form of a move, for example Nf3, exd5, O-O, e8=Q or g1f3");
    CHECK(mentions(readAll("1. e4 {never\nclosed"), "line 1: the comment that begins here is not closed"));
    CHECK(mentions(readAll("1. e4\n( 1. d4 ( 1. c4 )"), "line 2: the side line that begins here is not closed"));
    CHECK(mentions(readAll("[Event \"x"), "closing quotation mark"));
    CHECK(mentions(readAll("[Event \"x\ny\"]"), "line 1: damaged tag"));
    CHECK(mentions(readAll("[Event x]"), "quotation mark"));
    CHECK(mentions(readAll("[ \"x\"]"), "name is missing"));
    CHECK(mentions(readAll("[FEN \"8/8 w\"]\n1. e4"), "the FEN tag is wrong"));
    CHECK(mentions(readAll(std::string("1. e4\0", 6)), "unexpected character 0x00"));
    CHECK(mentions(readAll("1. e4 $x"), "number is missing"));
    CHECK(mentions(readAll(") 1. e4"), "unexpected character ')'"));
}

TEST(pgn, too_long_game) {
    std::string moves;
    for (int i = 0; i < 2501; ++i) moves += "Nc3 Nc6 Nb1 Nb8 ";
    CHECK(mentions(readAll(moves), "longer than 10000 half-moves"));
}

TEST(pgn, random_input_never_crashes) {
    Dice dice(17);
    const std::string good = "[Event \"One\"]\n[FEN \"4k3/8/8/8/8/8/4P3/4K3 w - - 0 1\"]\n1. e4 {text} (1. Kd2 Kd7) Ke7 $4 2. Ke2 ; end\n Kd6 1/2-1/2\n";
    for (int i = 0; i < 20000; ++i) {
        std::string text = good;
        for (int n = 1 + dice.below(5); n > 0; --n) {
            const auto place = static_cast<std::size_t>(dice.below(static_cast<int>(text.size())));
            if (dice.below(3) == 0) text.erase(place, 1 + static_cast<std::size_t>(dice.below(6)));
            else text[place] = static_cast<char>(dice.below(256));
        }
        CHECK(!readAll(text).empty());
    }
}
