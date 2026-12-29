#include <algorithm>
#include <map>

#include "chess3d/scene/layout.hpp"
#include "chess3d/scene/lettering.hpp"
#include "chess3d/scene/picking.hpp"
#include "helpers.hpp"

using namespace scene;
using chess::Color;
using chess::Kind;
using chess::noSquare;
using chess::Square;

namespace {

/// The corners of everything that can be seen: the board with its thickness and the tallest pieces on the edge squares.
std::vector<Vec3> extremes() {
    std::vector<Vec3> points;
    for (double x : {-1.0, 1.0})
        for (double z : {-1.0, 1.0}) {
            points.push_back({x * boardHalf, 0, z * boardHalf});
            points.push_back({x * boardHalf, -boardThickness, z * boardHalf});
            points.push_back({x * 4, tallestPiece, z * 4});
        }
    return points;
}

View randomView(Dice& dice) {
    const double height = dice.between(240, 3000);
    const double width = height * std::exp(dice.between(-std::log(3.0), std::log(3.0)));
    const Rect area{dice.between(0, 300), dice.between(0, 300), width, height};
    const double nearest = View::nearestZoom(width / height);
    return View({dice.between(-7, 7), dice.between(lowestAngle, steepestAngle), dice.between(nearest, farthestZoom)}, area);
}

}  // namespace

TEST(camera, point_and_ray_are_opposites) {
    Dice dice(1);
    for (int i = 0; i < 1000; ++i) {
        const View view = randomView(dice);
        for (int n = 0; n < 20; ++n) {
            const Vec3 point{dice.between(-4.5, 4.5), dice.between(-0.3, 1.7), dice.between(-4.5, 4.5)};
            const auto place = view.project(point);
            if (!place || !view.area().contains(place->first, place->second)) continue;
            const auto ray = view.rayThrough(place->first, place->second);
            CHECK(ray.has_value());
            if (!ray) return;
            CHECK(std::abs(length(ray->direction) - 1) < 1e-12);
            // The point has to lie on the ray.
            CHECK(length(cross(point - ray->origin, ray->direction)) < 1e-9 * view.distance());
        }
        CHECK(!view.rayThrough(view.area().x - 1, view.area().y + 5));
        CHECK(!view.rayThrough(view.area().right(), view.area().y + 5));
        CHECK(!view.rayThrough(view.area().x + 5, view.area().bottom()));
    }
}

TEST(camera, matrix_agrees_with_projection) {
    Dice dice(2);
    for (int i = 0; i < 200; ++i) {
        const View view = randomView(dice);
        float m[16];
        view.matrix(m);
        for (const Vec3& p : extremes()) {
            const double in[] = {p.x, p.y, p.z, 1};
            double out[4] = {};
            for (int row = 0; row < 4; ++row)
                for (int column = 0; column < 4; ++column) out[row] += static_cast<double>(m[column * 4 + row]) * in[column];
            const auto place = view.project(p);
            CHECK(place.has_value());
            if (!place) return;
            const double x = view.area().x + (out[0] / out[3] + 1) / 2 * view.area().width;
            const double y = view.area().y + (1 - out[1] / out[3]) / 2 * view.area().height;
            // The numbers for the graphics card have fewer digits.
            CHECK(std::abs(x - place->first) < 1e-2 + 1e-4 * std::abs(x) && std::abs(y - place->second) < 1e-2 + 1e-4 * std::abs(y));
            CHECK(out[2] > -out[3] && out[2] < out[3]);
        }
    }
}

TEST(camera, nothing_is_cut_off_in_depth) {
    Dice dice(3);
    for (int i = 0; i < 1000; ++i) {
        const View view = randomView(dice);
        CHECK(view.nearLimit() > 0.05);
        CHECK(view.eye().y > 0.5);
        for (const Vec3& p : extremes()) CHECK(view.depthOf(p) > view.nearLimit() && view.depthOf(p) < view.farLimit());
    }
}

TEST(camera, standard_view_shows_the_whole_board) {
    for (double aspect = 1.0 / 3; aspect <= 3.01; aspect *= 1.1) {
        for (double turn : {0.0, pi}) {
            const Rect area{0, 0, 600 * aspect, 600};
            const View view({turn, standardAngle, 1}, area);
            for (const Vec3& p : extremes()) {
                const auto place = view.project(p);
                CHECK(place && area.contains(place->first, place->second));
            }
            // And it is not needlessly small.
            double low = 1e9, high = -1e9, top = 1e9, bottom = -1e9;
            for (const Vec3& p : extremes()) {
                const auto place = view.project(p);
                low = std::min(low, place->first);
                high = std::max(high, place->first);
                top = std::min(top, place->second);
                bottom = std::max(bottom, place->second);
            }
            CHECK((high - low) / area.width > 0.8 || (bottom - top) / area.height > 0.8);
        }
    }
}

TEST(camera, turns_to_a_side_from_everywhere) {
    Dice dice(4);
    for (int i = 0; i < 1000; ++i) {
        const double aspect = dice.between(0.4, 3);
        const Viewpoint start{dice.between(-20, 20), dice.between(lowestAngle, steepestAngle),
                              i % 3 == 0 ? farthestZoom : i % 3 == 1 ? View::nearestZoom(aspect) : dice.between(View::nearestZoom(aspect), farthestZoom)};
        Camera camera(start);
        const Color side = dice.below(2) ? Color::White : Color::Black;
        camera.lookFrom(side, 100);
        double way = 0, last = camera.viewpoint().turn, time = 100;
        int steps = 0;
        while (camera.moving() && steps < 1000) {
            time += dice.between(0.001, 0.05);
            camera.advance(time);
            way += std::abs(std::remainder(camera.viewpoint().turn - last, 2 * pi));
            last = camera.viewpoint().turn;
            ++steps;
        }
        CHECK(!camera.moving() && time < 100 + 1);
        CHECK(way < pi + 1e-6);
        const View view(camera.viewpoint(), {0, 0, 100 * aspect, 100});
        CHECK(std::abs(view.eye().x) < 1e-6);
        CHECK(side == Color::White ? view.eye().z > 1 : view.eye().z < -1);
        CHECK(std::abs(camera.viewpoint().height - standardAngle) < 1e-9 && std::abs(camera.viewpoint().zoom - 1) < 1e-9);
    }
}

TEST(camera, mouse_takes_over) {
    Camera camera;
    camera.lookFrom(Color::Black, 0);
    camera.advance(0.2);
    const Viewpoint before = camera.viewpoint();
    camera.turnBy(0.1, 0);
    CHECK(!camera.moving());
    CHECK(std::abs(camera.viewpoint().turn - before.turn - 0.1) < 1e-12);
    camera.advance(5);
    CHECK(std::abs(camera.viewpoint().turn - before.turn - 0.1) < 1e-12);
}

TEST(camera, limits) {
    Camera camera;
    for (int i = 0; i < 50; ++i) camera.turnBy(0.3, 0.2);
    CHECK_EQUAL(camera.viewpoint().height, steepestAngle);
    for (int i = 0; i < 50; ++i) camera.turnBy(0.3, -0.2);
    CHECK_EQUAL(camera.viewpoint().height, lowestAngle);
    for (int i = 0; i < 50; ++i) camera.zoomBy(1.2, 1.5);
    CHECK_EQUAL(camera.viewpoint().zoom, farthestZoom);
    for (int i = 0; i < 50; ++i) camera.zoomBy(0.8, 1.5);
    CHECK_EQUAL(camera.viewpoint().zoom, View::nearestZoom(1.5));
    camera.limitZoom(0.5);
    CHECK(camera.viewpoint().zoom >= View::nearestZoom(0.5));
    camera.lookFromOtherSide(0, false);
    CHECK(!camera.moving());
}

TEST(picking, every_visible_square_is_found_again) {
    Dice dice(5);
    const Picker picker;
    chess::Position empty = fromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    for (int i = 0; i < 1000; ++i) {
        const View view = randomView(dice);
        for (Square s = 0; s < 64; ++s) {
            const auto place = view.project(centreOf(s));
            if (!place || !view.area().contains(place->first, place->second)) continue;
            CHECK_EQUAL(Picker::surfaceAt(view, place->first, place->second), s);
            if (i < 50 && s % 8 != 4) {
                const Square seen = picker.squareAt(view, place->first, place->second, empty);
                // Only one of the two kings can stand in front.
                CHECK(seen == s || seen == 4 || seen == 60);
            }
        }
        // Around the squares there is nothing, although the frame belongs to the board.
        for (double t = -4.5; t <= 4.5; t += 0.5) {
            for (const Vec3 p : {Vec3{t, 0, 4.2}, Vec3{t, 0, -4.2}, Vec3{4.2, 0, t}, Vec3{-4.2, 0, t}}) {
                const auto place = view.project(p);
                if (place) CHECK_EQUAL(Picker::surfaceAt(view, place->first, place->second), noSquare);
            }
        }
    }
}

TEST(picking, the_outline_is_the_one_that_is_drawn) {
    // A corner of the drawn crown of a queen is on her outline. Coarser shapes would cut it off.
    const Square queen = 27;
    const chess::Position position = fromFen("4k3/8/8/8/3Q4/8/8/4K3 w - - 0 1");
    for (const Detail detail : {Detail::Low, Detail::Normal, Detail::High}) {
        const Picker picker(detail);
        const View view({0.3, 0.6, 1}, {0, 0, 1000, 720});
        double left = 1e9, y = 0;
        for (const Vertex& v : pieceMesh(chess::Kind::Queen, detail).vertices) {
            if (v.position[1] < 1.3F) continue;  // further down the board behind her is her own square
            const auto place = view.project(centreOf(queen) + Vec3{v.position[0], v.position[1], v.position[2]});
            if (place && place->first < left) left = place->first, y = place->second;
        }
        CHECK_EQUAL(picker.squareAt(view, left + 0.05, y, position), queen);
        CHECK(picker.squareAt(view, left - 0.05, y, position) != queen);
    }
}

TEST(picking, outside_the_picture) {
    // The board fills the picture completely, so every place inside is a square and every place outside is none.
    const Rect area{0, 0, 400, 300};
    const View view({0.3, steepestAngle, View::nearestZoom(4.0 / 3)}, area);
    const Picker picker;
    const chess::Position start;
    CHECK(picker.squareAt(view, 200, 150, start) != noSquare);
    for (const auto& [x, y] : {std::pair{-1.0, 150.0}, {400.0, 150.0}, {200.0, -1.0}, {200.0, 300.0}, {-1e9, 1e9}, {std::nan(""), 5.0}, {5.0, std::nan("")}}) {
        CHECK_EQUAL(picker.squareAt(view, x, y, start), noSquare);
        CHECK_EQUAL(Picker::surfaceAt(view, x, y), noSquare);
    }
    // The first and the last row of the standard view show the background.
    const View standard({0, standardAngle, 1}, {0, 0, 1000, 700});
    for (double x = 0; x < 1000; x += 7) {
        CHECK_EQUAL(picker.squareAt(standard, x, 0, start), noSquare);
        CHECK_EQUAL(picker.squareAt(standard, x, 699, start), noSquare);
    }
}

TEST(picking, the_piece_in_front_counts) {
    const Picker picker;
    const chess::Position start;
    const View view({0, standardAngle, 1}, {0, 0, 1000, 700});
    const Square king = 4, pawn = 52;
    const auto head = view.project(centreOf(king) + Vec3{0, pieceHeight(Kind::King) * 0.8, 0});
    CHECK_EQUAL(picker.squareAt(view, head->first, head->second, start), king);
    CHECK(Picker::surfaceAt(view, head->first, head->second) != king);
    // While the king is dragged, what is behind it counts.
    CHECK(picker.squareAt(view, head->first, head->second, start, king) != king);
    const auto body = view.project(centreOf(pawn) + Vec3{0, 0.3, 0});
    CHECK_EQUAL(picker.squareAt(view, body->first, body->second, start), pawn);
}

TEST(picking, display_scale_does_not_matter) {
    const Picker picker;
    const chess::Position start;
    Dice dice(6);
    for (int i = 0; i < 300; ++i) {
        const double x = dice.between(0, 1280), y = dice.between(0, 720);
        const Square once = picker.squareAt(View({0, standardAngle, 1}, {0, 0, 1000, 720}), x, y, start);
        const Square twice = picker.squareAt(View({0, standardAngle, 1}, {0, 0, 2000, 1440}), 2 * x, 2 * y, start);
        CHECK_EQUAL(once, twice);
    }
}

TEST(shapes, pieces) {
    for (Kind kind : {Kind::Pawn, Kind::Knight, Kind::Bishop, Kind::Rook, Kind::Queen, Kind::King}) {
        for (Detail detail : {Detail::Low, Detail::Normal, Detail::High}) {
            const Mesh mesh = pieceMesh(kind, detail);
            const std::string name = std::to_string(static_cast<int>(kind)) + "/" + std::to_string(static_cast<int>(detail));
            CHECK(mesh.indices.size() % 3 == 0 && mesh.indices.size() > 300);
            CHECK(mesh.indices.size() / 3 < 60000);
            using Point = std::array<long, 3>;
            const auto point = [&](std::uint32_t i) {
                const auto& p = mesh.vertices.at(i).position;
                return Point{std::lround(p[0] * 1e5), std::lround(p[1] * 1e5), std::lround(p[2] * 1e5)};
            };
            const auto vec = [&](std::uint32_t i) {
                const auto& p = mesh.vertices[i].position;
                return Vec3{p[0], p[1], p[2]};
            };
            std::map<std::pair<Point, Point>, int> edges;
            double volume = 0, top = 0;
            int wrongNormals = 0, thin = 0;
            for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
                const std::uint32_t i[] = {mesh.indices[t], mesh.indices[t + 1], mesh.indices[t + 2]};
                for (int k = 0; k < 3; ++k) ++edges[{point(i[k]), point(i[(k + 1) % 3])}];
                const Vec3 a = vec(i[0]), b = vec(i[1]), c = vec(i[2]);
                const Vec3 face = cross(b - a, c - a);
                if (length(face) < 1e-9) ++thin;
                volume += dot(a, cross(b, c)) / 6;
                for (std::uint32_t k : i) {
                    const auto& n = mesh.vertices[k].normal;
                    const Vec3 normal{n[0], n[1], n[2]};
                    CHECK(std::abs(length(normal) - 1) < 1e-4);
                    if (dot(normal, normalized(face)) < 0.2) ++wrongNormals;
                }
            }
            for (const Vertex& v : mesh.vertices) {
                CHECK(std::isfinite(v.position[0]) && std::isfinite(v.position[1]) && std::isfinite(v.position[2]));
                CHECK(v.position[1] > -1e-4F);
                CHECK(std::hypot(v.position[0], v.position[2]) < 0.5F);
                top = std::max<double>(top, v.position[1]);
            }
            // Closed: every edge is used the same number of times in both directions.
            int open = 0;
            for (const auto& [edge, count] : edges) {
                const auto back = edges.find({edge.second, edge.first});
                if (back == edges.end() || back->second != count) ++open;
            }
            // Only in the crease of the bishop's cut may a rounded normal lean the other way.
            if (open || thin || wrongNormals * 200 > static_cast<int>(mesh.indices.size()) || (kind != Kind::Bishop && wrongNormals))
                check::report(__FILE__, __LINE__, name + ": " + std::to_string(open) + " open edges, " + std::to_string(thin) + " degenerate triangles, " +
                                                      std::to_string(wrongNormals) + " wrong normals of " + std::to_string(mesh.indices.size()));
            CHECK(volume > 0.02);
            CHECK(std::abs(top - pieceHeight(kind)) < 0.02);
            CHECK(top <= tallestPiece);
        }
    }
    CHECK(pieceHeight(Kind::King) > pieceHeight(Kind::Queen) && pieceHeight(Kind::Rook) > pieceHeight(Kind::Pawn));
}

TEST(shapes, knight_looks_forward_and_to_the_side) {
    // Its nose reaches further to the front than its back to the rear, and still further to the left: seen from
    // behind, that is what tells it from a bishop.
    const Mesh mesh = pieceMesh(Kind::Knight, Detail::Normal);
    double front = 0, back = 0, left = 0, right = 0;
    for (const Vertex& v : mesh.vertices) {
        if (v.position[1] < 0.6F) continue;
        front = std::min<double>(front, v.position[2]);
        back = std::max<double>(back, v.position[2]);
        left = std::min<double>(left, v.position[0]);
        right = std::max<double>(right, v.position[0]);
    }
    CHECK(-front > back + 0.02);
    CHECK(-left > right + 0.05);
}

TEST(shapes, ray_and_box) {
    const Mesh box = boxMesh({-1, -1, -1}, {1, 1, 1});
    CHECK_EQUAL(box.indices.size(), 36U);
    const auto distance = hit(box, {{0, 0, 5}, {0, 0, -1}});
    CHECK(distance && std::abs(*distance - 4) < 1e-9);
    CHECK(!hit(box, {{0, 0, 5}, {0, 0, 1}}));
    CHECK(!hit(box, {{2, 0, 5}, {0, 0, -1}}));
}

TEST(lettering, every_letter_has_its_own_shape) {
    std::map<std::string, char> seen;
    for (char c = '!'; c <= '~'; ++c) {
        const Glyph& glyph = glyphFor(static_cast<unsigned char>(c));
        CHECK(!glyph.strokes.empty() && glyph.width > 0);
        std::string shape;
        for (const Stroke& s : glyph.strokes) {
            for (float v : {s.x0, s.y0, s.x1, s.y1}) shape += check::show(v) + " ";
            for (float x : {s.x0, s.x1})
                if (x < -0.01F || x > glyph.width + 0.01F) check::report(__FILE__, __LINE__, std::string("too wide: ") + c + " " + check::show(x));
            for (float y : {s.y0, s.y1}) CHECK(y >= -2.6F && y <= 8.6F);
        }
        const auto added = seen.emplace(shape, c);
        if (!added.second) check::report(__FILE__, __LINE__, std::string("same shape: ") + c + " " + added.first->second);
    }
    CHECK(glyphFor(' ').strokes.empty() && glyphFor(' ').width > 0);
    CHECK(glyphFor(0x4e2d).strokes.size() >= 4);
    CHECK_EQUAL(textWidth("\xc3\xa4", 10), textWidth("a", 10));
    CHECK(glyphFor(0x21e7).strokes.size() == 7);
    CHECK(glyphFor(7).strokes.size() == 4 && glyphFor(0xd7).strokes.size() == 2 && glyphFor(0xf7).strokes.size() == 4);
}

TEST(lettering, damaged_text) {
    Dice dice(7);
    for (int i = 0; i < 5000; ++i) {
        std::string text;
        for (int n = dice.below(12); n > 0; --n) text += static_cast<char>(dice.below(256));
        std::string_view rest = text;
        std::size_t count = 0;
        while (!rest.empty()) {
            const std::size_t before = rest.size();
            nextCharacter(rest);
            CHECK(rest.size() < before);
            ++count;
        }
        CHECK(count <= text.size());
        CHECK(std::isfinite(textWidth(text, 10)));
    }
    std::string_view euro = "\xe2\x82\xac!";
    CHECK(nextCharacter(euro) == 0x20ac);
    CHECK_EQUAL(euro, "!");
}

TEST(lettering, lines) {
    const std::string text = "The game was not saved: /a/very/long/path/without/any/space/chess-3d-2024-02-29-1.pgn is the place";
    for (double width : {30.0, 80.0, 200.0}) {
        std::string together;
        for (const std::string& line : wrapText(text, 12, width)) {
            CHECK(textWidth(line, 12) <= width + 1e-9);
            CHECK(!line.empty());
            together += line;
        }
        std::string expected = text;
        const auto squeeze = [](std::string s) {
            s.erase(std::remove(s.begin(), s.end(), ' '), s.end());
            return s;
        };
        CHECK_EQUAL(squeeze(together), squeeze(expected));
    }
    CHECK_EQUAL(fitText("short", 10, 1000), "short");
    const std::string cut = fitText(text, 10, 100);
    CHECK(textWidth(cut, 10) <= 100 && cut.substr(cut.size() - 3) == "...");
    CHECK(wrapText("", 10, 100).empty());
    CHECK(!wrapText("abc", 10, 0.001).empty());  // no endless loop
}

TEST(layout, fits_every_window) {
    for (const auto& [width, height] : {std::pair{640, 480}, {320, 240}, {1280, 720}, {480, 1440}, {1440, 480}, {2560, 1440}, {640, 1920}, {16384, 16384}, {320, 16384}, {16384, 240}}) {
        for (double scale : {1.0, 2.0}) {
            for (bool moves : {true, false}) {
                const Rect window{0, 0, static_cast<double>(width), static_cast<double>(height)};
                const Layout layout = layoutWindow(width, height, scale, moves);
                const std::string name = std::to_string(width) + "x" + std::to_string(height) + " scale " + check::show(scale);
                const auto inside = [&](const Rect& r, const Rect& outer) {
                    if (r.x < outer.x - 1e-6 || r.y < outer.y - 1e-6 || r.right() > outer.right() + 1e-6 || r.bottom() > outer.bottom() + 1e-6)
                        check::report(__FILE__, __LINE__, name + ": " + check::show(r.x) + " " + check::show(r.y) + " " + check::show(r.width) + " " + check::show(r.height) + " is outside");
                };
                CHECK_EQUAL(layout.buttons.size(), 14U);
                CHECK(layout.board.width > 50 && layout.board.height > 50);
                CHECK(!overlap(layout.board, layout.panel));
                inside(layout.board, window);
                inside(layout.panel, window);
                std::vector<Rect> parts = {layout.headline, layout.notice, layout.captured, layout.level};
                if (layout.moves.width > 0) parts.push_back(layout.moves);
                for (const Button& b : layout.buttons) {
                    parts.push_back(b.area);
                    CHECK(buttonTextSize(b, layout.size) >= std::min(layout.size * 0.6, 9 * scale) || width < 640 || height < 480);
                    CHECK(buttonAt(layout.buttons, b.area.x + b.area.width / 2, b.area.y + b.area.height / 2) == &b);
                }
                for (std::size_t i = 0; i < parts.size(); ++i) {
                    inside(parts[i], layout.panel);
                    for (std::size_t k = 0; k < i; ++k)
                        if (overlap(parts[i], parts[k])) check::report(__FILE__, __LINE__, name + ": parts " + std::to_string(k) + " and " + std::to_string(i) + " overlap");
                }
                if (!moves) CHECK_EQUAL(layout.moves.width * layout.moves.height, 0.0);
                if (width >= 640 && height >= 480) CHECK(layout.size >= 12.9);

                for (const BoxLayout& box : {layoutHelp(layout, width, height),
                                             layoutQuestion(layout, width, height, "Give up this game and start a new one?", {{ButtonId::Yes, {}, "Yes", "Y", 0}, {ButtonId::No, {}, "No", "N", 0}}),
                                             layoutFiles(layout, width, height, std::vector<std::string>(40, "name.pgn"), 39)}) {
                    inside(box.box, window);
                    inside(box.title, box.box);
                    for (const Rect& line : box.lines) inside(line, box.box);
                    for (std::size_t i = 0; i < box.buttons.size(); ++i) {
                        inside(box.buttons[i].area, box.box);
                        CHECK(!overlap(box.buttons[i].area, box.title));
                        for (std::size_t k = 0; k < i; ++k) CHECK(!overlap(box.buttons[i].area, box.buttons[k].area));
                    }
                }
            }
        }
    }
}

TEST(layout, headlines_fit) {
    for (const auto& [width, height] : {std::pair{640, 480}, {1280, 720}, {480, 1440}, {1440, 480}, {2560, 1440}}) {
        const Layout layout = layoutWindow(width, height, 1, true);
        for (const char* text : {"Click a piece of your colour", "Thinking 599.9 s", "Your move (White), check", "Draw: 75 moves without capture or pawn move",
                                 "Draw: fivefold repetition", "The game is too long to go on"}) {
            const double size = sizeThatFits(text, layout.headline.width, layout.headline.height, layout.size * 1.25, layout.size * 0.7);
            CHECK(static_cast<double>(wrapText(text, size, layout.headline.width).size()) * size * lineDistance <= layout.headline.height + 1e-6);
            CHECK(size >= layout.size * 0.9);
        }
    }
}

TEST(layout, help_text_fits) {
    const Layout layout = layoutWindow(640, 480, 1, true);
    const BoxLayout box = layoutHelp(layout, 640, 480);
    CHECK_EQUAL(box.lines.size(), helpLines().size());
    CHECK(box.size >= 11);
    for (const HelpLine& line : helpLines()) {
        CHECK(textWidth(line.keys, box.size) < box.lines[0].width * 0.36);
        CHECK(textWidth(line.text, box.size) < box.lines[0].width * 0.64);
    }
}

TEST(layout, selected_file_is_visible) {
    const Layout layout = layoutWindow(640, 480, 1, true);
    const std::vector<std::string> names(40, "x.pgn");
    for (std::size_t selected = 0; selected < names.size(); ++selected) {
        const BoxLayout box = layoutFiles(layout, 640, 480, names, selected);
        CHECK(std::any_of(box.buttons.begin(), box.buttons.end(), [&](const Button& b) { return b.id == ButtonId::FileRow && static_cast<std::size_t>(b.row) == selected; }));
    }
}
