#include <random>
#include <set>

#include "session.hpp"
#include "support.hpp"

namespace nodewise::editor {
namespace {

using Names = std::vector<std::string>;

// A source beside a resistor: 9 V and 1 kohm.
Sheet small_sheet() {
    Sheet sheet;
    EXPECT_EQ(sheet.place(PartKind::voltage_source, {0, 0}, {0, 1}), "");
    EXPECT_EQ(sheet.place(PartKind::wire, {0, 0}, {1, 0}), "");
    EXPECT_EQ(sheet.place(PartKind::resistor, {1, 0}, {1, 1}), "");
    EXPECT_EQ(sheet.place(PartKind::wire, {0, 1}, {1, 1}), "");
    return sheet;
}

Names names_of(const Sheet& sheet) {
    Names names;
    for (const Symbol& symbol : sheet.symbols()) names.push_back(symbol.part.name);
    return names;
}

// ---- sheet -------------------------------------------------------------------------------------------------------------

TEST(Sheet, PlacedPartsMakeACircuit) {
    const Sheet sheet = small_sheet();
    EXPECT_EQ(names_of(sheet), (Names{"V1", "W1", "R1", "W2"}));
    EXPECT_EQ(sheet.reference(), sheet.node_at({0, 1})) << "the second end of the first source";
    const Answer answer = solve(sheet);
    ASSERT_TRUE(answer.point) << answer.error;
    EXPECT_DOUBLE_EQ(answer.point->current("R1"), 9e-3);
    EXPECT_DOUBLE_EQ(answer.point->current("V1"), -9e-3);
    EXPECT_DOUBLE_EQ(answer.point->current("W1"), 9e-3);
    EXPECT_DOUBLE_EQ(answer.point->current("W2"), -9e-3);
    EXPECT_DOUBLE_EQ(answer.point->voltage(sheet.name_in_circuit(*sheet.node_at({1, 0}))), 9);
}

TEST(Sheet, EveryKindCanBePlaced) {
    Sheet sheet;
    int row = 0;
    for (const PartKind kind : {PartKind::resistor, PartKind::capacitor, PartKind::inductor, PartKind::wire, PartKind::diode,
                                PartKind::voltage_source, PartKind::current_source}) {
        EXPECT_EQ(sheet.place(kind, {0, row}, {1, row}), "") << name_of(kind);
        ++row;
    }
    EXPECT_EQ(names_of(sheet), (Names{"R1", "C1", "L1", "W1", "D1", "V1", "I1"}));
    for (const PartKind kind : {PartKind::voltage_controlled_voltage, PartKind::voltage_controlled_current,
                                PartKind::current_controlled_current, PartKind::current_controlled_voltage})
        EXPECT_NE(sheet.place(kind, {0, row}, {1, row}), "") << name_of(kind);
    EXPECT_EQ(sheet.symbols().size(), 7U);
}

TEST(Sheet, RefusedPlaces) {
    Sheet sheet = small_sheet();
    const Circuit before = sheet.circuit();
    EXPECT_NE(sheet.place(PartKind::resistor, {5, 5}, {5, 5}), "");
    EXPECT_NE(sheet.place(PartKind::resistor, {5, 5}, {6, 6}), "");
    EXPECT_NE(sheet.place(PartKind::resistor, {5, 5}, {7, 5}), "");
    EXPECT_EQ(sheet.place(PartKind::resistor, {0, 0}, {1, 0}), "W1 is already in this place");
    EXPECT_EQ(sheet.place(PartKind::resistor, {1, 0}, {0, 0}), "W1 is already in this place");
    EXPECT_NE(sheet.place(PartKind::resistor, {100000, 0}, {100001, 0}), "");
    EXPECT_NE(sheet.move(0, -100001, 0), "");
    EXPECT_EQ(sheet.circuit(), before);
    EXPECT_EQ(small_sheet().symbols().size(), sheet.symbols().size());
}

TEST(Sheet, NamesOfErasedPartsAreUsedAgain) {
    Sheet sheet = small_sheet();
    sheet.erase(1);
    EXPECT_EQ(names_of(sheet), (Names{"V1", "R1", "W2"}));
    sheet.place(PartKind::wire, {4, 4}, {5, 4});
    EXPECT_EQ(names_of(sheet), (Names{"V1", "R1", "W2", "W1"}));
}

TEST(Sheet, ErasingForgetsUnusedPoints) {
    Sheet sheet = small_sheet();
    EXPECT_EQ(sheet.nodes().size(), 4U);
    sheet.erase(2);  // R1
    EXPECT_EQ(sheet.nodes().size(), 4U) << "both ends still belong to a wire";
    sheet.erase(1);
    EXPECT_EQ(sheet.nodes().size(), 3U);
    EXPECT_FALSE(sheet.node_at({1, 0}));
}

TEST(Sheet, MovingChangesConnections) {
    Sheet sheet = small_sheet();
    EXPECT_EQ(sheet.move(2, 1, 0), "");
    EXPECT_EQ(sheet.symbols()[2].first, (Point{2, 0}));
    EXPECT_EQ(sheet.symbols()[2].second, (Point{2, 1}));
    EXPECT_FALSE(solve(sheet).point) << "R1 has no connection any more";
    EXPECT_EQ(sheet.move(2, -1, 0), "");
    EXPECT_DOUBLE_EQ(solve(sheet).point->current("R1"), 9e-3);
    EXPECT_EQ(sheet.move(2, -1, 0), "V1 is already in this place");
    EXPECT_EQ(sheet.move(2, 0, 0), "");
}

TEST(Sheet, TurningAndFlipping) {
    Sheet sheet;
    sheet.place(PartKind::voltage_source, {3, 3}, {4, 3});
    for (const Point end : {Point{3, 4}, Point{2, 3}, Point{3, 2}, Point{4, 3}}) {
        EXPECT_EQ(sheet.rotate(0), "");
        EXPECT_EQ(sheet.symbols()[0].first, (Point{3, 3}));
        EXPECT_EQ(sheet.symbols()[0].second, end);
    }
    Sheet circuit = small_sheet();
    EXPECT_EQ(circuit.flip(0), "");
    EXPECT_EQ(circuit.symbols()[0].first, (Point{0, 1}));
    EXPECT_DOUBLE_EQ(solve(circuit).point->current("R1"), -9e-3);
    EXPECT_EQ(circuit.rotate(1), "V1 is already in this place");
    EXPECT_EQ(circuit.rotate(3), "");
    EXPECT_EQ(circuit.symbols()[3].second, (Point{0, 2}));
}

TEST(Sheet, ValuesFollowTheRulesOfTheNetlist) {
    Sheet sheet = small_sheet();
    EXPECT_EQ(sheet.set_value(2, "4.7k"), "");
    EXPECT_EQ(sheet.symbols()[2].part.value, 4700);
    EXPECT_EQ(sheet.set_value(0, "-12V"), "");
    EXPECT_DOUBLE_EQ(solve(sheet).point->current("R1"), -12.0 / 4700);
    const Circuit before = sheet.circuit();
    for (const std::string& text : Names{"0", "-5", "nan", "inf", "", "x", "5volt5", "1e999", std::string(65, '1')}) {
        EXPECT_NE(sheet.set_value(2, text), "") << text;
        EXPECT_EQ(sheet.circuit(), before) << text;
    }
    EXPECT_NE(sheet.set_value(2, "-5").find("-5"), std::string::npos);
    EXPECT_NE(sheet.set_value(2, std::string(320, '9')), "");
    EXPECT_NE(sheet.set_value(1, "5"), "") << "a wire has no value";
    EXPECT_FALSE(sheet.place(PartKind::resistor, {9, 9}, {9, 10}) != "");
    EXPECT_EQ(sheet.set_value(4, std::string(64, '1')), "") << "exactly the longest text";
}

TEST(Sheet, LookingChangesNothing) {
    Sheet sheet = small_sheet();
    sheet.set_value(2, "0.0002");
    const Circuit before = sheet.circuit();
    for (int i = 0; i < 3; ++i) {
        EXPECT_DOUBLE_EQ(solve(sheet).point->current("R1"), 45000);
        EXPECT_EQ(value_text(sheet.symbols()[2].part), "200 uohm");
    }
    EXPECT_EQ(sheet.circuit(), before);
    EXPECT_EQ(sheet.symbols()[2].part.value, 0.0002);
}

TEST(Sheet, ReferenceCanBeMarked) {
    Sheet sheet = small_sheet();
    EXPECT_NE(sheet.set_reference({7, 7}), "");
    EXPECT_EQ(sheet.set_reference({1, 0}), "");
    EXPECT_EQ(sheet.reference(), "0");
    EXPECT_EQ(sheet.node_at({1, 0}), "0");
    const Answer answer = solve(sheet);
    EXPECT_DOUBLE_EQ(answer.point->voltage(sheet.name_in_circuit(*sheet.node_at({0, 1}))), -9);
    // The mark moves, and the earlier reference gets a name again.
    EXPECT_EQ(sheet.set_reference({1, 1}), "");
    EXPECT_NE(sheet.node_at({1, 0}), "0");
    EXPECT_EQ(sheet.node_at({1, 1}), "0");
    EXPECT_EQ(sheet.set_reference({1, 1}), "");
    EXPECT_DOUBLE_EQ(solve(sheet).point->voltage(*sheet.node_at({1, 0})), 9);
}

TEST(Sheet, NamesMoveWithTheirPart) {
    Sheet sheet(test::read("V1 a 0 1\nR1 a out 1\nR2 out 0 1\nR3 x y 1\n.print v(x)\n"
                           ".place V1 0 0 0 1\n.place R1 0 0 1 0\n.place R2 1 0 1 1\n.place R3 3 0 4 0\n"));
    EXPECT_EQ(sheet.move(3, 1, 1), "");
    EXPECT_EQ(sheet.node_at({4, 1}), "x");
    EXPECT_EQ(sheet.node_at({5, 1}), "y");
    EXPECT_EQ(sheet.move(3, 1, 0), "") << "one end goes to where the other one was";
    EXPECT_EQ(sheet.node_at({5, 1}), "x");
    EXPECT_EQ(sheet.node_at({6, 1}), "y");
    EXPECT_EQ(sheet.circuit().outputs().size(), 1U);
    EXPECT_EQ(sheet.move(3, -4, -1), "") << "onto a point that has a name";
    EXPECT_EQ(sheet.node_at({1, 0}), "out");
    EXPECT_EQ(sheet.node_at({2, 0}), "y");
    EXPECT_EQ(sheet.move(3, 0, 4), "") << "the name stays where it is needed";
    EXPECT_EQ(sheet.node_at({1, 0}), "out");
    EXPECT_NE(sheet.node_at({1, 4}), "out");
    EXPECT_EQ(sheet.node_at({2, 4}), "y");
}

TEST(Sheet, UndoAndRedo) {
    Sheet sheet = small_sheet();
    EXPECT_FALSE(sheet.redo());
    std::vector<Circuit> states = {sheet.circuit()};
    const auto step = [&](const std::string& refusal) {
        EXPECT_EQ(refusal, "");
        states.push_back(sheet.circuit());
    };
    step(sheet.set_value(2, "5"));
    step(sheet.move(2, 1, 0));
    step(sheet.flip(0));
    step(sheet.rotate(3));
    step(sheet.set_reference({0, 0}));
    step(sheet.erase(0));
    EXPECT_NE(sheet.set_value(1, "0"), "") << "a refused change is not remembered";
    for (std::size_t i = states.size() - 1; i-- > 0;) {
        EXPECT_TRUE(sheet.undo());
        EXPECT_EQ(sheet.circuit(), states[i]) << i;
    }
    for (std::size_t i = 1; i < states.size(); ++i) {
        EXPECT_TRUE(sheet.redo());
        EXPECT_EQ(sheet.circuit(), states[i]) << i;
    }
    EXPECT_FALSE(sheet.redo());
    sheet.undo();
    sheet.set_value(2, "6");
    EXPECT_FALSE(sheet.redo()) << "a new change ends the old future";
}

TEST(Sheet, TheHistoryHasALimit) {
    Sheet sheet = small_sheet();
    for (int i = 1; i <= 300; ++i) ASSERT_EQ(sheet.set_value(2, std::to_string(i)), "");
    int undone = 0;
    while (sheet.undo()) ++undone;
    EXPECT_EQ(undone, 200);
    EXPECT_EQ(sheet.symbols()[2].part.value, 100);
}

TEST(Sheet, FaultyPartsAreNamed) {
    Sheet sheet;
    EXPECT_FALSE(solve(sheet).point);
    EXPECT_EQ(solve(sheet).error, "") << "an empty sheet is not a mistake";
    sheet.place(PartKind::voltage_source, {0, 0}, {0, 1});
    sheet.place(PartKind::wire, {0, 0}, {1, 0});
    sheet.place(PartKind::wire, {1, 0}, {1, 1});
    sheet.place(PartKind::wire, {1, 1}, {0, 1});
    const Answer answer = solve(sheet);
    EXPECT_FALSE(answer.point);
    EXPECT_NE(answer.error, "");
    const std::set<std::string> faulty(answer.faulty.begin(), answer.faulty.end());
    EXPECT_EQ(faulty, (std::set<std::string>{"V1", "W1", "W2", "W3"}));
}

TEST(Sheet, AVoltageSourceIsNotPutOnOneNode) {
    // Two points with the same name are one node.
    Sheet sheet(test::read("R1 a b 1\nR2 a c 1\nV1 b 0 1\n.place R1 0 0 1 0\n.place R2 0 1 1 1\n.place V1 1 0 2 0\n"));
    EXPECT_FALSE(sheet.was_arranged());
    const Circuit before = sheet.circuit();
    EXPECT_NE(sheet.place(PartKind::voltage_source, {0, 0}, {0, 1}), "");
    EXPECT_EQ(sheet.circuit(), before);
    EXPECT_EQ(sheet.place(PartKind::wire, {0, 0}, {0, 1}), "");
    EXPECT_NE(sheet.move(2, -1, 0), "") << "R1 is there";
}

TEST(Sheet, AChangeMustNotSpoilTheAnalyses) {
    // Without a voltage of its own V1 could lie between two points of node a, but then it cannot be swept.
    const std::string parts = "R1 a b 1\nR2 a c 1\nV1 b 0 0\n.place R1 0 0 1 0\n.place R2 0 1 1 1\n.place V1 1 0 2 0\n";
    Sheet without_sweep(test::read(parts));
    EXPECT_EQ(without_sweep.move(2, -1, 5), "");
    EXPECT_EQ(without_sweep.rotate(2), "");
    EXPECT_EQ(without_sweep.move(2, 0, -5), "");
    EXPECT_EQ(without_sweep.node_at(without_sweep.symbols()[2].first), without_sweep.node_at(without_sweep.symbols()[2].second));
    Sheet with_sweep(test::read(parts + ".dc V1 0 5 1\n"));
    EXPECT_EQ(with_sweep.move(2, -1, 5), "");
    EXPECT_EQ(with_sweep.rotate(2), "");
    EXPECT_NE(with_sweep.move(2, 0, -5), "");
}

// ---- files -------------------------------------------------------------------------------------------------------------

TEST(Sheet, PositionsAreKept) {
    const Circuit circuit = test::read(
        ".title Kept\nV1 a 0 dc 5 ac 1 sin(0 1 1k)\nR1 a b 1k\nC1 b 0 1u ic=2\nD1 b 0 d1\n.model d1 d(is=1e-9)\n.options reltol=1e-5\n"
        ".temp 50\n.dc V1 0 5 1\n.tran 1m 2m\n.print v(b) i(R1) v(a,b)\n"
        ".place V1 0 0 0 3\n.place R1 0 0 4 0\n.place C1 4 0 4 3\n.place D1 4 0 0 3\n");
    const Sheet sheet(circuit);
    EXPECT_FALSE(sheet.was_arranged());
    EXPECT_EQ(sheet.circuit(), circuit) << "with the title, the analyses and everything else";
    EXPECT_EQ(Sheet(test::read(write_netlist(sheet.circuit()))).circuit(), circuit);
}

TEST(Sheet, WhatNamesErasedThingsIsDropped) {
    Sheet sheet(test::read("V1 a 0 5\nR1 a b 1k\nR2 b 0 1k\n.dc V1 0 5 1\n.dc R2 1 5 1\n.dc V1 0 5 1 R2 1 5 1\n.op\n"
                           ".print v(b) v(a) i(R2) p(R1) v(a,b)\n"));
    sheet.erase(2);
    Circuit circuit = sheet.circuit();
    EXPECT_EQ(circuit.analyses().size(), 2U);
    EXPECT_EQ(circuit.outputs().size(), 4U);
    EXPECT_NO_THROW(circuit.validate());
    sheet.erase(1);
    EXPECT_EQ(sheet.circuit().outputs().size(), 1U);
    sheet.undo();
    sheet.undo();
    EXPECT_EQ(sheet.circuit().analyses().size(), 4U);
}

TEST(Sheet, OutputsFollowTheReference) {
    Sheet sheet(test::read("V1 a 0 5\nR1 a b 1k\nR2 b 0 1k\n.print v(b) v(a,b)\n"));
    const auto value_of = [&](std::size_t output) {
        const Circuit circuit = sheet.circuit();
        return operating_point(circuit).value(circuit.outputs()[output]);
    };
    EXPECT_DOUBLE_EQ(value_of(0), 2.5);
    for (const auto& [point, node] : std::map(sheet.nodes())) {
        if (node == "b") {
            EXPECT_EQ(sheet.set_reference(point), "");
        }
    }
    EXPECT_DOUBLE_EQ(value_of(0), 2.5) << "still the voltage between the same two places";
    EXPECT_DOUBLE_EQ(value_of(1), 2.5);
    EXPECT_DOUBLE_EQ(solve(sheet).point->voltage("a"), 2.5);
}

TEST(Sheet, OutputsWithoutAMarkedReference) {
    const Sheet sheet(test::read("R1 a b 1\nV1 a b 5\n.print v(a) v(a,b) v(b)\n"));
    EXPECT_EQ(sheet.reference(), "b");
    const Circuit circuit = sheet.circuit();
    ASSERT_EQ(circuit.outputs().size(), 3U);
    const OperatingPoint point = operating_point(circuit);
    EXPECT_EQ(point.value(circuit.outputs()[0]), 5);
    EXPECT_EQ(point.value(circuit.outputs()[1]), 5);
    EXPECT_EQ(point.value(circuit.outputs()[2]), 0);
}

TEST(Sheet, NetlistsWithoutPositionsAreArranged) {
    std::mt19937 engine(5);
    for (int round = 0; round < 100; ++round) {
        std::string netlist = "V1 n0 0 5\n";
        const int parts = 1 + static_cast<int>(engine() % 60);
        for (int i = 0; i < parts; ++i) {
            const auto node = [&] { return engine() % 5 == 0 ? std::string("0") : "n" + std::to_string(engine() % 20); };
            netlist += "R" + std::to_string(i) + " " + node() + " " + node() + " 1\n";
        }
        const Circuit circuit = test::read(netlist);
        const Sheet sheet(circuit);
        EXPECT_TRUE(sheet.was_arranged());
        std::set<std::pair<Point, Point>> places;
        ASSERT_EQ(sheet.symbols().size(), circuit.parts().size());
        const Circuit arranged = sheet.circuit();
        for (std::size_t i = 0; i < circuit.parts().size(); ++i) {
            const Symbol& symbol = sheet.symbols()[i];
            const Part& part = circuit.parts()[i];
            EXPECT_EQ(std::abs(symbol.first.x - symbol.second.x) + std::abs(symbol.first.y - symbol.second.y), 1);
            EXPECT_TRUE(places.insert(std::minmax(symbol.first, symbol.second)).second) << "two parts in one place";
            EXPECT_EQ(arranged.parts()[i].name, part.name);
            EXPECT_EQ(arranged.parts()[i].first, part.first);
            EXPECT_EQ(arranged.parts()[i].second, part.second);
        }
        EXPECT_FALSE(Sheet(arranged).was_arranged()) << "saved positions are used the next time";
    }
}

TEST(Sheet, PositionsThatDoNotFitAreReplaced) {
    const char* const parts = "V1 a 0 5\nR1 a 0 1k\n.place V1 0 0 0 1\n";
    for (const char* place : {"", ".place R1 0 0 0 1\n", ".place R1 0 1 0 0\n", ".place R1 5 5 5 5\n", ".place R1 0 1 1 1\n",
                              ".place R1 1000000 0 0 0\n"}) {
        const Sheet sheet(test::read(std::string(parts) + place));
        EXPECT_TRUE(sheet.was_arranged()) << place;
        EXPECT_DOUBLE_EQ(solve(sheet).point->current("R1"), 5e-3);
    }
    EXPECT_FALSE(Sheet(test::read(std::string(parts) + ".place R1 0 0 7 7\n")).was_arranged()) << "a second point of node 0";
    EXPECT_FALSE(Sheet(Circuit()).was_arranged());
}

TEST(Sheet, PartsWithoutASymbolAreRefused) {
    for (const char* line : {"E1 b 0 a 0 2", "G1 b 0 a 0 2", "F1 b 0 V1 2", "H1 b 0 V1 2"}) {
        const Circuit circuit = test::read(std::string("V1 a 0 1\nR1 a 0 1\nR2 b 0 1\n") + line + "\n");
        const Error error = test::error_of([&] { Sheet sheet(circuit); });
        EXPECT_EQ(error.kind(), ErrorKind::unsuitable_part);
        EXPECT_EQ(error.names(), (Names{std::string(line, 2)}));
    }
    std::string many;
    for (std::size_t i = 0; i <= most_symbols; ++i) many += "R" + std::to_string(i) + " a 0 1\n";
    EXPECT_EQ(test::error_of([&] { Sheet sheet(test::read(many)); }).kind(), ErrorKind::limit_exceeded);
}

// ---- session -------------------------------------------------------------------------------------------------------------

constexpr int width = 800;
constexpr int height = 600;

struct User {
    Session session{width, height};

    void click(Spot spot) {
        session.pointer_moves(spot);
        session.button_down(spot, Button::left);
        session.button_up(spot, Button::left);
    }
    void drag(Point from, Point to) {
        session.button_down(session.spot_of(from), Button::left);
        session.pointer_moves(session.spot_of(to));
        session.button_up(session.spot_of(to), Button::left);
    }
    Spot middle(Point a, Point b) const {
        const Spot first = session.spot_of(a);
        const Spot second = session.spot_of(b);
        return {(first.x + second.x) / 2, (first.y + second.y) / 2};
    }
    void draw_small_circuit() {
        session.type("v");
        drag({0, 0}, {0, 1});
        session.type("w");
        drag({0, 0}, {1, 0});
        session.type("R");
        drag({1, 0}, {1, 1});
        click(session.tool_spot(Tool::wire));
        drag({0, 1}, {1, 1});
        session.type("s");
    }
};

TEST(Session, DrawingAndPointing) {
    User user;
    user.draw_small_circuit();
    EXPECT_EQ(names_of(user.session.sheet()), (Names{"V1", "W1", "R1", "W2"}));
    EXPECT_EQ(user.session.tool(), Tool::select);
    ASSERT_TRUE(user.session.answer().point);
    user.session.pointer_moves(user.middle({1, 0}, {1, 1}));
    EXPECT_NE(user.session.focus_text().find("V 9 V   I 9 mA   P 81 mW"), std::string::npos) << user.session.focus_text();
    user.session.pointer_moves(user.middle({0, 0}, {0, 1}));
    EXPECT_NE(user.session.focus_text().find("I -9 mA   P -81 mW"), std::string::npos) << user.session.focus_text();
    user.session.pointer_moves(user.session.spot_of({0, 1}));
    EXPECT_NE(user.session.focus_text().find("0 V   reference"), std::string::npos) << user.session.focus_text();
    // The last part that was placed is selected, and shown when the pointer is elsewhere.
    user.session.pointer_moves({width - 5, 5});
    EXPECT_EQ(user.session.focus_text().substr(0, 2), "W2");
}

TEST(Session, PlacingNeedsADrag) {
    User user;
    user.session.type("r");
    user.click(user.session.spot_of({0, 0}));
    EXPECT_TRUE(user.session.sheet().symbols().empty());
    EXPECT_NE(user.session.status(), "");
    user.session.button_down(user.session.spot_of({0, 0}), Button::left);
    user.session.press(Key::escape);
    user.session.button_up(user.session.spot_of({1, 0}), Button::left);
    EXPECT_TRUE(user.session.sheet().symbols().empty()) << "given up with Esc";
    user.drag({0, 0}, {3, 0});
    ASSERT_EQ(user.session.sheet().symbols().size(), 1U);
    EXPECT_EQ(user.session.sheet().symbols()[0].second, (Point{1, 0})) << "always the neighbour in this direction";
    user.drag({1, 0}, {0, 0});
    EXPECT_EQ(user.session.status(), "R1 is already in this place");
}

TEST(Session, ErasingMovingTurning) {
    User user;
    user.draw_small_circuit();
    user.click(user.middle({1, 0}, {1, 1}));
    ASSERT_TRUE(user.session.selection().symbol);
    EXPECT_EQ(*user.session.selection().symbol, 2U);
    const Spot grip = user.middle({1, 0}, {1, 1});
    const Spot unit{user.session.spot_of({1, 0}).x - user.session.spot_of({0, 0}).x, 0};
    user.session.button_down(grip, Button::left);
    user.session.button_up({grip.x + 1.2 * unit.x, grip.y}, Button::left);
    EXPECT_EQ(user.session.sheet().symbols()[2].first, (Point{2, 0}));
    EXPECT_NE(user.session.answer().error, "");
    user.session.press(Key::undo);
    EXPECT_EQ(user.session.answer().error, "");
    user.session.type("t");
    EXPECT_EQ(user.session.sheet().symbols()[2].second, (Point{1, 1})) << "W1 is in the way";
    user.session.type("f");
    EXPECT_EQ(user.session.sheet().symbols()[2].first, (Point{1, 1}));
    user.session.press(Key::remove);
    EXPECT_EQ(names_of(user.session.sheet()), (Names{"V1", "W1", "W2"}));
    user.session.type("x");
    user.click(user.middle({0, 0}, {1, 0}));
    EXPECT_EQ(names_of(user.session.sheet()), (Names{"V1", "W2"}));
    user.click({width - 5, 5});
    EXPECT_EQ(names_of(user.session.sheet()), (Names{"V1", "W2"}));
    user.session.press(Key::undo);
    user.session.press(Key::undo);
    user.session.press(Key::redo);
    EXPECT_EQ(names_of(user.session.sheet()), (Names{"V1", "W1", "W2"}));
}

TEST(Session, TypingAValue) {
    User user;
    user.draw_small_circuit();
    user.session.press(Key::enter);
    EXPECT_FALSE(user.session.is_asking()) << "the selected wire has no value";
    user.click(user.middle({1, 0}, {1, 1}));
    user.session.press(Key::enter);
    ASSERT_TRUE(user.session.is_asking());
    EXPECT_EQ(user.session.status(), "value of R1, now 1 kohm: _");
    user.session.type("-5");
    user.session.press(Key::enter);
    EXPECT_TRUE(user.session.is_asking()) << "a refused text can be corrected";
    EXPECT_NE(user.session.status().find("resistance must be greater than 0"), std::string::npos) << user.session.status();
    user.session.press(Key::backspace);
    user.session.press(Key::backspace);
    user.session.press(Key::backspace);
    user.session.type("3\xc2\xb5");
    user.session.press(Key::backspace);
    EXPECT_EQ(user.session.status(), "value of R1, now 1 kohm: 3_") << "one character, not one byte";
    user.session.press(Key::enter);
    EXPECT_FALSE(user.session.is_asking());
    EXPECT_DOUBLE_EQ(user.session.answer().point->current("R1"), 3);

    user.session.press(Key::enter);
    for (int i = 0; i < 320; ++i) user.session.type("9");
    EXPECT_NE(user.session.status().find(std::string(64, '9') + "_"), std::string::npos);
    EXPECT_NE(user.session.status().find("at most 64 characters"), std::string::npos);
    user.session.type("x");  // text and not the erase tool
    user.session.press(Key::escape);
    EXPECT_EQ(user.session.tool(), Tool::select);
    EXPECT_DOUBLE_EQ(user.session.answer().point->current("R1"), 3);
}

TEST(Session, AnEntryThatIsTooLongIsNotCutSilently) {
    User user;
    user.draw_small_circuit();
    user.click(user.middle({1, 0}, {1, 1}));
    const std::string before = user.session.netlist();

    // 320 digits, one by one as from the keyboard: the first 64 alone would be a valid value.
    user.session.press(Key::enter);
    for (int i = 0; i < 320; ++i) user.session.type("9");
    const std::string refused = user.session.status();
    EXPECT_NE(refused.find("at most 64 characters"), std::string::npos) << refused;
    user.session.press(Key::enter);
    user.session.press(Key::enter);
    EXPECT_TRUE(user.session.is_asking()) << "Enter does not take the part that fits in";
    EXPECT_EQ(user.session.status(), refused) << "the reason stays";
    EXPECT_EQ(user.session.netlist(), before);
    // Whoever corrects the text has seen what is there.
    for (int i = 0; i < 62; ++i) user.session.press(Key::backspace);
    EXPECT_EQ(user.session.status(), "value of R1, now 1 kohm: 99_");
    user.session.press(Key::enter);
    EXPECT_FALSE(user.session.is_asking());
    EXPECT_DOUBLE_EQ(user.session.answer().point->current("R1"), 9.0 / 99);

    // Several characters at once, as from an input method: what comes after the missing ones must not close the gap.
    user.session.press(Key::enter);
    user.session.type(std::string(60, '1'));
    user.session.type("22222");
    user.session.type("3");
    EXPECT_NE(user.session.status().find(" " + std::string(60, '1') + "_ "), std::string::npos) << user.session.status();
    user.session.press(Key::enter);
    EXPECT_TRUE(user.session.is_asking());
    user.session.press(Key::escape);
    EXPECT_FALSE(user.session.is_asking());
    // Nothing at all fits in.
    user.session.press(Key::enter);
    user.session.type(std::string(65, '4'));
    user.session.press(Key::enter);
    EXPECT_NE(user.session.status().find("at most 64 characters"), std::string::npos) << user.session.status();
    user.session.press(Key::backspace);
    user.session.type(std::string(64, '0').replace(62, 1, "."));
    EXPECT_EQ(user.session.status().find("at most"), std::string::npos) << "exactly 64 characters are allowed";
    user.session.press(Key::enter);
    EXPECT_NE(user.session.status().find("greater than 0"), std::string::npos) << user.session.status();
    user.session.press(Key::escape);
    EXPECT_DOUBLE_EQ(user.session.answer().point->current("R1"), 9.0 / 99);
}

TEST(Session, AFileNameThatIsTooLongIsNotCutSilently) {
    User user;
    user.draw_small_circuit();
    const auto picture = [&] {
        Canvas canvas(width, height);
        user.session.draw(canvas);
        return canvas.bitmap_file();
    };
    user.session.press(Key::save);
    for (std::size_t i = 0; i < longest_path; ++i) user.session.type("n");
    const std::string complete = picture();
    user.session.type("n");
    EXPECT_NE(picture(), complete) << "the refusal can be seen although the name is longer than the panel";
    user.session.press(Key::enter);
    EXPECT_TRUE(user.session.is_asking());
    EXPECT_FALSE(user.session.take_request()) << "it would be saved under another name";
    user.session.press(Key::backspace);
    const std::string shorter = picture();
    user.session.type("m");
    EXPECT_NE(picture(), shorter) << "the end of the name can be seen";
    user.session.press(Key::enter);
    const auto request = user.session.take_request();
    ASSERT_TRUE(request);
    EXPECT_EQ(request->path, std::string(longest_path - 1, 'n') + "m");
}

TEST(Session, MarkingTheReference) {
    User user;
    user.draw_small_circuit();
    user.session.pointer_moves({width - 5, 5});
    user.session.type("g");
    EXPECT_NE(user.session.status(), "");
    user.session.pointer_moves(user.session.spot_of({1, 0}));
    user.session.type("g");
    EXPECT_EQ(user.session.sheet().node_at({1, 0}), "0");
}

TEST(Session, FilesAndUnsavedChanges) {
    User user;
    EXPECT_TRUE(user.session.may_close());
    user.draw_small_circuit();
    EXPECT_TRUE(user.session.has_changes());
    user.session.press(Key::save);
    ASSERT_TRUE(user.session.is_asking()) << "there is no name yet";
    user.session.type("new.net");
    user.session.press(Key::enter);
    auto request = user.session.take_request();
    ASSERT_TRUE(request);
    EXPECT_TRUE(request->save);
    EXPECT_EQ(request->path, "new.net");
    EXPECT_FALSE(user.session.take_request());
    EXPECT_TRUE(user.session.has_changes()) << "until the file is written";
    user.session.saved("new.net");
    EXPECT_FALSE(user.session.has_changes());
    EXPECT_EQ(test::read(user.session.netlist()), user.session.sheet().circuit());

    user.session.type("r");
    user.drag({5, 0}, {5, 1});
    EXPECT_FALSE(user.session.may_close());
    EXPECT_TRUE(user.session.may_close()) << "the second time in a row";
    user.session.type("s");
    EXPECT_FALSE(user.session.may_close());
    user.session.press(Key::fit);
    EXPECT_FALSE(user.session.may_close());
    user.session.type("s");
    user.session.press(Key::open);
    EXPECT_FALSE(user.session.is_asking());
    user.session.press(Key::open);
    ASSERT_TRUE(user.session.is_asking());
    user.session.type("other.net");
    user.session.press(Key::enter);
    request = user.session.take_request();
    ASSERT_TRUE(request);
    EXPECT_FALSE(request->save);

    const std::string before = user.session.netlist();
    EXPECT_FALSE(user.session.open("other.net", "V1 a 0 1\nR1 a 0 x\n"));
    EXPECT_EQ(user.session.status().substr(0, 18), "other.net, line 2:");
    EXPECT_FALSE(user.session.open("other.net", "V1 a 0 1\nR1 a 0 1\nE1 b 0 a 0 1\n"));
    EXPECT_EQ(user.session.netlist(), before);
    EXPECT_EQ(user.session.path(), "new.net");
    EXPECT_TRUE(user.session.open("other.net", "V1 a 0 1\nR1 a 0 1\n"));
    EXPECT_FALSE(user.session.has_changes());
    EXPECT_EQ(user.session.path(), "other.net");
    user.session.press(Key::save);
    EXPECT_EQ(user.session.take_request()->path, "other.net");
}

TEST(Session, ViewCanBeMoved) {
    User user;
    user.draw_small_circuit();
    const Spot before = user.session.spot_of({0, 0});
    user.session.button_down({400, 300}, Button::right);
    user.session.pointer_moves({430, 310});
    user.session.button_up({450, 320}, Button::right);
    EXPECT_NEAR(user.session.spot_of({0, 0}).x, before.x + 50, 1e-9);
    EXPECT_NEAR(user.session.spot_of({0, 0}).y, before.y + 20, 1e-9);
    const Spot fixed = user.session.spot_of({1, 1});
    user.session.wheel(fixed, 2);
    EXPECT_NEAR(user.session.spot_of({1, 1}).x, fixed.x, 1e-9) << "the place under the pointer stays";
    user.session.press(Key::fit);
    for (const auto& [point, node] : user.session.sheet().nodes()) {
        const Spot spot = user.session.spot_of(point);
        EXPECT_TRUE(spot.x > 72 && spot.x < width && spot.y > 0 && spot.y < height - 104);
    }
}

TEST(Session, RandomUse) {
    // Whatever is done: no crash, the drawing can be saved and read back, and looking does not change it.
    std::mt19937 engine(7);
    const auto below = [&](unsigned limit) { return static_cast<int>(engine() % limit); };
    User user;
    Canvas canvas(width, height);
    const char* const texts[] = {"r", "v", "i", "c", "l", "d", "w", "s", "x", "t", "f", "g", "+", "-", "5", "4.7k", "-1", "\xc2\xb5", "?"};
    const Key keys[] = {Key::enter, Key::escape, Key::backspace, Key::remove, Key::fit, Key::undo, Key::redo, Key::open, Key::save, Key::save_as};
    int solved = 0;
    for (int round = 0; round < 6000; ++round) {
        Session& session = user.session;
        const Spot spot{static_cast<double>(below(900) - 50), static_cast<double>(below(700) - 50)};
        switch (below(10)) {
            case 0: session.press(keys[below(10)]); break;
            case 1: session.type(texts[below(19)]); break;
            case 2: session.wheel(spot, below(7) - 3); break;
            case 3: session.pointer_moves(spot); break;
            case 4: session.button_down(spot, below(4) == 0 ? Button::right : Button::left); break;
            case 5: session.button_up(spot, below(4) == 0 ? Button::right : Button::left); break;
            default: {
                const Point from{below(5), below(4)};
                user.drag(from, below(2) == 0 ? Point{from.x + 1, from.y} : Point{from.x, from.y + 1});
            }
        }
        if (const auto request = session.take_request()) {
            if (request->save) session.saved(request->path);
            else session.open(request->path, "V1 a 0 1\nR1 a 0 1\n");
        }
        if (session.answer().point) ++solved;
        if (round % 40 == 0) {
            const std::string before = session.netlist();
            session.draw(canvas);
            ASSERT_EQ(write_netlist(session.sheet().circuit()), before);
            const Circuit again = test::read(before);
            ASSERT_EQ(again, session.sheet().circuit()) << before;
            ASSERT_FALSE(Sheet(again).was_arranged());
        }
    }
    EXPECT_GT(solved, 100) << "otherwise the test would say little";
}

TEST(Session, DrawingShowsTheState) {
    User user;
    user.draw_small_circuit();
    const auto picture = [&] {
        Canvas canvas(width, height);
        user.session.draw(canvas);
        return canvas.bitmap_file();
    };
    user.session.pointer_moves({width - 5, 5});
    const std::string before = picture();
    EXPECT_EQ(picture(), before);
    user.session.pointer_moves(user.middle({1, 0}, {1, 1}));
    EXPECT_NE(picture(), before) << "the part under the pointer stands out";
    user.session.pointer_moves({width - 5, 5});
    user.session.press(Key::remove);
    EXPECT_NE(picture(), before);
}

// ---- canvas ------------------------------------------------------------------------------------------------------------

TEST(Canvas, ShapesStayInside) {
    Canvas canvas(20, 10);
    canvas.fill({1, 2, 3});
    const Color white{255, 255, 255};
    canvas.line({-1e300, 5}, {1e300, 5}, 2, white);
    canvas.disc({1e18, -1e18}, 5, white);
    canvas.line({std::nan(""), 0}, {5, 5}, 1, white);
    canvas.text({-50, -50}, 20, "edge", white);
    canvas.text({15, 5}, 1e6, "edge", white);
    canvas.fill({1, 2, 3});
    canvas.rectangle({2, 3}, 4, 2, white);
    int lit = 0;
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 20; ++x) lit += canvas.at(x, y).red == 255 ? 1 : 0;
    }
    EXPECT_EQ(lit, 8);
    EXPECT_EQ(canvas.at(2, 3).green, 255);
    EXPECT_EQ(canvas.at(5, 4).green, 255);
    EXPECT_EQ(canvas.at(6, 4).green, 2);
}

TEST(Canvas, EveryCharacterLooksDifferent) {
    std::map<std::string, std::string> seen;
    std::vector<std::string> characters = {"\xc2\xb5", "\xce\xa9", "\xc3\xa4"};
    for (char c = ' '; c < 127; ++c) characters.emplace_back(1, c);
    for (const std::string& character : characters) {
        Canvas canvas(40, 60);
        canvas.text({5, 5}, 24, character, {255, 255, 255});
        const auto [entry, is_new] = seen.emplace(canvas.bitmap_file(), character);
        EXPECT_TRUE(is_new) << "'" << character << "' looks like '" << entry->second << "'";
        EXPECT_EQ(Canvas::text_width(24, character), 24);
    }
}

TEST(Canvas, BitmapFile) {
    Canvas canvas(3, 2);
    canvas.fill({10, 20, 30});
    canvas.rectangle({0, 0}, 1, 1, {1, 2, 3});
    const std::string file = canvas.bitmap_file();
    ASSERT_EQ(file.size(), 54U + 2 * 12);
    EXPECT_EQ(file.substr(0, 2), "BM");
    EXPECT_EQ(file[18], 3);
    EXPECT_EQ(file[22], 2);
    EXPECT_EQ(file.substr(54, 3), (std::string{30, 20, 10})) << "the last row comes first, blue before red";
    EXPECT_EQ(file.substr(66, 3), (std::string{3, 2, 1}));
}

}  // namespace
}  // namespace nodewise::editor
