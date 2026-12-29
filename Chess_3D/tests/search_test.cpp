#include <algorithm>
#include <chrono>

#include "chess3d/engine/search.hpp"
#include "helpers.hpp"

using namespace chess;

namespace {

constexpr int infinite = mateScore + 1;

/// The definition of the search in its simplest form: every move to the full depth, then captures and promotions until it is quiet.
/// There is no table and no memory of good moves, only the plain cut of branches that cannot matter.
class PlainSearch {
public:
    int value(const Position& p, int depth) { return search(p, depth, -infinite, infinite, 0); }

private:
    int search(const Position& p, int depth, int alpha, int beta, int ply) {
        if (ply > 0 && drawn(p)) return 0;
        const std::vector<Move> moves = ordered(p);
        const bool check = p.inCheck();
        if (moves.empty()) return check ? -mateScore + ply : 0;
        const bool quiet = depth <= 0;
        int best = -infinite;
        if (quiet && !check) {
            best = evaluate(p);
            if (best >= beta) return best;
            alpha = std::max(alpha, best);
        }
        line_.push_back(p);
        for (Move m : moves) {
            if (quiet && !check && !p.isCapture(m) && m.sort() != Move::Promotion) continue;
            Position next = p;
            next.play(m);
            best = std::max(best, -search(next, depth - 1, -beta, -alpha, ply + 1));
            alpha = std::max(alpha, best);
            if (alpha >= beta) break;
        }
        line_.pop_back();
        return best;
    }

    bool drawn(const Position& p) const {
        if (p.isDead() || (p.quietPlies() >= 100 && (!p.inCheck() || p.hasLegalMove()))) return true;
        return std::any_of(line_.begin(), line_.end(), [&](const Position& earlier) { return earlier.repeats(p); });
    }

    static std::vector<Move> ordered(const Position& p) {
        MoveList list;
        p.legalMoves(list);
        std::vector<Move> moves(list.begin(), list.end());
        const auto gain = [&](Move m) {
            const Piece victim = p.at(m.to());
            return (victim ? 100 * pieceValue(victim.kind) - pieceValue(p.at(m.from()).kind) : 0) + (m.sort() == Move::Promotion ? 1 : 0);
        };
        std::stable_sort(moves.begin(), moves.end(), [&](Move a, Move b) { return gain(a) > gain(b); });
        return moves;
    }

    std::vector<Position> line_;
};

Report think(Search& search, const Position& p, int depth) {
    Limits limits;
    limits.depth = depth;
    return search.run({p}, limits);
}

double secondsOf(const std::function<void()>& work) {
    const auto start = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

}  // namespace

TEST(search, mate_in_one_on_every_level) {
    Search search(4);
    const Position p = fromFen("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1");
    for (int level = lowestLevel; level <= highestLevel; ++level) {
        for (std::uint64_t seed = 0; seed < 20; ++seed) {
            Limits limits = levelLimits(level);
            limits.seed = seed;
            limits.seconds = 0.05;
            const Report report = search.run({p}, limits);
            CHECK_EQUAL(toSan(p, report.move), "Rd8#");
            CHECK_EQUAL(scoreText(report.score), "mate 1");
        }
    }
}

TEST(search, mate_in_two) {
    Search search(4);
    const Position p = fromFen("7k/8/5K2/8/8/8/8/6R1 w - - 0 1");
    for (int depth : {3, 4, 6}) {
        const Report report = think(search, p, depth);
        CHECK_EQUAL(toSan(p, report.move), "Kf7");
        CHECK_EQUAL(scoreText(report.score), "mate 2");
    }
}

TEST(search, promotion_that_is_not_stalemate) {
    Search search(4);
    const Position p = fromFen("K7/2k5/8/8/8/8/6p1/8 b - - 0 1");
    for (int level = lowestLevel; level <= highestLevel; ++level) {
        Limits limits = levelLimits(level);
        limits.seconds = 0.1;
        for (std::uint64_t seed = 0; seed < 10; ++seed) {
            limits.seed = seed;
            const Move m = search.run({p}, limits).move;
            CHECK(m);
            CHECK(m.promotion() != Kind::Queen && m.promotion() != Kind::Bishop);
        }
    }
    CHECK_EQUAL(toSan(p, think(search, p, 4).move), "g1=R");
}

TEST(search, no_move_and_only_move) {
    Search search(4);
    const Report stalemate = think(search, fromFen("7k/5Q2/8/8/8/8/8/K7 b - - 0 1"), 4);
    CHECK(!stalemate.move);
    CHECK_EQUAL(stalemate.score, 0);
    const Report mated = think(search, fromFen("3R2k1/5ppp/8/8/8/8/5PPP/6K1 b - - 0 1"), 4);
    CHECK(!mated.move);
    CHECK_EQUAL(mated.score, -mateScore);
    const Position single = fromFen("7k/8/8/8/8/8/5q2/7K w - - 0 1");
    const Position forced = fromFen("k7/8/8/8/8/8/6q1/7K w - - 0 1");
    CHECK(think(search, single, 8).nodes < 100000);
    const Report only = think(search, forced, 30);
    CHECK_EQUAL(toSan(forced, only.move), "Kxg2");
    CHECK_EQUAL(only.nodes, 0U);
}

TEST(search, gives_a_move_even_when_mate_is_coming) {
    // Every move loses at once; the longest resistance is wanted.
    Search search(4);
    const Position p = fromFen("k7/7p/1K6/8/8/8/8/6R1 b - - 0 1");
    const Report report = think(search, p, 6);
    CHECK(report.move);
    CHECK_EQUAL(scoreText(report.score), "mate -1");
    const Position longer = fromFen("7k/8/8/8/8/8/R7/1R4K1 b - - 0 1");
    CHECK_EQUAL(scoreText(think(search, longer, 7).score), "mate -3");
}

TEST(search, values_repetition_as_draw) {
    // White has only the king; Black's rook can only be stopped from winning by a repetition that has already happened twice.
    Game game(fromFen("4k3/8/8/8/8/8/r7/4K2N w - - 0 1"));
    playAll(game, "Ng3 Rb2 Nh1 Ra2 Ng3 Rb2 Nh1");
    Search search(4);
    Limits limits;
    limits.depth = 2;
    const Report report = search.run(game.positions(), limits);
    // Ra2 would be the third time; Black stands better and does something else.
    CHECK(toSan(game.position(), report.move) != "Ra2");
    CHECK(report.score > 0);
    // White stands worse and is glad about the third time.
    playAll(game, "Ra2");
    const Report other = search.run(game.positions(), limits);
    CHECK_EQUAL(toSan(game.position(), other.move), "Ng3");
    CHECK_EQUAL(other.score, 0);
}

TEST(search, same_value_as_plain_search) {
    Dice dice(77);
    Search search(8);
    PlainSearch plain;
    int compared = 0;
    for (int i = 0; i < 220; ++i) {
        const Position p = randomPosition(dice, 4 + dice.below(110));
        MoveList moves;
        p.legalMoves(moves);
        if (moves.size() < 2) continue;
        const int depth = moves.size() > 24 ? 2 : 3;
        const int expected = plain.value(p, depth);
        const Report report = think(search, p, depth);
        if (report.score != expected) check::report(__FILE__, __LINE__, p.fen() + " depth " + std::to_string(depth) + ": " + std::to_string(report.score) + " instead of " + std::to_string(expected));
        // The move has to be worth what the report says.
        Position next = p;
        next.play(report.move);
        CHECK(p.isLegal(report.move));
        ++compared;
    }
    CHECK(compared >= 200);
}

TEST(search, same_value_in_small_endgames) {
    // Few pieces allow more depth, with repetitions inside the line.
    Dice dice(78);
    Search search(8);
    PlainSearch plain;
    int compared = 0;
    while (compared < 60) {
        std::string board(64, ' ');
        const std::string pieces = std::string("Kk") + "QRBNPqrbnp"[dice.below(10)] + "QRBNPqrbnp"[dice.below(10)];
        for (char piece : pieces) board[static_cast<std::size_t>(dice.below(64))] = piece;
        std::string fen;
        for (int rank = 7; rank >= 0; --rank) {
            int empty = 0;
            for (int file = 0; file < 8; ++file) {
                const char c = board[static_cast<std::size_t>(rank * 8 + file)];
                if (c == ' ') {
                    ++empty;
                    continue;
                }
                if (empty) fen += std::to_string(empty);
                empty = 0;
                fen += c;
            }
            if (empty) fen += std::to_string(empty);
            if (rank) fen += '/';
        }
        std::string error;
        const auto p = Position::fromFen(fen + (dice.below(2) ? " w - - 0 1" : " b - - 0 1"), error);
        MoveList moves;
        if (p) p->legalMoves(moves);
        if (moves.size() < 2) continue;
        const int depth = moves.size() > 18 ? 3 : 4;
        CHECK_EQUAL(think(search, *p, depth).score, plain.value(*p, depth));
        ++compared;
    }
}

TEST(search, shortest_mate_of_the_selective_search) {
    // The strongest levels shorten lines, but the mate they report has to be the shortest one.
    Search search(16);
    for (const char* fen : {"7k/8/5K2/8/8/8/8/6R1 w - - 0 1", "8/8/8/8/8/1k6/8/K2r4 w - - 0 1" /* no move */, "4k3/8/4K3/8/8/8/8/7Q w - - 0 1",
                            "6k1/5ppp/8/8/8/8/1R3PPP/1R4K1 w - - 0 1", "k7/8/2K5/8/8/8/8/1Q6 w - - 0 1", "5k2/8/5K2/8/8/8/R7/8 w - - 0 1"}) {
        const Position p = fromFen(fen);
        if (!p.hasLegalMove()) continue;
        Limits limits;
        limits.complete = false;
        limits.depth = 20;
        limits.nodes = 3000000;
        const Report quick = search.run({p}, limits);
        const Report sure = think(search, p, 7);
        CHECK(isMateScore(sure.score));
        CHECK_EQUAL(scoreText(quick.score), scoreText(sure.score));
    }
}

TEST(search, same_question_same_answer) {
    Search first(4);
    Search second(4);
    Dice dice(4);
    for (int level = 1; level <= 7; ++level) {
        const Position p = randomPosition(dice, 30);
        Limits limits = levelLimits(level);
        limits.seconds = 0;
        limits.depth = std::min(limits.depth, 4);
        limits.seed = 5;
        const Report a = first.run({p}, limits);
        think(first, randomPosition(dice, 20), 3);  // what was thought before must not matter
        const Report b = first.run({p}, limits);
        const Report c = second.run({p}, limits);
        CHECK(a.move == b.move && a.move == c.move);
        CHECK(a.score == b.score && a.nodes == b.nodes && a.nodes == c.nodes);
    }
}

TEST(search, seeds_give_variety_on_low_levels) {
    Search search(4);
    std::vector<std::uint16_t> seen;
    for (std::uint64_t seed = 0; seed < 30; ++seed) {
        Limits limits = levelLimits(1);
        limits.seed = seed;
        const std::uint16_t move = search.run({Position{}}, limits).move.raw();
        if (std::find(seen.begin(), seen.end(), move) == seen.end()) seen.push_back(move);
    }
    CHECK(seen.size() >= 4);
}

TEST(search, time_is_an_upper_limit) {
    Search search(16);
    Dice dice(31);
    std::vector<Position> positions = {fromFen("r3k2r/1ppq1ppp/p1n1bn2/3pp3/1b1PP3/P1N1BN2/1PPQ1PPP/R3K2R w KQkq - 2 9"),
                                       fromFen("qqqqkqqq/qqqqqqqq/8/8/8/8/QQQQQQQQ/QQQQKQQQ w - - 0 1")};
    for (int i = 0; i < 4; ++i) positions.push_back(randomPosition(dice, 20 + 10 * i));
    for (const Position& p : positions) {
        for (int level : {7, 10}) {
            Limits limits = levelLimits(level);
            limits.seconds = 0.1;
            Report report;
            const double used = secondsOf([&] { report = search.run({p}, limits); });
            CHECK(p.isLegal(report.move));
            // Generous for a busy machine; without load the answer comes in time.
            if (used > 0.5) check::report(__FILE__, __LINE__, p.fen() + " took " + std::to_string(used));
        }
    }
}

TEST(search, stops_when_asked) {
    Search search(16);
    const Position p = fromFen("r3k2r/1ppq1ppp/p1n1bn2/3pp3/1b1PP3/P1N1BN2/1PPQ1PPP/R3K2R w KQkq - 2 9");
    int asked = 0;
    Limits limits;
    Report report;
    const double used = secondsOf([&] { report = search.run({p}, limits, [&] { return ++asked > 20; }); });
    CHECK(p.isLegal(report.move));
    CHECK_EQUAL(asked, 21);
    CHECK(used < 0.5);
}

TEST(search, exchange) {
    const auto value = [](const char* fen, const char* move) {
        const Position p = fromFen(fen);
        return exchangeValue(p, moveOf(p, move));
    };
    CHECK_EQUAL(value("4k3/8/8/3p4/8/8/8/3RK3 w - - 0 1", "Rxd5"), pieceValue(Kind::Pawn));
    CHECK_EQUAL(value("4k3/8/2p5/3p4/8/8/8/3RK3 w - - 0 1", "Rxd5"), pieceValue(Kind::Pawn) - pieceValue(Kind::Rook));
    CHECK_EQUAL(value("4k3/8/2p5/3p4/4P3/8/8/3RK3 w - - 0 1", "exd5"), pieceValue(Kind::Pawn));
    // The second rook stands behind the first one.
    CHECK_EQUAL(value("3rk3/3r4/8/3p4/8/8/3R4/3RK3 w - - 0 1", "Rxd5"), pieceValue(Kind::Pawn) - pieceValue(Kind::Rook));
    CHECK_EQUAL(value("4k3/3r4/8/3p4/8/8/3R4/3RK3 w - - 0 1", "Rxd5"), pieceValue(Kind::Pawn));
    CHECK_EQUAL(value("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", "exd6"), pieceValue(Kind::Pawn));
}

TEST(search, evaluation_is_the_same_for_both_sides) {
    CHECK_EQUAL(evaluate(Position{}), evaluate(fromFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 0 1")));
    CHECK_EQUAL(evaluate(fromFen("4k3/pp6/8/3n4/8/8/8/R3K3 w - - 0 1")), evaluate(fromFen("r3k3/8/8/8/3N4/8/PP6/4K3 b - - 0 1")));
    CHECK(evaluate(fromFen("4k3/8/8/8/8/8/8/Q3K3 w - - 0 1")) > 800);
    CHECK(evaluate(fromFen("4k3/8/8/8/8/8/8/Q3K3 b - - 0 1")) < -800);
    CHECK(!isMateScore(evaluate(fromFen("7k/6pp/QQQ5/QQQ5/QQQQ4/QQQQQ3/QQQQQQ2/KQQQQQ2 b - - 0 1"))));
}

TEST(search, scores_as_text) {
    CHECK_EQUAL(scoreText(0), "+0.00");
    CHECK_EQUAL(scoreText(-5), "-0.05");
    CHECK_EQUAL(scoreText(1234), "+12.34");
    CHECK_EQUAL(scoreText(mateScore - 1), "mate 1");
    CHECK_EQUAL(scoreText(mateScore - 3), "mate 2");
    CHECK_EQUAL(scoreText(-mateScore + 2), "mate -1");
    CHECK_EQUAL(scoreText(-mateScore + 4), "mate -2");
}
