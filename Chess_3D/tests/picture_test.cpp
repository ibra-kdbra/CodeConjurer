#include <algorithm>

#include "chess3d/play/picture.hpp"
#include "chess3d/scene/lettering.hpp"
#include "chess3d/scene/shapes.hpp"
#include "helpers.hpp"

using namespace play;
using chess::Kind;
using chess::noSquare;
using chess::Square;

namespace {

struct Nobody : chess::Player {
    void ask(std::vector<chess::Position>, chess::Limits) override {}
    void withdraw() override {}
    std::optional<chess::Report> answer() override { return std::nullopt; }
};

struct Stage {
    explicit Stage(const std::string& fen, bool animate = false) : storage({}, {}, {}), session(setup(fen, animate), nobody, storage) {}

    static Setup setup(const std::string& fen, bool animate) {
        Setup s;
        s.game = chess::Game(fromFen(fen));
        s.side = Side::White;
        s.animate = animate;
        return s;
    }
    Picture picture(double width = 1280, double height = 720, const Pointer& pointer = {}) const {
        const scene::Layout layout = scene::layoutWindow(width, height, 1, true);
        const scene::View view({0, scene::standardAngle, 1}, layout.board);
        return compose(session, layout, view, width, height, pointer, true);
    }

    Nobody nobody;
    Storage storage;
    Session session;
};

const PieceDrawing* pieceOn(const Picture& picture, Square s) {
    const scene::Vec3 place = scene::centreOf(s);
    for (const PieceDrawing& p : picture.pieces)
        if (std::hypot(p.place.x - place.x, p.place.z - place.z) < 0.01 && p.place.y < 0.01) return &p;
    return nullptr;
}

/// Every number has to be usable, and texts have to stay inside the window.
void checkShapes(const Picture& picture, double width, double height) {
    for (const auto* shapes : {&picture.marks, &picture.flat}) {
        for (const Shape& s : *shapes) {
            for (float v : {s.centre[0], s.centre[1], s.centre[2], s.halfLength, s.halfWidth, s.radius, s.border}) CHECK(std::isfinite(v));
            CHECK(s.halfLength > 0 && s.halfWidth > 0 && s.radius <= std::min(s.halfLength, s.halfWidth) + 1e-4F);
            const float a = std::hypot(s.along[0], s.along[1], s.along[2]);
            const float b = std::hypot(s.across[0], s.across[1], s.across[2]);
            CHECK(std::abs(a - 1) < 1e-4F && std::abs(b - 1) < 1e-4F);
            for (float c : s.color) CHECK(c >= 0 && c <= 1);
        }
    }
    int outside = 0;
    for (const Shape& s : picture.flat) {
        const double w = std::abs(s.along[0]) * s.halfLength + std::abs(s.across[0]) * s.halfWidth;
        const double h = std::abs(s.along[1]) * s.halfLength + std::abs(s.across[1]) * s.halfWidth;
        if (s.centre[0] - w < -1 || s.centre[1] - h < -1 || s.centre[0] + w > width + 1 || s.centre[1] + h > height + 1) ++outside;
    }
    if (outside) check::report(__FILE__, __LINE__, std::to_string(width) + "x" + std::to_string(height) + ": " + std::to_string(outside) + " shapes outside the window");
}

}  // namespace

TEST(picture, all_pieces_are_there) {
    const Stage stage(chess::Position{}.fen());
    const Picture picture = stage.picture();
    CHECK_EQUAL(picture.pieces.size(), 32U);
    for (Square s = 0; s < 64; ++s) {
        const PieceDrawing* p = pieceOn(picture, s);
        CHECK_EQUAL(p != nullptr, s < 16 || s >= 48);
        if (p) CHECK(p->piece == stage.session.game().position().at(s) && !p->outline);
    }
}

TEST(picture, outlines) {
    Stage stage("4k3/8/8/3p4/4P3/8/8/4K3 w - - 0 1");
    const std::size_t before = stage.picture().marks.size();
    stage.session.press(28);
    const Picture picture = stage.picture();
    CHECK(pieceOn(picture, 28)->outline.has_value());                                // the selected pawn
    CHECK(pieceOn(picture, 35)->outline.has_value());                                // the one it can take
    CHECK(pieceOn(picture, 28)->outline != pieceOn(picture, 35)->outline);
    CHECK(!pieceOn(picture, 4)->outline && !pieceOn(picture, 60)->outline);
    // The square of the pawn, the squares it can go to, and the dot on e5, which the pawn may hide from some sides.
    CHECK_EQUAL(picture.marks.size(), before + 4);
    // The target under the pointer is emphasised.
    Pointer pointer;
    pointer.square = 35;
    CHECK(pieceOn(stage.picture(1280, 720, pointer), 35)->outline != pieceOn(picture, 35)->outline);
    pointer.square = 36;
    const Picture emphasised = stage.picture(1280, 720, pointer);
    CHECK_EQUAL(emphasised.marks.size(), before + 4);
    int stronger = 0;
    for (std::size_t i = 0; i < emphasised.marks.size(); ++i) stronger += emphasised.marks[i].color[3] > picture.marks[i].color[3] ? 1 : 0;
    CHECK_EQUAL(stronger, 1);
    // A king in check is marked.
    const Stage check("4k3/8/8/8/4r3/8/8/4K3 w - - 0 1");
    const Picture warned = check.picture();
    CHECK(pieceOn(warned, 4)->outline.has_value());
    CHECK((*pieceOn(warned, 4)->outline)[0] > 0.7F);
}

TEST(picture, moving_pieces) {
    Stage stage("4k3/8/8/3p4/4P3/8/8/4K3 w - - 0 1", true);
    stage.session.advance(1);
    stage.session.press(28);
    stage.session.press(35);
    stage.session.advance(1 + Session::flightSeconds / 2);
    const Picture half = stage.picture();
    CHECK_EQUAL(half.pieces.size(), 4U);  // the captured pawn stands until the other one arrives
    const auto flying = std::find_if(half.pieces.begin(), half.pieces.end(), [](const PieceDrawing& p) { return p.place.y > 0.5; });
    CHECK(flying != half.pieces.end());
    CHECK(std::abs(flying->place.x - 0) < 0.01 && flying->place.y <= scene::flightHeight + 1e-9);
    stage.session.advance(3);
    CHECK_EQUAL(stage.picture().pieces.size(), 3U);
    CHECK(pieceOn(stage.picture(), 35)->piece.color == chess::Color::White);
}

TEST(picture, waiting_promotion_shows_the_pawn_on_the_last_rank) {
    Stage stage("1r2k3/P7/8/8/8/8/8/4K3 w - - 0 1");
    stage.session.press(48);
    stage.session.press(57);
    CHECK(stage.session.dialog() == Dialog::Promotion);
    const Picture picture = stage.picture();
    CHECK(pieceOn(picture, 57)->piece.kind == Kind::Pawn);
    CHECK(!pieceOn(picture, 48));
    CHECK_EQUAL(picture.pieces.size(), 3U);
}

TEST(picture, dragged_piece_follows_the_pointer) {
    Stage stage(chess::Position{}.fen());
    stage.session.press(12);
    Pointer pointer;
    pointer.surface = scene::Vec3{1.23, 0, 0.45};
    CHECK(pieceOn(stage.picture(1280, 720, pointer), 12) != nullptr);  // not before the pointer has really moved
    pointer.draggedFar = true;
    const Picture picture = stage.picture(1280, 720, pointer);
    CHECK(!pieceOn(picture, 12));
    CHECK(std::any_of(picture.pieces.begin(), picture.pieces.end(), [](const PieceDrawing& p) { return p.place.x == 1.23 && p.place.z == 0.45; }));
    pointer.surface = scene::Vec3{1e6, 0, 1e6};
    for (const PieceDrawing& p : stage.picture(1280, 720, pointer).pieces) CHECK(p.place.x <= scene::boardHalf);
}

TEST(picture, dragged_piece_is_never_cut_off) {
    Stage stage("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1");
    stage.session.press(4);
    CHECK(stage.session.dragging());
    const scene::Layout layout = scene::layoutWindow(1280, 720, 1, true);
    const scene::Mesh king = scene::pieceMesh(Kind::King, scene::Detail::Low);
    const double aspect = layout.board.width / layout.board.height;
    for (const auto& [x, z] : {std::pair{9.0, 9.0}, {-9.0, 9.0}, {9.0, -9.0}, {-9.0, -9.0}, {0.0, 9.0}}) {
        Pointer pointer;
        pointer.surface = scene::Vec3{x, 0, z};
        pointer.draggedFar = true;
        for (int turn = 0; turn < 16; ++turn) {
            for (const double height : {scene::lowestAngle, scene::standardAngle, scene::steepestAngle}) {
                const scene::View view({turn * scene::pi / 8, height, scene::View::nearestZoom(aspect)}, layout.board);
                int cut = 0;
                for (const PieceDrawing& p : compose(stage.session, layout, view, 1280, 720, pointer, false).pieces) {
                    if (p.piece != chess::Piece{Kind::King, chess::Color::White}) continue;
                    for (const scene::Vertex& v : king.vertices) {
                        const double depth = view.depthOf(p.place + scene::Vec3{v.position[0], v.position[1], v.position[2]});
                        if (depth <= view.nearLimit() || depth >= view.farLimit()) ++cut;
                    }
                }
                CHECK_EQUAL(cut, 0);
            }
        }
    }
}

TEST(picture, long_notices_keep_their_end) {
    // The name of a saved file stands at the end of its path, so this part must be readable in any case.
    Stage shown(chess::Position{}.fen());
    const std::string name = "chess-3d-2024-02-29-123.pgn";
    const auto letters = [&](const std::string& notice, double width, double height) {
        shown.session.tell(notice);
        const scene::Rect area = scene::layoutWindow(width, height, 1, true).notice;
        std::vector<Shape> inside;
        for (const Shape& s : shown.picture(width, height).flat)
            if (s.halfWidth < 2 && area.contains(s.centre[0], s.centre[1])) inside.push_back(s);
        return inside;
    };
    for (const auto& [width, height] : {std::pair{640, 480}, {1280, 720}, {480, 1440}}) {
        // A path of a usual length is there completely: every letter has its strokes.
        const std::string path = "Saved as /home/somebody/Documents/games of chess/with friends/2024/" + name;
        std::size_t strokes = 0;
        for (std::string_view rest = path; !rest.empty();) strokes += scene::glyphFor(scene::nextCharacter(rest)).strokes.size();
        CHECK_EQUAL(letters(path, width, height).size(), strokes);
        // Of a very long one the name is still there, whatever stands before it.
        const std::string deep(600, 'd');
        const auto one = letters("Saved as /" + deep + "/x " + name, width, height);
        const auto other = letters("Saved as /" + deep + deep + "/x " + name, width, height);
        std::size_t last = 0;
        for (char c : name) last += scene::glyphFor(static_cast<unsigned char>(c)).strokes.size();
        CHECK(one.size() > last && other.size() > last);
        int different = 0;
        for (std::size_t i = 1; i <= std::min({last, one.size(), other.size()}); ++i) {
            for (std::size_t axis : {0U, 1U}) {
                const float a = one[one.size() - i].centre[axis] - one.back().centre[axis];
                const float b = other[other.size() - i].centre[axis] - other.back().centre[axis];
                if (std::abs(a - b) > 0.01F) ++different;
            }
        }
        CHECK_EQUAL(different, 0);
    }
}

TEST(picture, everything_stays_in_the_window) {
    for (const auto& [width, height] : {std::pair{640, 480}, {320, 240}, {1280, 720}, {480, 1440}, {1440, 480}, {2560, 1440}}) {
        Stage stage("1r2k3/P7/8/8/8/8/8/4K3 w - - 0 1");
        checkShapes(stage.picture(width, height), width, height);
        stage.session.tell("Saved as /home/somebody/with/a/very/long/path/to/a/directory/that/does/not/end/chess-3d-2024-02-29-123.pgn");
        checkShapes(stage.picture(width, height), width, height);
        for (Action action : {Action::Help, Action::Quit, Action::Resign}) {
            stage.session.perform(action);
            CHECK(stage.session.dialog() != Dialog::None);
            checkShapes(stage.picture(width, height), width, height);
            stage.session.perform(Action::Cancel);
        }
        stage.session.press(48);
        stage.session.press(56);
        checkShapes(stage.picture(width, height), width, height);
        stage.session.choosePromotion(Kind::Queen);
        checkShapes(stage.picture(width, height), width, height);
    }
}

TEST(picture, long_games_and_many_captures) {
    // The list shows the last moves, and thirty captured pieces fit beside each other.
    Dice dice(12);
    chess::Game game;
    while (!game.over() && game.plyCount() < 700) {
        chess::MoveList moves;
        game.position().legalMoves(moves);
        chess::Move choice = moves[dice.below(moves.size())];
        for (chess::Move m : moves)
            if (game.position().isCapture(m) && dice.below(3) == 0) choice = m;
        game.play(choice);
    }
    Setup setup;
    setup.game = game;
    setup.twoPlayers = true;
    Nobody nobody;
    Storage storage({}, {}, {});
    const Session session(setup, nobody, storage);
    CHECK(session.captured(chess::Color::White).size() + session.captured(chess::Color::Black).size() > 20);
    for (const auto& [width, height] : {std::pair{640, 480}, {1280, 720}, {480, 1440}}) {
        const scene::Layout layout = scene::layoutWindow(width, height, 1, true);
        checkShapes(compose(session, layout, scene::View({0, 1, 1}, layout.board), width, height, {}, false), width, height);
    }
}

TEST(picture, coordinates_are_readable_from_both_sides) {
    // Seen from Black's side the letters stand on their head for White.
    const Stage stage(chess::Position{}.fen());
    const scene::Layout layout = scene::layoutWindow(900, 700, 1, false);
    const auto from = [&](double turn) { return compose(stage.session, layout, scene::View({turn, 0.8, 1}, layout.board), 900, 700, {}, false).marks; };
    const auto white = from(0), black = from(scene::pi);
    CHECK_EQUAL(white.size(), black.size());
    double difference = 0;
    for (std::size_t i = 0; i < std::min(white.size(), black.size()); ++i) difference += std::abs(white[i].centre[0] - black[i].centre[0]);
    CHECK(difference > 1);
}
