// A game between a person and the computer, or between two people, with everything the window needs to know, but without any window.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "chess3d/engine/thinker.hpp"
#include "chess3d/play/storage.hpp"
#include "chess3d/rules/game.hpp"

namespace play {

enum class Side { Ask, White, Black, Random };

struct Setup {
    chess::Game game;
    Side side = Side::Ask;
    bool twoPlayers = false;
    int level = chess::usualLevel;
    std::optional<double> seconds;  // replaces the time of the level
    std::uint64_t seed = 1;
    bool animate = true;
};

/// What a key or a button can ask for.
enum class Action {
    Undo,
    Redo,
    NewGame,
    Save,
    Open,
    Draw,
    Resign,
    Help,
    Quit,
    LevelDown,
    LevelUp,
    Cancel,   // Escape
    Confirm,  // Enter
};

/// The question that is open in the middle of the window.
enum class Dialog { None, Help, Quit, NewGame, Resign, Promotion, DrawOffer, Continue, Files };

/// A piece on its way. The rules already see it on its new square.
struct Flight {
    chess::Piece piece;
    chess::Square from = chess::noSquare;
    chess::Square to = chess::noSquare;
    chess::Piece captured;  // stands on `capturedOn` until the piece lands
    chess::Square capturedOn = chess::noSquare;
    double progress = 0;  // 0 at the start, 1 on the new square
};

/// Times are in seconds of any steady clock and must not go back.
class Session {
public:
    static constexpr double flightSeconds = 0.65;
    static constexpr double shortestAnswer = 0.3;  // the computer never moves sooner after the player
    static constexpr int pliesBetweenOffers = 20;

    Session(const Setup& setup, chess::Player& computer, Storage& storage);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    /// Offers the game that was running when the program ended the last time, if there is one.
    void offerRunningGame();

    // ---- what the player does
    void press(chess::Square square);
    void release(chess::Square square);
    void perform(Action action);
    void choosePromotion(chess::Kind kind);
    /// The answer to a question with yes and no.
    void answer(bool yes);
    void chooseFile(std::size_t number);
    void moveInList(int step);
    /// Moves the square marker of the keyboard; the first call makes it visible.
    void moveMarker(int files, int ranks);
    void openFile(const base::fs::path& path);

    /// Time goes on: takes the answer of the computer, moves the pieces that are on their way.
    void advance(double time);

    // ---- what the window shows
    const chess::Game& game() const { return game_; }
    Dialog dialog() const { return dialog_; }
    std::string question() const;
    /// Whose turn it is, or the result.
    std::string headline() const;
    /// The latest message. Empty if there is none.
    const std::string& notice() const { return notice_; }
    /// Replaces the message.
    void tell(std::string text) { notice_ = std::move(text); }
    chess::Square selected() const { return selected_; }
    chess::SquareSet targets() const { return targets_; }
    chess::Square marker() const { return marker_; }
    bool dragging() const { return dragging_; }
    std::vector<Flight> flights() const;
    /// The move of a pawn that waits for the choice of a piece.
    chess::Move promotion() const { return promotion_; }
    const std::vector<base::fs::path>& files() const { return files_; }
    std::size_t fileNumber() const { return fileNumber_; }
    std::optional<chess::Color> person() const { return person_; }
    bool twoPlayers() const { return setup_.twoPlayers; }
    bool thinking() const { return asked_; }
    double thinkingSeconds() const { return asked_ ? time_ - askedAt_ : 0; }
    int level() const { return setup_.level; }
    /// True as long as the picture changes by itself.
    bool animating() const { return !flying_.empty(); }
    /// Pieces that are missing on the board compared to the start, the most valuable first.
    std::vector<chess::Kind> captured(chess::Color color) const;
    /// White's pieces minus Black's in units of a pawn (3 for a knight or bishop, 5 for a rook, 9 for a queen).
    int materialBalance() const;

    bool wantsToEnd() const { return ended_; }
    /// The side from which the board should be seen now, once after each change.
    std::optional<chess::Color> takeViewChange();

private:
    struct Flying {
        Flight flight;
        double start = 0;
    };

    bool personsTurn() const;
    bool sideIsOpen() const;
    void chooseSide(chess::Color color);
    void select(chess::Square square);
    void clearSelection();
    void tryMove(chess::Square from, chess::Square to);
    void playMove(chess::Move move);
    void changed();
    void askComputer();
    void stopComputer();
    void takeAnswer(const chess::Report& report);
    void undo();
    void redo();
    void startNewGame();
    void loadGame(chess::Game game);
    void leaveOffer();
    void drawKey();
    bool computerAcceptsDraw();
    void save();
    void keep();

    Setup setup_;
    chess::Player& computer_;
    Storage& storage_;
    chess::Game game_;
    chess::Search adviser_{1};  // decides about draw offers

    std::optional<chess::Color> person_;  // empty while the side is not chosen, and with two players
    chess::Square selected_ = chess::noSquare;
    chess::SquareSet targets_ = 0;
    chess::Square marker_ = chess::noSquare;
    chess::Square pressed_ = chess::noSquare;
    bool wasSelected_ = false;  // the pressed piece was selected before
    bool dragging_ = false;
    chess::Move promotion_;
    Dialog dialog_ = Dialog::None;
    std::string notice_;
    std::vector<base::fs::path> files_;
    std::size_t fileNumber_ = 0;
    std::optional<chess::Game> offered_;

    double time_ = 0;
    std::vector<Flying> flying_;
    bool asked_ = false;
    double askedAt_ = 0;
    std::optional<chess::Report> held_;  // an answer that came too soon
    int lastOffer_ = -pliesBetweenOffers;
    std::optional<chess::Color> viewChange_;
    bool ended_ = false;
};

}  // namespace play
