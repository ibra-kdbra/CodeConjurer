#include <algorithm>
#include <set>

#include "helpers.hpp"

using namespace chess;

namespace {

std::string sortedMoves(const Position& p) {
    MoveList list;
    p.legalMoves(list);
    std::vector<std::string> names;
    for (Move m : list) names.push_back(toSan(p, m));
    std::sort(names.begin(), names.end());
    std::string text;
    for (const std::string& name : names) text += (text.empty() ? "" : " ") + name;
    return text;
}

}  // namespace

TEST(rules, node_counts) {
    struct Row {
        const char* fen;
        std::vector<std::uint64_t> counts;
    };
    const std::vector<Row> rows = {
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", {20, 400, 8902, 197281, 4865609}},
        {"r3k2r/1ppq1ppp/p1n1bn2/3pp3/1b1PP3/P1N1BN2/1PPQ1PPP/R3K2R w KQkq - 2 9", {38, 1675, 61247}},
        {"8/P2k4/8/2pP4/8/1K6/5p2/8 w - c6 0 41", {13, 132, 1518, 17546}},
        {"4k3/8/8/K2pP2r/8/8/8/8 w - d6 0 1", {6, 94, 640}},
        {"r3k2r/8/8/8/8/8/8/R3K1NR w KQkq - 0 1", {26, 573, 14439}},
        {"n1b5/1P4k1/8/8/8/8/1K4p1/5B1N w - - 0 1", {28, 710, 17309, 382325}},
        {"7k/5Q2/8/8/8/8/8/K7 b - - 0 1", {0, 0}},
    };
    for (const Row& row : rows) {
        const Position p = fromFen(row.fen);
        CHECK_EQUAL(perft(p, 0), 1U);
        for (std::size_t i = 0; i < row.counts.size(); ++i) CHECK_EQUAL(perft(p, static_cast<int>(i) + 1), row.counts[i]);
    }
}

TEST(rules, castling_right_ends_with_the_rook) {
    Game game;
    playAll(game, "g4 e6 h4 Ke7 Nh3 b6 a4 Bb7 Ra3 Bxh1 Nf4 Bb7 Rh3 a6 Rh1 a5 Bh3 h6");
    CHECK(game.position().at(7) == (Piece{Kind::Rook, Color::White}));
    CHECK(!game.position().at(5) && !game.position().at(6));
    std::string error;
    CHECK(!parseMove(game.position(), "O-O", error));
    CHECK(!parseMove(game.position(), "e1g1", error));
    CHECK_EQUAL(static_cast<int>(game.position().castling()), 0);
}

TEST(rules, castling_ways) {
    const auto can = [](const char* fen, const char* move) {
        std::string error;
        return static_cast<bool>(parseMove(fromFen(fen), move, error));
    };
    CHECK(can("4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1", "O-O"));
    CHECK(can("4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1", "O-O-O"));
    CHECK(!can("4k3/8/8/8/8/8/8/R3K2R w Q - 0 1", "O-O"));             // no right
    CHECK(!can("4k3/8/8/8/8/8/8/RN2K1NR w KQ - 0 1", "O-O"));          // a piece between
    CHECK(!can("4k3/8/8/8/8/8/8/RN2K1NR w KQ - 0 1", "O-O-O"));
    CHECK(!can("4k3/8/8/4r3/8/8/8/R3K2R w KQ - 0 1", "O-O"));          // in check
    CHECK(!can("4k3/8/8/5r2/8/8/8/R3K2R w KQ - 0 1", "O-O"));          // over an attacked square
    CHECK(!can("4k3/8/8/6r1/8/8/8/R3K2R w KQ - 0 1", "O-O"));          // to an attacked square
    CHECK(can("4k3/8/8/7r/8/8/8/R3K2R w KQ - 0 1", "O-O"));            // only the rook is attacked
    CHECK(can("4k3/8/8/1r6/8/8/8/R3K2R w KQ - 0 1", "O-O-O"));         // only the square beside the rook
    CHECK(can("r3k2r/8/8/8/8/8/8/4K3 b kq - 0 1", "O-O-O"));
    Position p = fromFen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    p.play(moveOf(p, "Rxa8+"));
    CHECK_EQUAL(p.fen(), "R3k2r/8/8/8/8/8/8/4K2R b Kk - 0 1");
}

TEST(rules, en_passant_does_not_open_a_line) {
    CHECK_EQUAL(sortedMoves(fromFen("4k3/8/8/K2pP2r/8/8/8/8 w - d6 0 1")), "Ka4 Ka6 Kb4 Kb5 Kb6 e6");
    CHECK_EQUAL(sortedMoves(fromFen("4k3/8/8/K2pP3/8/8/8/8 w - d6 0 1")), "Ka4 Ka6 Kb4 Kb5 Kb6 e6 exd6");
    // Capturing the pawn that gives check is a way out of check.
    CHECK(moveOf(fromFen("4k3/8/8/3pP3/2K5/8/8/8 w - d6 0 1"), "exd6").sort() == Move::EnPassant);
}

TEST(rules, order_of_moves_is_fixed) {
    MoveList a, b;
    Position().legalMoves(a);
    Position().legalMoves(b);
    CHECK_EQUAL(a.size(), b.size());
    std::set<std::uint16_t> different;
    for (int i = 0; i < a.size(); ++i) {
        CHECK(a[i] == b[i]);
        different.insert(a[i].raw());
    }
    CHECK_EQUAL(different.size(), static_cast<std::size_t>(a.size()));
}

TEST(rules, crowded_boards_fit_into_the_list) {
    // The position with the most moves that a game can reach.
    const Position most = fromFen("R6R/3Q4/1Q4Q1/4Q3/2Q4Q/Q4Q2/pp1Q4/kBNN1KB1 w - - 0 1");
    CHECK_EQUAL(perft(most, 1), 218U);
    // Not possible in a game, but possible to set up: queens wherever they do not attack the king.
    std::string fen;
    int queens = 0;
    for (int rank = 7; rank >= 0; --rank) {
        for (int file = 0; file < 8; ++file) {
            const bool free = file != 0 && rank != 7 && file != 7 - rank && !(rank == 0 && file == 7);
            const bool wanted = free && (file + 2 * rank) % 3 != 0;
            fen += rank == 7 && file == 0 ? "k" : rank == 0 && file == 7 ? "K" : wanted ? "Q" : "1";
            queens += wanted ? 1 : 0;
        }
        if (rank) fen += "/";
    }
    for (std::size_t at; (at = fen.find("11")) != std::string::npos;) {
        std::size_t end = at;
        while (end < fen.size() && fen[end] == '1') ++end;
        fen.replace(at, end - at, std::to_string(end - at));
    }
    const Position crowded = fromFen(fen + " w - - 0 1");
    CHECK(queens > 20);
    MoveList list;
    crowded.legalMoves(list);
    CHECK(list.size() > 60 && list.size() < MoveList::capacity);
    for (Move m : list) CHECK(crowded.isLegal(m));
}

TEST(rules, random_games_agree_with_fen_and_undo) {
    const int failuresBefore = check::failures();
    Dice dice(20);
    for (int round = 0; round < 1000; ++round) {
        Game game;
        std::vector<Position> before;
        for (int ply = 0; ply < 120 && !game.over(); ++ply) {
            const Position now = game.position();
            const Position again = fromFen(now.fen());
            CHECK(again == now);
            CHECK_EQUAL(again.key(), now.key());
            CHECK_EQUAL(again.fen(), now.fen());
            before.push_back(now);
            MoveList moves;
            now.legalMoves(moves);
            MoveList noisy;
            now.noisyMoves(noisy);
            int expected = 0;
            for (Move m : moves) {
                const bool isNoisy = now.isCapture(m) || m.sort() == Move::Promotion;
                expected += isNoisy ? 1 : 0;
                if (isNoisy) CHECK(noisy.contains(m));
            }
            if (!now.inCheck()) CHECK_EQUAL(noisy.size(), expected);
            CHECK_EQUAL(now.hasLegalMove(), !moves.empty());
            CHECK(game.play(moves[dice.below(moves.size())]));
        }
        while (game.undo()) {
            CHECK(game.position() == before.back());
            CHECK_EQUAL(game.position().key(), before.back().key());
            before.pop_back();
        }
        CHECK(before.empty());
        if (check::failures() != failuresBefore) return;
    }
}

TEST(rules, colours_exchanged_give_the_same_counts) {
    // The board turned upside down with colours exchanged is the same game.
    Dice dice(5);
    for (int round = 0; round < 50; ++round) {
        const Position p = randomPosition(dice, 10 + round);
        const std::string fen = p.fen();
        std::vector<std::string> ranks(1);
        std::size_t i = 0;
        for (; fen[i] != ' '; ++i) {
            if (fen[i] == '/') ranks.emplace_back();
            else ranks.back() += fen[i];
        }
        std::string turned;
        const auto swapped = [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
        for (std::size_t r = ranks.size(); r-- > 0;) {
            for (char c : ranks[r]) turned += swapped(c);
            if (r) turned += '/';
        }
        std::istringstream rest(fen.substr(i));
        std::string side, castling, target;
        rest >> side >> castling >> target;
        for (char& c : castling) c = swapped(c);
        if (target != "-") target[1] = target[1] == '3' ? '6' : '3';
        const Position mirror = fromFen(turned + (side == "w" ? " b " : " w ") + castling + " " + target + " 0 1");
        CHECK_EQUAL(perft(mirror, 3), perft(p, 3));
    }
}

TEST(endings, mate_and_stalemate) {
    Game game;
    playAll(game, "f4 e5 fxe5 d6 exd6 Bxd6 Nc3 Qh4+ g3 Bxg3+ hxg3 Qxg3#");
    CHECK(game.ending() == Ending::Checkmate);
    CHECK(game.result() == Result::BlackWins);
    CHECK_EQUAL(game.position().fen(), "rnb1k1nr/ppp2ppp/8/8/8/2N3q1/PPPPP3/R1BQKBNR w KQkq - 0 7");
    CHECK_EQUAL(game.verdict(), "Black wins: checkmate");
    CHECK(!game.play(Move{8, 16}));
    CHECK(game.undo());
    CHECK(!game.over());
    CHECK(Game(fromFen("7k/5Q2/8/8/8/8/8/K7 b - - 0 1")).ending() == Ending::Stalemate);
}

TEST(endings, mate_comes_before_the_move_count) {
    for (const char* counter : {"99", "149"}) {
        Game game(fromFen(std::string("7k/8/6K1/8/8/8/8/R7 w - - ") + counter + " 90"));
        playAll(game, "Ra8#");
        CHECK(game.ending() == Ending::Checkmate);
        CHECK(game.result() == Result::WhiteWins);
    }
    Game quiet(fromFen("7k/8/6K1/8/8/8/8/R7 w - - 149 90"));
    playAll(quiet, "Ra7");
    CHECK(quiet.ending() == Ending::SeventyFiveMoves);
}

TEST(endings, fifty_moves_must_be_claimed) {
    Game game(fromFen("7k/8/6K1/8/8/8/8/R7 w - - 99 90"));
    CHECK(game.claimable() == Ending::None);
    CHECK(!game.claimDraw());
    playAll(game, "Ra7");
    CHECK(!game.over());
    CHECK(game.claimable() == Ending::FiftyMoves);
    CHECK(game.claimDraw());
    CHECK(game.ending() == Ending::FiftyMoves && game.result() == Result::Draw);
    game.reopen();
    CHECK(!game.over());
}

TEST(endings, repetition) {
    Game first;
    playAll(first, "Nc3 Nc6 Nb1 Nb8 Nc3 Nc6 Nb1");
    CHECK_EQUAL(first.repetitions(), 2);
    playAll(first, "Nb8");
    CHECK_EQUAL(first.repetitions(), 3);
    CHECK(first.claimable() == Ending::ThreefoldRepetition);
    Game second;
    // The double step of the pawn cannot be captured, so the position after it counts from the beginning.
    playAll(second, "e4 e5 Nf3 Nf6 Ng1 Ng8 Nf3 Nf6 Ng1 Ng8");
    CHECK_EQUAL(second.repetitions(), 3);
    playAll(second, "Nf3 Nf6 Ng1 Ng8");
    CHECK(!second.over());
    playAll(second, "Nf3 Nf6 Ng1 Ng8");
    CHECK(second.ending() == Ending::FivefoldRepetition);
}

TEST(endings, repetition_needs_the_same_rights) {
    // The first time the pawn could be captured en passant, later not any more.
    Game game(fromFen("4k3/8/8/8/3p4/8/4P3/4K3 w - - 0 1"));
    playAll(game, "e4 Kd8 Kd1 Ke8 Ke1 Kd8 Kd1 Ke8 Ke1");
    CHECK_EQUAL(game.repetitions(), 2);
    Game castling(fromFen("4k3/8/8/8/8/8/8/4K2R w K - 0 1"));
    playAll(castling, "Rg1 Kd8 Rh1 Ke8");
    CHECK_EQUAL(castling.repetitions(), 1);
}

TEST(endings, dead_positions) {
    const auto dead = [](const char* fen) { return Game(fromFen(fen)).ending() == Ending::DeadPosition; };
    CHECK(dead("8/8/4k3/8/8/4K3/8/8 w - - 0 1"));
    CHECK(dead("8/8/4k3/8/8/3NK3/8/8 w - - 0 1"));
    CHECK(dead("8/8/4k3/8/8/3BK3/8/8 b - - 0 1"));
    CHECK(dead("8/8/4k1b1/8/8/3BK3/8/8 w - - 0 1"));
    CHECK(!dead("5b2/8/4k3/8/8/3BK3/8/8 w - - 0 1"));
    CHECK(!dead("8/8/4k3/8/8/2NNK3/8/8 w - - 0 1"));
    CHECK(!dead("8/8/4k1n1/8/8/3BK3/8/8 w - - 0 1"));
    CHECK(!dead("8/8/4k3/8/8/3PK3/8/8 w - - 0 1"));
    Game game(fromFen("8/8/4k3/8/8/4Kp2/8/8 w - - 0 1"));
    playAll(game, "Kxf3");
    CHECK(game.ending() == Ending::DeadPosition);
}

TEST(endings, by_people) {
    Game game;
    game.resign(Color::White);
    CHECK(game.result() == Result::BlackWins);
    CHECK_EQUAL(game.verdict(), "Black wins: resignation");
    game.reopen();
    game.agreeDraw();
    CHECK_EQUAL(game.verdict(), "Draw: agreed");
    game.resign(Color::Black);
    CHECK(game.result() == Result::Draw);
}

TEST(endings, moves_again) {
    Game game;
    playAll(game, "e4 e5 Nf3");
    game.undo();
    game.undo();
    CHECK(game.canRedo());
    playAll(game, "e5");  // the same move keeps the rest
    CHECK(game.redo());
    CHECK_EQUAL(game.plies().back().san, "Nf3");
    game.undo();
    playAll(game, "Nc3");  // another one does not
    CHECK(!game.canRedo());
}

TEST(endings, longest_game) {
    // Captures and pawn moves keep the game alive; the limit has to stop it anyway.
    Game game;
    const char* shuffle[] = {"Nc3", "Nc6", "Nb1", "Nb8"};
    int i = 0;
    std::string error;
    while (game.replay(parseMove(game.position(), shuffle[i % 4], error))) ++i;
    CHECK_EQUAL(i, Game::maximumPlies);
}
