#include "chess3d/engine/search.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>

namespace chess {

namespace {

double now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

std::uint64_t scramble(std::uint64_t z) {
    z += 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

/// Mates are stored as the distance from the stored position and used as the distance from the start.
int toTable(int score, int ply) { return score > mateRange ? score + ply : score < -mateRange ? score - ply : score; }
int fromTable(int score, int ply) { return score > mateRange ? score - ply : score < -mateRange ? score + ply : score; }

constexpr int firstOrder = 1 << 30;
constexpr int captureOrder = 1 << 26;
constexpr int killerOrder = 1 << 25;
constexpr int maximumHistory = 1 << 22;

bool hasPieces(const Position& p, Color c) { return (p.pieces(c) & ~p.pieces(Kind::Pawn) & ~p.pieces(Kind::King)) != 0; }

int logarithm(int n) {
    int result = 0;
    while (n >>= 1) ++result;
    return result;
}

}  // namespace

Limits levelLimits(int level) {
    struct Row {
        int depth;
        double seconds;
        bool complete;
        int error;
    };
    static constexpr Row rows[] = {
        {1, 1.0, true, 260}, {1, 1.0, true, 90}, {2, 1.0, true, 60},   {3, 1.0, true, 25},
        {4, 2.0, true, 0},   {5, 3.0, true, 0},  {6, 4.0, true, 0},    {Limits::maximumDepth, 1.0, false, 0},
        {Limits::maximumDepth, 3.0, false, 0},   {Limits::maximumDepth, 8.0, false, 0},
    };
    const Row& row = rows[std::clamp(level, lowestLevel, highestLevel) - 1];
    Limits limits;
    limits.depth = row.depth;
    limits.seconds = row.seconds;
    limits.complete = row.complete;
    limits.error = row.error;
    return limits;
}

std::string scoreText(int score) {
    if (score > mateRange) return "mate " + std::to_string((mateScore - score + 1) / 2);
    if (score < -mateRange) return "mate -" + std::to_string((mateScore + score + 1) / 2);
    const int size = std::abs(score);
    const std::string cents = std::to_string(size % 100);
    return (score < 0 ? "-" : "+") + std::to_string(size / 100) + '.' + (cents.size() < 2 ? "0" : "") + cents;
}

int exchangeValue(const Position& p, Move move) {
    const Square target = move.to();
    const auto worth = [](Kind k) { return k == Kind::King ? 20000 : pieceValue(k); };
    SquareSet occupied = p.occupied() ^ bit(move.from());
    int gains[40];
    int depth = 0;
    gains[0] = pieceValue(p.at(target).kind);
    if (move.sort() == Move::EnPassant) {
        gains[0] = pieceValue(Kind::Pawn);
        occupied ^= bit(p.turn() == Color::White ? target - 8 : target + 8);
    }
    Kind standing = p.at(move.from()).kind;
    if (move.sort() == Move::Promotion) {
        standing = move.promotion();
        gains[0] += pieceValue(standing) - pieceValue(Kind::Pawn);
    }
    Color side = opposite(p.turn());
    while (depth + 1 < 40) {
        // Lines open while pieces leave their squares, so the attackers are looked up again each time.
        const SquareSet attackers = p.attackers(target, side, occupied | bit(target)) & occupied;
        if (!attackers) break;
        Kind weakest = Kind::Pawn;
        while (!(attackers & p.pieces(weakest))) weakest = static_cast<Kind>(index(weakest) + 1);
        // A king cannot capture a piece that is still protected.
        if (weakest == Kind::King && (p.attackers(target, opposite(side), occupied | bit(target)) & occupied)) break;
        ++depth;
        gains[depth] = worth(standing) - gains[depth - 1];
        occupied ^= bit(lowest(attackers & p.pieces(weakest)));
        standing = weakest;
        side = opposite(side);
    }
    for (; depth > 0; --depth) gains[depth - 1] = -std::max(-gains[depth - 1], gains[depth]);
    return gains[0];
}

Search::Search(std::size_t tableMegabytes) : frames_(maximumPly + 2) {
    std::size_t entries = 1024;
    while (entries * 2 * sizeof(Entry) <= tableMegabytes * 1024 * 1024) entries *= 2;
    table_.resize(entries);
}

bool Search::outOfTime() {
    if (stop_) return true;
    if (limits_.nodes && nodes_ >= limits_.nodes) stop_ = true;
    if ((nodes_ & 511) == 0) {
        if (deadline_ > 0 && now() >= deadline_) stop_ = true;
        if (stopped_ && *stopped_ && (*stopped_)()) stop_ = true;
    }
    return stop_;
}

void Search::enter(int ply, Move move) {
    Position& next = frames_[static_cast<std::size_t>(ply + 1)].position;
    next = frames_[static_cast<std::size_t>(ply)].position;
    next.play(move);
    keys_[rootKey_ + static_cast<std::size_t>(ply) + 1] = next.key();
}

/// Draws that need no more moves. Mate has to be excluded before the count of quiet moves decides.
bool Search::drawn(int ply) {
    const Position& p = frames_[static_cast<std::size_t>(ply)].position;
    if (p.isDead()) return true;
    if (p.quietPlies() < 4) return false;
    if (p.quietPlies() >= 100 && (!p.inCheck() || p.hasLegalMove())) {
        ++pathDraws_;
        return true;
    }
    const std::size_t here = rootKey_ + static_cast<std::size_t>(ply);
    const std::size_t reach = std::min(here, static_cast<std::size_t>(p.quietPlies()));
    int earlier = 0;
    for (std::size_t back = 4; back <= reach; back += 2) {
        if (keys_[here - back] != p.key()) continue;
        // What came back once within the line can come back for ever; before the start the rule asks for three times.
        if (here - back >= rootKey_ || ++earlier == 2) {
            ++pathDraws_;
            return true;
        }
    }
    return false;
}

void Search::orderMoves(int ply, Move first) {
    Frame& frame = frames_[static_cast<std::size_t>(ply)];
    const Position& p = frame.position;
    for (int i = 0; i < frame.moves.size(); ++i) {
        const Move m = frame.moves[i];
        int& order = frame.order[i];
        if (m == first) {
            order = firstOrder;
        } else if (p.isCapture(m) || m.sort() == Move::Promotion) {
            const int victim = m.sort() == Move::EnPassant ? pieceValue(Kind::Pawn) : pieceValue(p.at(m.to()).kind);
            const int gain = victim + (m.sort() == Move::Promotion ? pieceValue(m.promotion()) - pieceValue(Kind::Pawn) : 0);
            const int risk = pieceValue(p.at(m.from()).kind);
            order = gain * 16 - index(p.at(m.from()).kind);
            // A capture that loses material comes after the quiet moves.
            order += (gain >= risk || exchangeValue(p, m) >= 0) ? captureOrder : -captureOrder;
        } else if (m == frame.killers[0]) {
            order = killerOrder + 1;
        } else if (m == frame.killers[1]) {
            order = killerOrder;
        } else {
            order = history_[index(p.turn())][m.from()][m.to()];
        }
    }
}

/// Brings the best of the remaining moves to the place `from`. Equal values are decided by the move itself, so the order is the same
/// with every compiler.
Move Search::pickMove(int ply, int from) {
    Frame& frame = frames_[static_cast<std::size_t>(ply)];
    int best = from;
    for (int i = from + 1; i < frame.moves.size(); ++i) {
        if (frame.order[i] > frame.order[best] ||
            (frame.order[i] == frame.order[best] && frame.moves[i].raw() < frame.moves[best].raw()))
            best = i;
    }
    std::swap(frame.moves[from], frame.moves[best]);
    std::swap(frame.order[from], frame.order[best]);
    return frame.moves[from];
}

/// A quiet move refuted something: look at it earlier next time.
void Search::remember(int ply, Move move, int depth) {
    Frame& frame = frames_[static_cast<std::size_t>(ply)];
    if (frame.killers[0] != move) {
        frame.killers[1] = frame.killers[0];
        frame.killers[0] = move;
    }
    int& value = history_[index(frame.position.turn())][move.from()][move.to()];
    value = std::min(value + depth * depth, maximumHistory);
}

/// Goes on with captures and promotions until nothing is left to take. A side in check gets all its moves.
int Search::quiet(int ply, int alpha, int beta) {
    Frame& frame = frames_[static_cast<std::size_t>(ply)];
    const Position& p = frame.position;
    const bool check = p.inCheck();
    int best = -infinite;
    if (ply >= maximumPly) return evaluate(p);
    frame.moves.clear();
    if (check) {
        p.legalMoves(frame.moves);
        if (frame.moves.empty()) return -mateScore + ply;
    } else {
        if (!p.hasLegalMove()) return 0;
        best = evaluate(p);
        if (best >= beta) return best;
        alpha = std::max(alpha, best);
        p.noisyMoves(frame.moves);
    }
    orderMoves(ply, Move{});
    const int standing = best;
    for (int i = 0; i < frame.moves.size(); ++i) {
        const Move m = pickMove(ply, i);
        if (!limits_.complete && !check) {
            if (frame.order[i] < 0) break;  // only captures that lose material are left
            const int gain = pieceValue(p.at(m.to()).kind) + (m.promotion() != Kind::None ? pieceValue(m.promotion()) : 0);
            if (standing + gain + 200 <= alpha) continue;
        }
        enter(ply, m);
        ++nodes_;
        if (outOfTime()) return 0;
        const int score = drawn(ply + 1) ? 0 : -quiet(ply + 1, -beta, -alpha);
        if (stop_) return 0;
        if (score > best) {
            best = score;
            alpha = std::max(alpha, score);
            if (alpha >= beta) break;
        }
    }
    return best;
}

int Search::node(int ply, int depth, int alpha, int beta, bool mayPass) {
    ++nodes_;
    if (outOfTime()) return 0;
    if (drawn(ply)) return 0;
    // A mate from here cannot be shorter than what is known already.
    alpha = std::max(alpha, -mateScore + ply);
    beta = std::min(beta, mateScore - ply - 1);
    if (alpha >= beta) return alpha;

    Frame& frame = frames_[static_cast<std::size_t>(ply)];
    const Position& p = frame.position;
    const bool check = p.inCheck();
    if (!limits_.complete && check && ply < 2 * rootDepth_) ++depth;
    if (depth <= 0 || ply >= maximumPly) return quiet(ply, alpha, beta);

    const bool wide = beta - alpha > 1;
    std::uint64_t key = p.key();
    if (p.quietPlies() + depth >= 90) key ^= scramble(static_cast<std::uint64_t>(p.quietPlies()));  // the count matters now
    Entry& entry = entryFor(key);
    Move first{};
    if (entry.key == key && entry.bound != Bound::None && entry.age == age_) {
        first = entry.move;
        const bool usable = limits_.complete ? entry.depth == depth : entry.depth >= depth && !wide;
        if (usable) {
            const int score = fromTable(entry.score, ply);
            if (entry.bound == Bound::Exact || (entry.bound == Bound::Lower && score >= beta) ||
                (entry.bound == Bound::Upper && score <= alpha))
                return score;
        }
    }

    const bool selective = !limits_.complete && !check && !wide && !isMateScore(alpha) && !isMateScore(beta);
    int standing = 0;
    if (selective) {
        standing = evaluate(p);
        // If the opponent may even move twice and it is still too good, the exact value does not matter.
        if (mayPass && depth >= 3 && standing >= beta && hasPieces(p, p.turn())) {
            Position& next = frames_[static_cast<std::size_t>(ply + 1)].position;
            next = p;
            next.pass();
            keys_[rootKey_ + static_cast<std::size_t>(ply) + 1] = next.key();
            const int score = -node(ply + 1, depth - 3 - depth / 5, -beta, -beta + 1, false);
            if (stop_) return 0;
            if (score >= beta) return isMateScore(score) ? beta : score;
        }
    }

    frame.moves.clear();
    p.legalMoves(frame.moves);
    if (frame.moves.empty()) return check ? -mateScore + ply : 0;
    orderMoves(ply, first);
    frames_[static_cast<std::size_t>(ply + 1)].killers[0] = frames_[static_cast<std::size_t>(ply + 1)].killers[1] = Move{};

    const std::uint64_t pathDraws = pathDraws_;
    const int floor = alpha;
    int best = -infinite;
    Move bestMove{};
    for (int i = 0; i < frame.moves.size(); ++i) {
        const Move m = pickMove(ply, i);
        const bool noisy = p.isCapture(m) || m.sort() == Move::Promotion;
        enter(ply, m);
        const bool givesCheck = !limits_.complete && frames_[static_cast<std::size_t>(ply + 1)].position.inCheck();
        if (selective && i > 0 && !noisy && !givesCheck && depth <= 3 && standing + 130 * depth <= alpha) {
            best = std::max(best, standing + 130 * depth);  // too far behind for a quiet move
            continue;
        }
        int reduction = 0;
        if (!limits_.complete && depth >= 3 && i >= 3 && !check && !givesCheck && (!noisy || frame.order[i] < 0))
            reduction = std::min(depth - 2, 1 + logarithm(depth) * logarithm(i + 1) / 4 + (wide ? 0 : 1));
        int score = 0;
        if (i == 0) {
            score = -node(ply + 1, depth - 1, -beta, -alpha, true);
        } else {
            score = -node(ply + 1, depth - 1 - reduction, -alpha - 1, -alpha, true);
            if (reduction && score > alpha) score = -node(ply + 1, depth - 1, -alpha - 1, -alpha, true);
            if (score > alpha && score < beta) score = -node(ply + 1, depth - 1, -beta, -alpha, true);
        }
        if (stop_) return 0;
        if (score > best) {
            best = score;
            if (score > alpha) {
                alpha = score;
                bestMove = m;
            }
            if (alpha >= beta) {
                if (!noisy) remember(ply, m, depth);
                break;
            }
        }
    }

    // A value that rests on a repetition is right for this line only.
    if (!limits_.complete || pathDraws == pathDraws_) {
        const bool replace = entry.age != age_ || entry.bound == Bound::None || entry.key == key || depth >= entry.depth - 2;
        if (replace) {
            entry.key = key;
            entry.move = bestMove ? bestMove : first;
            entry.score = static_cast<std::int16_t>(toTable(best, ply));
            entry.depth = static_cast<std::int8_t>(depth);
            entry.bound = best >= beta ? Bound::Lower : best > floor ? Bound::Exact : Bound::Upper;
            entry.age = age_;
        }
    }
    return best;
}

/// One pass over the moves at the start. Only values above `floor` count. True if a move was found before the time was over.
bool Search::improveRoot(std::vector<RootMove>& moves, int depth, int floor, Report& report) {
    rootDepth_ = depth;
    int best = floor;
    bool found = false;
    for (std::size_t i = 0; i < moves.size(); ++i) {
        const int bonus = isMateScore(best) ? 0 : moves[i].bonus;
        const int bar = std::max(best - bonus, -infinite);
        enter(0, moves[i].move);
        int score = 0;
        if (best <= -infinite) {
            score = -node(1, depth - 1, -infinite, infinite, true);
        } else {
            score = -node(1, depth - 1, -bar - 1, -bar, true);
            if (!stop_ && score > bar) score = -node(1, depth - 1, -infinite, -bar, true);
        }
        if (stop_) return found;
        const int value = isMateScore(score) ? score : score + bonus;
        if (value > best) {
            best = value;
            found = true;
            report.move = moves[i].move;
            report.score = score;
            // The best move is looked at first in the next pass, the others keep their order.
            std::rotate(moves.begin(), moves.begin() + static_cast<std::ptrdiff_t>(i), moves.begin() + static_cast<std::ptrdiff_t>(i) + 1);
        }
    }
    return found;
}

Report Search::run(const std::vector<Position>& history, const Limits& limits, const std::function<bool()>& stopped) {
    startTime_ = now();
    limits_ = limits;
    limits_.depth = std::clamp(limits.depth, 1, Limits::maximumDepth);
    // A part of the time is kept for the way back to the caller.
    deadline_ = limits.seconds > 0 ? startTime_ + std::max(limits.seconds * 0.5, limits.seconds - 0.02) : 0;
    stopped_ = &stopped;
    nodes_ = 0;
    pathDraws_ = 0;
    stop_ = false;
    std::memset(history_, 0, sizeof history_);
    for (Frame& frame : frames_) frame.killers[0] = frame.killers[1] = Move{};
    if (++age_ == 0) {  // entries of earlier searches are never used, so that equal questions get equal answers
        std::fill(table_.begin(), table_.end(), Entry{});
        age_ = 1;
    }

    const Position& start = history.back();
    keys_.clear();
    const std::size_t reach = std::min(history.size() - 1, static_cast<std::size_t>(start.quietPlies()));
    for (std::size_t i = history.size() - 1 - reach; i < history.size(); ++i) keys_.push_back(history[i].key());
    rootKey_ = reach;
    keys_.resize(rootKey_ + static_cast<std::size_t>(maximumPly) + 3);
    frames_[0].position = start;

    Report report;
    const auto finished = [&] {
        report.nodes = nodes_;
        report.seconds = now() - startTime_;
        return report;
    };
    MoveList& list = frames_[0].moves;
    list.clear();
    start.legalMoves(list);
    if (list.empty()) {
        report.score = start.inCheck() ? -mateScore : 0;
        return finished();
    }
    report.score = evaluate(start);
    report.move = list[0];
    if (list.size() == 1) return finished();

    std::vector<RootMove> moves;
    orderMoves(0, Move{});
    for (int i = 0; i < list.size(); ++i) {
        const Move m = pickMove(0, i);
        RootMove entry{m, 0};
        if (limits.error > 0) {
            const std::uint64_t dice = scramble(scramble(limits.seed ^ start.key()) ^ m.raw());
            entry.bonus = static_cast<int>(dice % static_cast<std::uint64_t>(limits.error + 1));
        }
        moves.push_back(entry);
        // No level overlooks a mate in one move, however little time there is.
        Position after = start;
        after.play(m);
        ++nodes_;
        if (after.inCheck() && !after.hasLegalMove()) {
            report.move = m;
            report.score = mateScore - 1;
            report.depth = 1;
            return finished();
        }
    }
    report.move = moves.front().move;

    for (int depth = 1; depth <= limits_.depth; ++depth) {
        improveRoot(moves, depth, -infinite, report);
        if (stop_) break;
        report.depth = depth;
        const int mateDistance = mateScore - std::abs(report.score);
        if (isMateScore(report.score)) {
            if (!limits_.complete && report.score > 0) {
                // The way to the mate is right, but shortened lines may hide a quicker one. Look at everything below its length.
                limits_.complete = true;
                for (int shorter = 1; shorter <= std::min(mateDistance - 2, limits_.depth) && !stop_; shorter += 2)
                    if (improveRoot(moves, shorter, report.score, report)) break;
                break;
            }
            if (depth >= mateDistance) break;
        }
        // The next depth takes several times as long as all before; do not begin what cannot be finished.
        if (limits.seconds > 0 && now() - startTime_ > limits.seconds * 0.6) break;
    }
    return finished();
}

}  // namespace chess
