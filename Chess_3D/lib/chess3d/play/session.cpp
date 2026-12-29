#include "chess3d/play/session.hpp"

#include <algorithm>
#include <cstdlib>

namespace play {

using chess::Color;
using chess::Kind;
using chess::Move;
using chess::noSquare;
using chess::Square;

namespace {

constexpr const char* personTag = "Chess3dPlayer";

std::string nameOf(Color c) { return c == Color::White ? "White" : "Black"; }

std::uint64_t scrambled(std::uint64_t z) {
    z = (z ^ (z >> 33)) * 0xff51afd7ed558ccdULL;
    z = (z ^ (z >> 33)) * 0xc4ceb9fe1a85ec53ULL;
    return z ^ (z >> 33);
}

int pawnsWorth(Kind k) {
    constexpr int worth[] = {1, 3, 3, 5, 9, 0, 0};
    return worth[index(k)];
}

}  // namespace

Session::Session(const Setup& setup, chess::Player& computer, Storage& storage)
    : setup_(setup), computer_(computer), storage_(storage), game_(setup.game) {
    const std::string tag = game_.tag(personTag);
    if (tag == "both") setup_.twoPlayers = true;
    if (setup_.twoPlayers) {
        viewChange_ = game_.start().turn();
    } else if (setup_.side == Side::White || (setup_.side == Side::Ask && tag == "white")) {
        chooseSide(Color::White);
    } else if (setup_.side == Side::Black || (setup_.side == Side::Ask && tag == "black")) {
        chooseSide(Color::Black);
    } else if (setup_.side == Side::Random) {
        chooseSide(scrambled(setup_.seed) & 1 ? Color::White : Color::Black);
    }
    changed();
}

Session::~Session() { computer_.withdraw(); }

void Session::offerRunningGame() {
    std::string notice;
    offered_ = storage_.takeRunningGame(notice);
    if (!notice.empty()) notice_ += (notice_.empty() ? "" : " ") + notice;
    if (offered_) dialog_ = Dialog::Continue;
}

bool Session::personsTurn() const {
    if (game_.over()) return false;
    return setup_.twoPlayers || (person_ && *person_ == game_.position().turn());
}

/// As long as nobody has moved, a click on a piece decides who plays what.
bool Session::sideIsOpen() const { return !setup_.twoPlayers && !game_.over() && (!person_ || (setup_.side == Side::Ask && game_.plyCount() == 0)); }

void Session::chooseSide(Color color) {
    if (person_ == color) return;
    person_ = color;
    viewChange_ = color;
}

std::optional<Color> Session::takeViewChange() {
    std::optional<Color> result;
    result.swap(viewChange_);
    return result;
}

void Session::clearSelection() {
    selected_ = noSquare;
    targets_ = 0;
    pressed_ = noSquare;
    dragging_ = false;
}

void Session::select(Square square) {
    selected_ = square;
    targets_ = 0;
    chess::MoveList list;
    game_.position().legalMoves(list);
    for (Move m : list)
        if (m.from() == square) targets_ |= chess::bit(m.to());
}

// ---------------------------------------------------------------- the player

void Session::press(Square square) {
    if (dialog_ != Dialog::None) return;
    pressed_ = noSquare;
    dragging_ = false;
    if (square == noSquare) {
        clearSelection();
        return;
    }
    if (selected_ != noSquare && (targets_ & chess::bit(square))) {
        tryMove(selected_, square);
        return;
    }
    const chess::Piece piece = game_.position().at(square);
    if (sideIsOpen() && piece && person_ != piece.color) {
        clearSelection();
        stopComputer();
        chooseSide(piece.color);
        changed();
        if (!personsTurn()) return;
    }
    if (!personsTurn() || !piece || piece.color != game_.position().turn()) {
        clearSelection();
        return;
    }
    wasSelected_ = selected_ == square;
    select(square);
    pressed_ = square;
    dragging_ = true;
}

void Session::release(Square square) {
    if (pressed_ == noSquare || dialog_ != Dialog::None) return;
    const Square from = pressed_;
    pressed_ = noSquare;
    dragging_ = false;
    if (square == from) {
        if (wasSelected_) clearSelection();
        return;
    }
    if (square != noSquare && (targets_ & chess::bit(square))) tryMove(from, square);
}

void Session::tryMove(Square from, Square to) {
    chess::MoveList list;
    game_.position().legalMoves(list);
    for (Move m : list) {
        if (m.from() != from || m.to() != to) continue;
        if (m.sort() == Move::Promotion) {
            promotion_ = m;
            dialog_ = Dialog::Promotion;
            clearSelection();
            return;
        }
        playMove(m);
        return;
    }
}

void Session::choosePromotion(Kind kind) {
    if (dialog_ != Dialog::Promotion || kind == Kind::Pawn || kind == Kind::King || kind == Kind::None) return;
    const Move move{promotion_.from(), promotion_.to(), Move::Promotion, kind};
    promotion_ = Move{};
    dialog_ = Dialog::None;
    playMove(move);
}

void Session::moveMarker(int files, int ranks) {
    if (dialog_ != Dialog::None) return;
    if (marker_ == noSquare) {
        marker_ = selected_ != noSquare ? selected_ : chess::makeSquare(4, person_ == Color::Black ? 6 : 1);
        return;
    }
    marker_ = chess::makeSquare(std::clamp(chess::fileOf(marker_) + files, 0, 7), std::clamp(chess::rankOf(marker_) + ranks, 0, 7));
}

void Session::perform(Action action) {
    if (dialog_ != Dialog::None) {
        // An open question comes first; only its own keys work.
        if (action == Action::Cancel) {
            leaveOffer();
            promotion_ = Move{};
            dialog_ = Dialog::None;
        } else if (action == Action::Confirm) {
            if (dialog_ == Dialog::Files)
                chooseFile(fileNumber_);
            else if (dialog_ == Dialog::Help)
                dialog_ = Dialog::None;
            else if (dialog_ != Dialog::Promotion)
                answer(true);
        } else if (action == Action::Help && dialog_ == Dialog::Help) {
            dialog_ = Dialog::None;
        }
        return;
    }
    notice_.clear();
    switch (action) {
        case Action::Undo: undo(); break;
        case Action::Redo: redo(); break;
        case Action::NewGame:
            // Moves are counted as in chess: one of White and one of Black together.
            if (!game_.over() && game_.plyCount() > 8)
                dialog_ = Dialog::NewGame;
            else
                startNewGame();
            break;
        case Action::Save: save(); break;
        case Action::Open:
            files_ = storage_.gameFiles();
            fileNumber_ = 0;
            if (files_.empty())
                notice_ = "There is no .pgn file in the current directory. A file can also be dropped on the window.";
            else
                dialog_ = Dialog::Files;
            break;
        case Action::Draw: drawKey(); break;
        case Action::Resign:
            if (game_.over())
                notice_ = "The game is over.";
            else if (!setup_.twoPlayers && !person_)
                notice_ = "The game has not begun.";
            else
                dialog_ = Dialog::Resign;
            break;
        case Action::Help: dialog_ = Dialog::Help; break;
        case Action::Quit: dialog_ = Dialog::Quit; break;
        case Action::LevelDown:
        case Action::LevelUp:
            setup_.level = std::clamp(setup_.level + (action == Action::LevelUp ? 1 : -1), chess::lowestLevel, chess::highestLevel);
            break;
        case Action::Cancel:
            if (selected_ != noSquare)
                clearSelection();
            else if (marker_ != noSquare)
                marker_ = noSquare;
            else
                dialog_ = Dialog::Quit;
            break;
        case Action::Confirm:
            if (marker_ != noSquare) {
                const Square square = marker_;
                press(square);
                release(square);
            }
            break;
    }
}

/// The game of the last time stays where it is and is offered again at the next start.
void Session::leaveOffer() {
    if (dialog_ != Dialog::Continue) return;
    storage_.releaseRunningGame();
    offered_.reset();
}

void Session::answer(bool yes) {
    const Dialog dialog = dialog_;
    if (dialog == Dialog::Promotion || dialog == Dialog::Files || dialog == Dialog::None) return;
    dialog_ = Dialog::None;
    switch (dialog) {
        case Dialog::Quit: ended_ = yes; break;
        case Dialog::NewGame:
            if (yes) startNewGame();
            break;
        case Dialog::Resign:
            if (yes) {
                stopComputer();
                clearSelection();
                game_.resign(setup_.twoPlayers ? game_.position().turn() : person_.value_or(Color::White));
                keep();
            }
            break;
        case Dialog::DrawOffer:
            if (yes) {
                game_.agreeDraw();
                clearSelection();
                keep();
            } else {
                notice_ = "The offer was declined.";
            }
            break;
        case Dialog::Continue:
            if (yes && offered_) {
                loadGame(std::move(*offered_));
            } else {
                storage_.dropRunningGame();
                keep();
            }
            offered_.reset();
            break;
        default: break;
    }
}

void Session::moveInList(int step) {
    if (dialog_ != Dialog::Files || files_.empty()) return;
    const auto last = static_cast<int>(files_.size()) - 1;
    fileNumber_ = static_cast<std::size_t>(std::clamp(static_cast<int>(fileNumber_) + step, 0, last));
}

void Session::chooseFile(std::size_t number) {
    if (dialog_ != Dialog::Files || number >= files_.size()) return;
    dialog_ = Dialog::None;
    const base::fs::path path = files_[number];
    openFile(path);
}

void Session::openFile(const base::fs::path& path) {
    std::string error;
    auto game = Storage::openGame(path, error);
    if (!game) {
        notice_ = path.filename().string() + " cannot be opened: " + error;
        return;
    }
    leaveOffer();
    promotion_ = Move{};
    dialog_ = Dialog::None;
    loadGame(std::move(*game));
    notice_ = path.filename().string() + " is open.";
}

// ---------------------------------------------------------------- the game

void Session::playMove(Move move) {
    clearSelection();
    const chess::Position before = game_.position();
    if (!game_.play(move)) {
        if (game_.plyCount() >= chess::Game::maximumPlies) notice_ = "The game is too long to go on. It can still be saved.";
        return;
    }
    notice_.clear();
    flying_.clear();
    if (setup_.animate) {
        Flight flight;
        flight.piece = before.at(move.from());
        flight.from = move.from();
        flight.to = move.to();
        if (before.isCapture(move)) {
            flight.capturedOn = move.sort() == Move::EnPassant ? chess::makeSquare(chess::fileOf(move.to()), chess::rankOf(move.from())) : move.to();
            flight.captured = before.at(flight.capturedOn);
        }
        flying_.push_back({flight, time_});
        if (move.sort() == Move::Castling) {
            const bool isShort = move.to() > move.from();
            Flight rook;
            rook.from = isShort ? move.to() + 1 : move.to() - 2;
            rook.to = isShort ? move.to() - 1 : move.to() + 1;
            rook.piece = before.at(rook.from);
            flying_.push_back({rook, time_});
        }
    }
    changed();
}

/// To be called after every change of the game or of the players: keeps the file up to date and lets the computer think if it is its turn.
void Session::changed() {
    if (!setup_.twoPlayers && person_) {
        const bool white = *person_ == Color::White;
        const std::string computer = "Computer, level " + std::to_string(setup_.level);
        // Names from a file stay; only our own ones follow the choice of the side and the level.
        const auto name = [&](const char* tag, const std::string& value) {
            const std::string old = game_.tag(tag);
            if (old.empty() || old == "?" || old == "Player" || old.rfind("Computer, level ", 0) == 0) game_.setTag(tag, value);
        };
        name("White", white ? "Player" : computer);
        name("Black", white ? computer : "Player");
        game_.setTag(personTag, white ? "white" : "black");
    } else if (setup_.twoPlayers) {
        game_.setTag(personTag, "both");
    }
    if (game_.tag("Date").empty()) {
        std::string day = base::today();
        std::replace(day.begin(), day.end(), '-', '.');
        game_.setTag("Date", day);
    }
    keep();
    if (!setup_.twoPlayers && person_ && !game_.over() && !personsTurn() && !asked_) askComputer();
}

void Session::keep() {
    if (dialog_ == Dialog::Continue) return;
    if (game_.over() || game_.plyCount() == 0) {
        storage_.dropRunningGame();
        return;
    }
    std::string notice;
    storage_.keepRunningGame(game_, notice);
    if (!notice.empty()) notice_ = notice;
}

void Session::askComputer() {
    chess::Limits limits = chess::levelLimits(setup_.level);
    if (setup_.seconds) limits.seconds = *setup_.seconds;
    limits.seed = scrambled(setup_.seed);
    // The same opening every time would be dull; strong levels vary only a little and only at the beginning.
    if (limits.error == 0 && game_.position().moveNumber() <= 4) limits.error = 12;
    asked_ = true;
    askedAt_ = time_;
    held_.reset();
    computer_.ask(game_.positions(), limits);
}

void Session::stopComputer() {
    if (asked_) computer_.withdraw();
    asked_ = false;
    held_.reset();
}

void Session::advance(double time) {
    time_ = std::max(time_, time);
    flying_.erase(std::remove_if(flying_.begin(), flying_.end(), [&](const Flying& f) { return time_ - f.start >= flightSeconds; }),
                  flying_.end());
    if (!asked_) return;
    if (!held_) held_ = computer_.answer();
    // The player should see his own piece land before the next one starts.
    if (held_ && dialog_ != Dialog::Continue && flying_.empty() && time_ - askedAt_ >= shortestAnswer) {
        const chess::Report report = *held_;
        held_.reset();
        asked_ = false;
        takeAnswer(report);
    }
}

void Session::takeAnswer(const chess::Report& report) {
    // Whoever does not stand better claims the draw he can have.
    if (game_.claimable() != chess::Ending::None && report.score <= 0) {
        game_.claimDraw();
        keep();
        return;
    }
    playMove(report.move);
    if (game_.claimable() != chess::Ending::None && report.score <= 0) {
        game_.claimDraw();
        keep();
    }
}

void Session::undo() {
    if (game_.plyCount() == 0) {
        if (!game_.over()) {
            notice_ = "There is no move to take back.";
            return;
        }
        game_.reopen();
    }
    stopComputer();
    clearSelection();
    flying_.clear();
    game_.undo();
    if (!setup_.twoPlayers)
        while (person_ && game_.position().turn() != *person_ && game_.undo()) {}
    // Back at the start with the computer to move: let the player decide again, or it would open at once.
    if (!setup_.twoPlayers && game_.plyCount() == 0 && person_ && !personsTurn()) person_.reset();
    changed();
}

void Session::redo() {
    if (!game_.canRedo()) {
        notice_ = "There is no move to make again.";
        return;
    }
    stopComputer();
    clearSelection();
    flying_.clear();
    if (!setup_.twoPlayers && !person_) chooseSide(chess::opposite(game_.position().turn()));
    game_.redo();
    if (!setup_.twoPlayers)
        while (person_ && game_.position().turn() != *person_ && game_.redo()) {}
    changed();
}

void Session::startNewGame() {
    stopComputer();
    clearSelection();
    flying_.clear();
    marker_ = noSquare;
    lastOffer_ = -pliesBetweenOffers;
    game_ = chess::Game{};
    person_.reset();
    setup_.seed = scrambled(setup_.seed + 1);
    if (!setup_.twoPlayers) {
        if (setup_.side == Side::White) chooseSide(Color::White);
        if (setup_.side == Side::Black) chooseSide(Color::Black);
        if (setup_.side == Side::Random) chooseSide(scrambled(setup_.seed) & 1 ? Color::White : Color::Black);
    }
    changed();
}

void Session::loadGame(chess::Game game) {
    stopComputer();
    clearSelection();
    flying_.clear();
    marker_ = noSquare;
    lastOffer_ = -pliesBetweenOffers;
    game_ = std::move(game);
    person_.reset();
    const std::string tag = game_.tag(personTag);
    setup_.twoPlayers = tag == "both";
    if (tag == "white") chooseSide(Color::White);
    if (tag == "black") chooseSide(Color::Black);
    changed();
}

void Session::drawKey() {
    if (game_.over()) {
        notice_ = "The game is over.";
    } else if (!setup_.twoPlayers && !personsTurn()) {
        notice_ = "A draw can be claimed or offered when it is your turn.";
    } else if (game_.claimDraw()) {
        clearSelection();
        keep();
    } else if (setup_.twoPlayers) {
        dialog_ = Dialog::DrawOffer;
    } else if (game_.plyCount() - lastOffer_ < pliesBetweenOffers) {
        notice_ = "The next draw offer is possible 10 moves after the last one.";
    } else {
        lastOffer_ = game_.plyCount();
        if (computerAcceptsDraw()) {
            game_.agreeDraw();
            clearSelection();
            keep();
        } else {
            notice_ = "The computer declines the draw.";
        }
    }
}

bool Session::computerAcceptsDraw() {
    chess::Limits limits;
    limits.depth = 6;
    limits.nodes = 30000;  // a few hundredths of a second
    // The value is seen from the player's side, who is to move.
    return adviser_.run(game_.positions(), limits).score >= 0;
}

void Session::save() {
    std::string notice;
    const std::string path = storage_.saveCopy(game_, notice);
    notice_ = path.empty() ? notice : "Saved as " + path;
}

// ---------------------------------------------------------------- what the window shows

std::string Session::headline() const {
    if (game_.over()) return game_.verdict();
    if (game_.plyCount() >= chess::Game::maximumPlies) return "The game is too long to go on";
    const Color turn = game_.position().turn();
    const std::string check = game_.position().inCheck() ? ", check" : "";
    if (setup_.twoPlayers) return nameOf(turn) + " to move" + check;
    if (!person_) return "Click a piece of your colour";
    if (personsTurn()) return "Your move (" + nameOf(turn) + ")" + check;
    return "Thinking";
}

std::string Session::question() const {
    switch (dialog_) {
        case Dialog::Quit: return "Quit the program?";
        case Dialog::NewGame: return "Give up this game and start a new one?";
        case Dialog::Resign: return "Resign this game?";
        case Dialog::DrawOffer: return nameOf(chess::opposite(game_.position().turn())) + ": accept the offer of a draw?";
        case Dialog::Continue: return "Continue the game of the last time?";
        case Dialog::Promotion: return "The pawn becomes a";
        case Dialog::Files: return "Open a game";
        case Dialog::Help: return "Help";
        case Dialog::None: break;
    }
    return "";
}

std::vector<Flight> Session::flights() const {
    std::vector<Flight> result;
    for (const Flying& f : flying_) {
        result.push_back(f.flight);
        result.back().progress = std::clamp((time_ - f.start) / flightSeconds, 0.0, 1.0);
    }
    return result;
}

std::vector<Kind> Session::captured(Color color) const {
    // Count what was really taken; a pawn that became a queen is not a captured pawn.
    std::vector<Kind> result;
    const auto& positions = game_.positions();
    for (std::size_t i = 0; i < game_.plies().size(); ++i) {
        const Move m = game_.plies()[i].move;
        if (!positions[i].isCapture(m) || positions[i].turn() == color) continue;
        result.push_back(m.sort() == Move::EnPassant ? Kind::Pawn : positions[i].at(m.to()).kind);
    }
    std::sort(result.begin(), result.end(), [](Kind a, Kind b) { return index(a) > index(b); });
    return result;
}

int Session::materialBalance() const {
    int balance = 0;
    for (int k = 0; k < 6; ++k) {
        const Kind kind = static_cast<Kind>(k);
        balance += pawnsWorth(kind) *
                   (chess::count(game_.position().pieces(Color::White, kind)) - chess::count(game_.position().pieces(Color::Black, kind)));
    }
    return balance;
}

}  // namespace play
