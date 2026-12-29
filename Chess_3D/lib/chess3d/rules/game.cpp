#include "chess3d/rules/game.hpp"

#include <algorithm>

namespace chess {

std::string_view resultText(Result result) {
    switch (result) {
        case Result::WhiteWins: return "1-0";
        case Result::BlackWins: return "0-1";
        case Result::Draw: return "1/2-1/2";
        case Result::Open: break;
    }
    return "*";
}

Game::Game(const Position& start) {
    positions_.push_back(start);
    judge();
}

void Game::finish(Ending ending, Result result) {
    ending_ = ending;
    result_ = result;
}

void Game::judge() {
    finish(Ending::None, Result::Open);
    const Position& now = position();
    // Mate comes first: it counts even if the same move completes 75 quiet moves.
    if (!now.hasLegalMove()) {
        if (now.inCheck())
            finish(Ending::Checkmate, now.turn() == Color::White ? Result::BlackWins : Result::WhiteWins);
        else
            finish(Ending::Stalemate, Result::Draw);
    } else if (now.isDead()) {
        finish(Ending::DeadPosition, Result::Draw);
    } else if (repetitions() >= 5) {
        finish(Ending::FivefoldRepetition, Result::Draw);
    } else if (now.quietPlies() >= 150) {
        finish(Ending::SeventyFiveMoves, Result::Draw);
    }
}

std::string Game::verdict() const {
    const std::string winner = result_ == Result::WhiteWins ? "White wins" : result_ == Result::BlackWins ? "Black wins" : "Draw";
    switch (ending_) {
        case Ending::None: return "";
        case Ending::Checkmate: return winner + ": checkmate";
        case Ending::Stalemate: return winner + ": stalemate";
        case Ending::DeadPosition: return winner + ": neither side can give mate";
        case Ending::FivefoldRepetition: return winner + ": fivefold repetition";
        case Ending::SeventyFiveMoves: return winner + ": 75 moves without capture or pawn move";
        case Ending::ThreefoldRepetition: return winner + ": threefold repetition";
        case Ending::FiftyMoves: return winner + ": 50 moves without capture or pawn move";
        case Ending::Agreement: return winner + ": agreed";
        case Ending::Resignation: return winner + ": resignation";
        case Ending::Recorded: return winner + ": result from the file";
    }
    return "";
}

bool Game::play(Move move) { return !over() && replay(move); }

bool Game::replay(Move move) {
    if (plyCount() >= maximumPlies || !position().isLegal(move)) return false;
    Ply ply;
    ply.move = move;
    ply.san = toSan(position(), move);
    // The same move as before keeps the rest of the moves that were taken back.
    if (!undone_.empty()) {
        if (undone_.back().move == move) {
            ply = std::move(undone_.back());
            undone_.pop_back();
        } else {
            undone_.clear();
        }
    }
    Position next = position();
    next.play(move);
    positions_.push_back(next);
    plies_.push_back(std::move(ply));
    judge();
    return true;
}

bool Game::undo() {
    if (plies_.empty()) return false;
    undone_.push_back(std::move(plies_.back()));
    plies_.pop_back();
    positions_.pop_back();
    judge();
    return true;
}

bool Game::redo() {
    if (undone_.empty() || over()) return false;
    return play(undone_.back().move);
}

int Game::repetitions() const {
    const Position& now = position();
    int found = 1;
    const int last = static_cast<int>(positions_.size()) - 1;
    const int reach = std::min(last, now.quietPlies());
    for (int back = 2; back <= reach; back += 2)
        if (positions_[static_cast<std::size_t>(last - back)].repeats(now)) ++found;
    return found;
}

Ending Game::claimable() const {
    if (over()) return Ending::None;
    if (repetitions() >= 3) return Ending::ThreefoldRepetition;
    if (position().quietPlies() >= 100) return Ending::FiftyMoves;
    return Ending::None;
}

bool Game::claimDraw() {
    const Ending claim = claimable();
    if (claim == Ending::None) return false;
    finish(claim, Result::Draw);
    return true;
}

void Game::agreeDraw() {
    if (!over()) finish(Ending::Agreement, Result::Draw);
}

void Game::resign(Color loser) {
    if (!over()) finish(Ending::Resignation, loser == Color::White ? Result::BlackWins : Result::WhiteWins);
}

void Game::setRecordedResult(Result result) {
    if (!over() && result != Result::Open) finish(Ending::Recorded, result);
}

void Game::annotate(std::string comment, std::vector<int> glyphs) {
    if (plies_.empty()) {
        openingComment = std::move(comment);
        return;
    }
    plies_.back().comment = std::move(comment);
    plies_.back().glyphs = std::move(glyphs);
}

std::string Game::tag(std::string_view name) const {
    for (const auto& [key, value] : tags)
        if (key == name) return value;
    return "";
}

void Game::setTag(std::string_view name, std::string value) {
    for (auto& [key, old] : tags) {
        if (key == name) {
            old = std::move(value);
            return;
        }
    }
    tags.emplace_back(std::string(name), std::move(value));
}

}  // namespace chess
