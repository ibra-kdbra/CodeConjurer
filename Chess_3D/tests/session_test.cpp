#include <algorithm>
#include <fstream>

#include "chess3d/play/session.hpp"
#include "helpers.hpp"

using namespace play;
using chess::Color;
using chess::Ending;
using chess::Kind;
using chess::Move;
using chess::noSquare;
using chess::Square;

namespace {

/// A computer that plays what the test tells it.
class Puppet : public chess::Player {
public:
    void ask(std::vector<chess::Position> history, chess::Limits limits) override {
        asked.push_back(std::move(history));
        lastLimits = limits;
        ++questions;
        waiting = true;
    }
    void withdraw() override {
        waiting = false;
        ready.reset();
        ++withdrawals;
    }
    std::optional<chess::Report> answer() override {
        std::optional<chess::Report> result;
        result.swap(ready);
        if (result) waiting = false;
        return result;
    }
    void reply(const std::string& move, int score = 0) {
        CHECK(waiting);
        chess::Report report;
        report.move = moveOf(asked.back().back(), move);
        report.score = score;
        CHECK(report.move);
        ready = report;
    }

    std::vector<std::vector<chess::Position>> asked;
    chess::Limits lastLimits;
    std::optional<chess::Report> ready;
    bool waiting = false;
    int questions = 0;
    int withdrawals = 0;
};

Square squareOf(const std::string& name) { return chess::makeSquare(name[0] - 'a', name[1] - '1'); }

/// A session with everything it needs, and a clock that the test moves on.
struct Table {
    explicit Table(const Setup& setup = {}) : storage({}, directory.path() / "state", directory.path()), session(setup, puppet, storage) { session.advance(time); }

    void wait(double seconds) { session.advance(time += seconds); }
    void click(const std::string& square) {
        session.press(squareOf(square));
        session.release(squareOf(square));
    }
    void move(const std::string& from, const std::string& to) {
        click(from);
        click(to);
    }
    /// The computer answers, and its piece arrives.
    void computer(const std::string& move, int score = 0) {
        puppet.reply(move, score);
        wait(1);
        wait(1);
    }
    std::string fen() const { return session.game().position().fen(); }

    TemporaryDirectory directory;
    Puppet puppet;
    Storage storage;
    Session session;
    double time = 10;
};

Setup position(const std::string& fen, Side side = Side::White) {
    Setup setup;
    setup.game = chess::Game(fromFen(fen));
    setup.side = side;
    return setup;
}

const std::string start = chess::Position{}.fen();

}  // namespace

TEST(session, first_click_decides_the_side) {
    Table t;
    CHECK(!t.session.person());
    CHECK_EQUAL(t.puppet.questions, 0);
    t.click("e4");  // an empty square decides nothing
    CHECK(!t.session.person());
    t.click("e2");
    CHECK(t.session.person() == Color::White);
    CHECK(t.session.takeViewChange() == Color::White);
    CHECK(!t.session.takeViewChange());
    CHECK_EQUAL(t.session.selected(), squareOf("e2"));  // the same click selects
    CHECK_EQUAL(t.session.targets(), chess::bit(squareOf("e3")) | chess::bit(squareOf("e4")));
    // A change of mind before the first move.
    t.click("d7");
    CHECK(t.session.person() == Color::Black);
    CHECK(t.session.takeViewChange() == Color::Black);
    CHECK(t.session.thinking());
    CHECK_EQUAL(t.puppet.questions, 1);
    CHECK_EQUAL(t.session.selected(), noSquare);
    t.click("a2");
    CHECK(t.session.person() == Color::White);
    CHECK(!t.session.thinking() && !t.puppet.waiting);
    t.click("a7");
    CHECK_EQUAL(t.puppet.questions, 2);
    t.computer("e4");
    CHECK_EQUAL(t.session.game().plyCount(), 1);
    // Now the choice is final.
    t.click("a2");
    CHECK(t.session.person() == Color::Black);
    CHECK_EQUAL(t.session.selected(), noSquare);
    t.move("e7", "e5");
    CHECK_EQUAL(t.session.game().plyCount(), 2);
}

TEST(session, selecting_and_moving) {
    Setup setup;
    setup.side = Side::White;
    Table t(setup);
    t.click("e2");
    t.click("e2");  // a second click removes the selection
    CHECK_EQUAL(t.session.selected(), noSquare);
    t.click("e2");
    t.click("d2");  // another own piece
    CHECK_EQUAL(t.session.selected(), squareOf("d2"));
    t.click("e5");  // not a target
    CHECK_EQUAL(t.session.selected(), noSquare);
    t.session.press(noSquare);
    t.click("e7");  // not ours
    CHECK_EQUAL(t.session.selected(), noSquare);
    t.move("g1", "f3");
    CHECK_EQUAL(t.session.game().plies().back().san, "Nf3");
    CHECK(t.session.thinking() && t.session.animating());
    CHECK_EQUAL(t.session.flights().size(), 1U);
    CHECK_EQUAL(t.session.headline(), "Thinking");
    t.move("e2", "e4");  // not our turn
    CHECK_EQUAL(t.session.game().plyCount(), 1);
}

TEST(session, dragging) {
    Setup setup;
    setup.side = Side::White;
    Table t(setup);
    t.session.press(squareOf("e2"));
    CHECK(t.session.dragging());
    t.session.release(squareOf("e4"));
    CHECK_EQUAL(t.session.game().plyCount(), 1);
    CHECK(!t.session.dragging());
    t.computer("e5");
    t.session.press(squareOf("g1"));
    t.session.release(squareOf("g4"));  // not possible: the piece goes back and stays selected
    CHECK_EQUAL(t.session.game().plyCount(), 2);
    CHECK_EQUAL(t.session.selected(), squareOf("g1"));
    t.session.press(squareOf("g1"));
    t.session.release(noSquare);  // outside the board
    CHECK_EQUAL(t.session.game().plyCount(), 2);
}

TEST(session, keyboard_marker) {
    Table t;
    t.session.moveMarker(1, 0);  // the first key only shows it
    CHECK_EQUAL(t.session.marker(), squareOf("e2"));
    t.session.moveMarker(-1, 0);
    t.session.perform(Action::Confirm);
    CHECK(t.session.person() == Color::White);
    CHECK_EQUAL(t.session.selected(), squareOf("d2"));
    t.session.moveMarker(0, 1);
    t.session.moveMarker(0, 1);
    t.session.perform(Action::Confirm);
    CHECK_EQUAL(t.session.game().plies().back().san, "d4");
    for (int i = 0; i < 20; ++i) t.session.moveMarker(1, 1);
    CHECK_EQUAL(t.session.marker(), squareOf("h8"));
    t.session.perform(Action::Cancel);
    CHECK_EQUAL(t.session.marker(), noSquare);
    CHECK(t.session.dialog() == Dialog::None);
}

TEST(session, computer_moves_not_too_soon_and_after_the_piece_has_landed) {
    Setup setup;
    setup.side = Side::White;
    Table t(setup);
    t.move("e2", "e4");
    t.puppet.reply("e5");
    t.wait(0.1);
    CHECK_EQUAL(t.session.game().plyCount(), 1);
    CHECK(t.session.thinking());
    t.wait(0.3);
    CHECK_EQUAL(t.session.game().plyCount(), 1);  // the white pawn is still on its way
    t.wait(0.3);
    CHECK_EQUAL(t.session.game().plyCount(), 2);
    Setup still = setup;
    still.animate = false;
    Table u(still);
    u.move("e2", "e4");
    CHECK(!u.session.animating());
    u.puppet.reply("e5");
    u.wait(0.25);
    CHECK_EQUAL(u.session.game().plyCount(), 1);
    u.wait(0.1);
    CHECK_EQUAL(u.session.game().plyCount(), 2);
}

TEST(session, undo_and_redo) {
    Setup setup;
    setup.side = Side::White;
    Table t(setup);
    t.session.perform(Action::Undo);
    CHECK(!t.session.notice().empty());
    t.move("e2", "e4");
    t.computer("e5");
    t.move("g1", "f3");
    t.computer("Nc6");
    t.session.perform(Action::Undo);
    CHECK_EQUAL(t.session.game().plyCount(), 2);
    CHECK(!t.session.thinking());
    t.session.perform(Action::Undo);
    CHECK_EQUAL(t.fen(), start);
    t.session.perform(Action::Redo);
    t.session.perform(Action::Redo);
    CHECK_EQUAL(t.session.game().plyCount(), 4);
    t.session.perform(Action::Undo);
    t.move("f1", "c4");  // another move: the old ones are gone
    t.computer("Nf6");
    t.session.perform(Action::Redo);
    CHECK_EQUAL(t.session.game().plyCount(), 4);
    CHECK_EQUAL(t.session.game().plies()[2].san, "Bc4");
}

TEST(session, undo_while_the_computer_thinks) {
    Setup setup;
    setup.side = Side::White;
    Table t(setup);
    t.move("e2", "e4");
    t.puppet.reply("e5");  // the answer is there already, but not taken
    t.session.perform(Action::Undo);
    CHECK(!t.session.thinking() && !t.puppet.waiting);
    t.wait(5);
    CHECK_EQUAL(t.fen(), start);
    CHECK_EQUAL(t.session.headline(), "Your move (White)");
}

TEST(session, undo_to_the_start_as_black_lets_choose_again) {
    Setup setup;
    Table t(setup);
    t.click("e7");
    t.computer("e4");
    t.move("e7", "e5");
    t.computer("Nf3");
    t.session.perform(Action::Undo);
    CHECK_EQUAL(t.session.game().plyCount(), 1);
    t.session.perform(Action::Undo);
    CHECK_EQUAL(t.fen(), start);
    CHECK(!t.session.person() && !t.session.thinking());
    CHECK_EQUAL(t.session.headline(), "Click a piece of your colour");
    t.session.perform(Action::Redo);
    CHECK(t.session.person() == Color::Black);
    CHECK_EQUAL(t.session.game().plyCount(), 1);
    CHECK(!t.session.thinking());
}

TEST(session, undo_and_new_game_after_a_win_of_the_player) {
    Table t(position("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1"));
    t.move("d1", "d8");
    CHECK(t.session.game().ending() == Ending::Checkmate);
    CHECK_EQUAL(t.session.headline(), "White wins: checkmate");
    CHECK(!t.session.thinking());
    t.session.perform(Action::Undo);
    CHECK(!t.session.game().over());
    CHECK_EQUAL(t.fen(), "6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1");
    t.move("d1", "d8");
    t.session.perform(Action::NewGame);
    CHECK(t.session.dialog() == Dialog::None);
    CHECK_EQUAL(t.fen(), start);
    t.move("e2", "e4");
    CHECK(t.session.thinking());
}

TEST(session, undo_after_a_loss) {
    Setup setup;
    setup.side = Side::White;
    Table t(setup);
    t.move("f2", "f3");
    t.computer("e5");
    t.move("g2", "g4");
    t.computer("Qh4#");
    CHECK_EQUAL(t.session.headline(), "Black wins: checkmate");
    t.session.perform(Action::Undo);
    CHECK_EQUAL(t.session.game().plyCount(), 2);
    CHECK(!t.session.game().over());
}

TEST(session, promotion_choice) {
    const struct {
        Kind kind;
        const char* san;
    } rows[] = {{Kind::Queen, "a8=Q"}, {Kind::Rook, "a8=R"}, {Kind::Bishop, "a8=B"}, {Kind::Knight, "a8=N"}};
    for (const auto& row : rows) {
        Table t(position("8/P5k1/8/8/8/6p1/8/K7 w - - 0 1"));
        t.move("a7", "a8");
        CHECK(t.session.dialog() == Dialog::Promotion);
        CHECK_EQUAL(t.session.game().plyCount(), 0);
        CHECK(t.session.promotion());
        t.session.choosePromotion(Kind::King);
        t.session.choosePromotion(Kind::Pawn);
        CHECK(t.session.dialog() == Dialog::Promotion);
        t.session.choosePromotion(row.kind);
        CHECK_EQUAL(t.session.game().plies().back().san, row.san);
        CHECK(t.session.dialog() == Dialog::None);
        CHECK(t.session.thinking());
    }
    Table t(position("8/P5k1/8/8/8/6p1/8/K7 w - - 0 1"));
    t.move("a7", "a8");
    t.session.perform(Action::Confirm);  // Enter chooses nothing
    CHECK(t.session.dialog() == Dialog::Promotion);
    t.session.perform(Action::Cancel);
    CHECK(t.session.dialog() == Dialog::None);
    CHECK(!t.session.promotion());
    CHECK_EQUAL(t.session.game().plyCount(), 0);
    t.move("a1", "b1");
    CHECK_EQUAL(t.session.game().plies().back().san, "Kb1");
}

TEST(session, the_computer_gets_the_piece_it_wants) {
    Table t(position("K7/2k5/8/8/8/8/6p1/8 b - - 0 1", Side::White));
    CHECK(t.session.thinking());
    t.computer("g1=R", 900);
    CHECK(t.session.game().position().at(squareOf("g1")) == (chess::Piece{Kind::Rook, Color::Black}));
    CHECK(!t.session.game().over());
}

TEST(session, castling_moves_two_pieces) {
    Table t(position("4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1"));
    t.move("e1", "c1");
    const auto flights = t.session.flights();
    CHECK_EQUAL(flights.size(), 2U);
    CHECK_EQUAL(flights[1].from, squareOf("a1"));
    CHECK_EQUAL(flights[1].to, squareOf("d1"));
}

TEST(session, en_passant_shows_the_captured_pawn) {
    Table t(position("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"));
    t.move("e5", "d6");
    CHECK_EQUAL(t.session.flights().at(0).capturedOn, squareOf("d5"));
    CHECK(t.session.captured(Color::Black) == std::vector<Kind>{Kind::Pawn});
    CHECK(t.session.captured(Color::White).empty());
    CHECK_EQUAL(t.session.materialBalance(), 1);
}

TEST(session, new_game_asks_after_four_moves) {
    Setup setup;
    setup.twoPlayers = true;
    Table t(setup);
    t.move("e2", "e4");
    t.move("e7", "e5");
    t.move("g1", "f3");
    t.move("b8", "c6");
    t.move("f1", "c4");
    t.move("f8", "c5");
    t.move("e1", "g1");
    t.move("g8", "f6");
    CHECK_EQUAL(t.session.game().plyCount(), 8);
    t.session.perform(Action::NewGame);
    CHECK_EQUAL(t.session.game().plyCount(), 0);
    CHECK(t.session.game().canRedo() == false);
    for (const char* m : {"e2e4", "e7e5", "g1f3", "b8c6", "f1c4", "f8c5", "e1g1", "g8f6", "d2d3"}) t.move(std::string(m, 2), std::string(m + 2, 2));
    t.session.perform(Action::NewGame);
    CHECK(t.session.dialog() == Dialog::NewGame);
    CHECK(!t.session.question().empty());
    t.click("d7");  // nothing else works while a question is open
    CHECK_EQUAL(t.session.selected(), noSquare);
    t.session.answer(false);
    CHECK_EQUAL(t.session.game().plyCount(), 9);
    t.session.perform(Action::NewGame);
    t.session.answer(true);
    CHECK_EQUAL(t.session.game().plyCount(), 0);
}

TEST(session, new_game_while_the_computer_thinks) {
    Setup setup;
    setup.side = Side::Black;
    Table t(setup);
    CHECK(t.session.thinking());
    t.session.perform(Action::NewGame);
    CHECK_EQUAL(t.puppet.questions, 2);
    CHECK(t.session.thinking());
    t.computer("d4");
    CHECK_EQUAL(t.session.game().plyCount(), 1);
}

TEST(session, two_players) {
    Setup setup;
    setup.twoPlayers = true;
    Table t(setup);
    CHECK_EQUAL(t.session.headline(), "White to move");
    t.move("e2", "e4");
    CHECK_EQUAL(t.session.headline(), "Black to move");
    t.move("e7", "e5");
    CHECK_EQUAL(t.puppet.questions, 0);
    t.session.perform(Action::Undo);
    CHECK_EQUAL(t.session.game().plyCount(), 1);  // one move only
    t.session.perform(Action::Draw);
    CHECK(t.session.dialog() == Dialog::DrawOffer);
    t.session.answer(false);
    CHECK(!t.session.game().over());
    t.session.perform(Action::Draw);
    t.session.answer(true);
    CHECK_EQUAL(t.session.headline(), "Draw: agreed");
    t.session.perform(Action::Undo);
    t.move("e2", "e4");
    t.session.perform(Action::Resign);
    t.session.answer(true);
    CHECK_EQUAL(t.session.headline(), "White wins: resignation");
}

TEST(session, resignation) {
    Setup setup;
    setup.side = Side::White;
    Table t(setup);
    t.move("e2", "e4");
    t.session.perform(Action::Resign);  // also while the computer thinks
    CHECK(t.session.dialog() == Dialog::Resign);
    t.session.answer(true);
    CHECK_EQUAL(t.session.headline(), "Black wins: resignation");
    CHECK(!t.session.thinking() && !t.puppet.waiting);
    t.session.perform(Action::Resign);
    CHECK(t.session.dialog() == Dialog::None);
    t.session.perform(Action::Undo);
    CHECK(!t.session.game().over());
}

TEST(session, draws) {
    Setup setup;
    setup.side = Side::White;
    Table t(setup);
    for (int i = 0; i < 2; ++i) {
        t.move("b1", "c3");
        t.computer("Nc6", 50);
        t.move("c3", "b1");
        t.computer("Nb8", 50);  // it stands better and does not claim
    }
    CHECK(t.session.game().claimable() == Ending::ThreefoldRepetition);
    CHECK(!t.session.game().over());
    t.session.perform(Action::Draw);
    CHECK_EQUAL(t.session.headline(), "Draw: threefold repetition");
    t.session.perform(Action::Undo);
    CHECK_EQUAL(t.session.game().plyCount(), 6);

    // The computer claims when it does not stand better.
    Table u(setup);
    for (int i = 0; i < 2; ++i) {
        u.move("b1", "c3");
        u.computer("Nc6", -10);
        u.move("c3", "b1");
        u.computer("Nb8", -10);
    }
    CHECK_EQUAL(u.session.headline(), "Draw: threefold repetition");

    Table dead(position("8/8/4k3/8/8/4Kp2/8/8 w - - 0 1"));
    dead.move("e3", "f3");
    CHECK(dead.session.game().ending() == Ending::DeadPosition);
    CHECK(!dead.session.thinking());

    Table fifty(position("7k/8/6K1/8/8/8/8/R7 w - - 99 90"));
    fifty.move("a1", "a2");
    fifty.computer("Kg8", -900);
    CHECK_EQUAL(fifty.session.headline(), "Draw: 50 moves without capture or pawn move");

    Table stalemate(position("7k/8/4Q3/8/8/8/8/K7 w - - 0 1"));
    stalemate.move("e6", "f7");
    CHECK_EQUAL(stalemate.session.headline(), "Draw: stalemate");
}

TEST(session, draw_offers) {
    Table better(position("4k3/8/8/8/8/8/8/Q3K3 w - - 0 1"));
    better.session.perform(Action::Draw);
    CHECK_EQUAL(better.session.headline(), "Draw: agreed");
    Table worse(position("q3k3/8/8/8/8/8/8/4K3 w - - 0 1"));
    worse.session.perform(Action::Draw);
    CHECK(!worse.session.game().over());
    CHECK_EQUAL(worse.session.notice(), "The computer declines the draw.");
    worse.session.perform(Action::Draw);
    CHECK_EQUAL(worse.session.notice(), "The next draw offer is possible 10 moves after the last one.");
}

TEST(session, escape) {
    Setup setup;
    setup.side = Side::White;
    Table t(setup);
    t.session.perform(Action::Help);
    CHECK(t.session.dialog() == Dialog::Help);
    t.session.perform(Action::Cancel);
    t.click("e2");
    t.session.perform(Action::Cancel);
    CHECK_EQUAL(t.session.selected(), noSquare);
    CHECK(t.session.dialog() == Dialog::None);
    t.session.perform(Action::Cancel);
    CHECK(t.session.dialog() == Dialog::Quit);
    t.session.perform(Action::Cancel);
    CHECK(!t.session.wantsToEnd());
    t.session.perform(Action::Quit);
    t.session.answer(true);
    CHECK(t.session.wantsToEnd());
}

TEST(session, level_and_time) {
    Setup setup;
    setup.side = Side::White;
    setup.level = 9;
    Table t(setup);
    t.move("e2", "e4");
    CHECK_EQUAL(t.puppet.lastLimits.depth, chess::levelLimits(9).depth);
    CHECK_EQUAL(t.puppet.lastLimits.seconds, chess::levelLimits(9).seconds);
    t.computer("e5");
    for (int i = 0; i < 20; ++i) t.session.perform(Action::LevelUp);
    CHECK_EQUAL(t.session.level(), 10);
    for (int i = 0; i < 20; ++i) t.session.perform(Action::LevelDown);
    CHECK_EQUAL(t.session.level(), 1);
    t.move("d2", "d4");
    CHECK_EQUAL(t.puppet.lastLimits.depth, chess::levelLimits(1).depth);
    setup.seconds = 0.5;
    Table u(setup);
    u.move("e2", "e4");
    CHECK_EQUAL(u.puppet.lastLimits.seconds, 0.5);
}

TEST(session, random_side) {
    int white = 0;
    for (std::uint64_t seed = 0; seed < 40; ++seed) {
        Setup setup;
        setup.side = Side::Random;
        setup.seed = seed;
        Table t(setup);
        CHECK(t.session.person().has_value());
        white += t.session.person() == Color::White ? 1 : 0;
    }
    CHECK(white > 8 && white < 32);
}

TEST(session, running_game_is_offered_again) {
    TemporaryDirectory directory;
    Puppet puppet;
    std::string fen;
    {
        Storage storage({}, directory.path(), {});
        Setup setup;
        setup.side = Side::Black;
        Session session(setup, puppet, storage);
        session.advance(1);
        puppet.reply("e4");
        session.advance(5);
        session.advance(6);
        session.press(squareOf("c7"));
        session.press(squareOf("c5"));
        fen = session.game().position().fen();
        CHECK_EQUAL(session.game().plyCount(), 2);
    }
    for (const char* choice : {"later", "yes", "no", "nothing left"}) {
        Storage storage({}, directory.path(), {});
        Puppet other;
        Session session({}, other, storage);
        session.offerRunningGame();
        const std::string what = choice;
        CHECK((session.dialog() == Dialog::Continue) == (what != "nothing left"));
        if (what == "later") session.perform(Action::Cancel);
        if (what == "no") session.answer(false);
        if (what == "yes") {
            session.answer(true);
            CHECK_EQUAL(session.game().position().fen(), fen);
            CHECK(session.person() == Color::Black);
            CHECK(session.thinking());
            CHECK_EQUAL(session.game().tag("Black"), "Player");
        } else {
            CHECK_EQUAL(session.game().plyCount(), 0);
        }
    }
}

TEST(session, opening_a_file_does_not_replace_the_offered_game) {
    TemporaryDirectory directory;
    std::ofstream(directory.path() / "game-1.pgn") << "1. e4 e5 2. Nf3 *\n";
    std::ofstream(directory.path() / "other.pgn") << "1. d4 *\n";
    {
        Storage storage({}, directory.path(), {});
        Puppet puppet;
        Session session({}, puppet, storage);
        session.offerRunningGame();
        CHECK(session.dialog() == Dialog::Continue);
        session.openFile(directory.path() / "missing.pgn");
        CHECK(session.dialog() == Dialog::Continue);  // still the question
        session.openFile(directory.path() / "other.pgn");
        CHECK(session.dialog() == Dialog::None);
        CHECK_EQUAL(session.game().plyCount(), 1);
    }
    std::string error;
    CHECK_EQUAL(Storage::openGame(directory.path() / "game-1.pgn", error)->plyCount(), 3);
    CHECK_EQUAL(Storage::openGame(directory.path() / "game-2.pgn", error)->plyCount(), 1);
}

TEST(session, a_damaged_game_does_not_hide_an_earlier_message) {
    TemporaryDirectory directory;
    std::ofstream(directory.path() / "game-1.pgn") << "1. e4 e5 2. Ke3 *\n";
    Storage storage({}, directory.path(), {});
    Puppet puppet;
    Session session({}, puppet, storage);
    session.tell("The settings are damaged.");
    session.offerRunningGame();
    CHECK(session.dialog() == Dialog::None);
    CHECK_EQUAL(session.notice().rfind("The settings are damaged. The game of the last time is damaged", 0), 0U);
}

TEST(session, finished_games_are_not_offered) {
    TemporaryDirectory directory;
    {
        Storage storage({}, directory.path(), {});
        Puppet puppet;
        Session session(position("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1"), puppet, storage);
        session.press(squareOf("g1"));
        session.press(squareOf("f1"));
        session.advance(1);
        session.perform(Action::Undo);
        session.press(squareOf("d1"));
        session.press(squareOf("d8"));
        CHECK(session.game().over());
    }
    Storage storage({}, directory.path(), {});
    Puppet puppet;
    Session session({}, puppet, storage);
    session.offerRunningGame();
    CHECK(session.dialog() == Dialog::None);
}

TEST(session, save_and_open) {
    Setup setup;
    setup.side = Side::White;
    Table t(setup);
    t.session.perform(Action::Open);
    CHECK(t.session.dialog() == Dialog::None && !t.session.notice().empty());
    t.move("e2", "e4");
    t.session.perform(Action::Save);  // also while the computer thinks
    CHECK(t.session.notice().rfind("Saved as " + t.directory.path().string(), 0) == 0);
    t.computer("e5");
    t.session.perform(Action::Open);
    CHECK(t.session.dialog() == Dialog::Files);
    CHECK_EQUAL(t.session.files().size(), 1U);
    t.session.moveInList(5);
    CHECK_EQUAL(t.session.fileNumber(), 0U);
    t.session.perform(Action::Confirm);
    CHECK_EQUAL(t.session.game().plyCount(), 1);
    CHECK(t.session.person() == Color::White);
    CHECK(t.session.thinking());
    t.session.openFile(t.directory.path() / "missing.pgn");
    CHECK(t.session.notice().find("missing.pgn cannot be opened") == 0);
    CHECK_EQUAL(t.session.game().plyCount(), 1);
}

TEST(session, opened_games_keep_their_names_and_tags) {
    TemporaryDirectory directory;
    std::ofstream(directory.path() / "a.pgn") << "[White \"Ada\"]\n[Black \"Bob\"]\n[Opening \"Something\"]\n\n1. e4 {good} e5 *\n";
    std::string error;
    Setup setup;
    setup.game = *Storage::openGame(directory.path() / "a.pgn", error);
    Table t(setup);
    CHECK(!t.session.person());  // whoever clicks a white piece plays White
    t.click("g1");
    CHECK(t.session.person() == Color::White);
    t.click("f3");
    CHECK_EQUAL(t.session.game().tag("White"), "Ada");
    CHECK_EQUAL(t.session.game().tag("Opening"), "Something");
    CHECK_EQUAL(t.session.game().plies()[0].comment, "good");
}

TEST(session, side_can_be_changed_only_before_the_first_move) {
    // Also at the start of a position from outside, but never when the side was given on the command line.
    Setup fixed;
    fixed.side = Side::White;
    Table t(fixed);
    t.click("e7");
    CHECK(t.session.person() == Color::White);
}

TEST(session, random_clicks_and_keys) {
    // Whatever happens, the session must stay in order: one question at most, and only legal positions.
    Dice dice(55);
    for (int round = 0; round < 30; ++round) {
        Setup setup;
        setup.twoPlayers = round % 5 == 0;
        setup.side = round % 5 == 1 ? Side::Black : Side::Ask;
        if (round % 3 == 0) setup.game = chess::Game(randomPosition(dice, 60));
        Table t(setup);
        for (int i = 0; i < 1500; ++i) {
            switch (dice.below(12)) {
                case 0: case 1: case 2: case 3: t.session.press(dice.below(66) - 1 < 64 ? dice.below(64) : noSquare); break;
                case 4: case 5: t.session.release(dice.below(64)); break;
                case 6: t.wait(dice.between(0, 0.7)); break;
                case 7:
                    if (t.puppet.waiting && !t.puppet.ready) {
                        chess::MoveList moves;
                        t.puppet.asked.back().back().legalMoves(moves);
                        chess::Report report;
                        report.move = moves[dice.below(moves.size())];
                        report.score = dice.below(200) - 100;
                        t.puppet.ready = report;
                    }
                    break;
                case 8: {
                    const auto action = static_cast<Action>(dice.below(static_cast<int>(Action::Confirm) + 1));
                    if (action != Action::Save) t.session.perform(action);
                    break;
                }
                case 9: t.session.answer(dice.below(2) == 0); break;
                case 10: t.session.choosePromotion(static_cast<Kind>(dice.below(7))); break;
                default: t.session.moveMarker(dice.below(3) - 1, dice.below(3) - 1); break;
            }
            CHECK_EQUAL(t.session.thinking(), t.puppet.waiting || t.session.thinking());
            if (t.session.thinking()) CHECK(!t.session.game().over());
            if (t.session.dialog() == Dialog::Promotion) CHECK(t.session.promotion());
            const auto flights = t.session.flights();
            CHECK(flights.size() <= 2);
        }
        CHECK(fromFen(t.fen()) == t.session.game().position());
    }
}
