#include "support.hpp"

namespace nodewise {
namespace {

using test::error_of;
using test::read;
using Names = std::vector<std::string>;

void expect_fault(std::string_view netlist, ErrorKind kind, const Names& names) {
    const Error error = error_of(netlist);
    EXPECT_EQ(error.kind(), kind) << netlist << error.what();
    EXPECT_EQ(error.names(), names) << netlist << error.what();
    EXPECT_TRUE(is_circuit_fault(error.kind()));
    for (const std::string& name : names) EXPECT_NE(std::string(error.what()).find(name), std::string::npos) << error.what();
}

TEST(Structure, EmptyCircuit) { expect_fault("", ErrorKind::empty_circuit, {}); }

TEST(Structure, NoReference) { expect_fault("V1 a b 1\nR1 a b 1\n", ErrorKind::no_reference, {}); }

TEST(Structure, FloatingNodes) {
    expect_fault("V1 a 0 1\nR1 a 0 1\nR2 x y 1\nR3 y z 1\n", ErrorKind::floating_nodes, {"x", "y", "z"});
    expect_fault("V1 a 0 1\nR1 a 0 1\nV2 x y 1\nR2 x y 1\n", ErrorKind::floating_nodes, {"x", "y"});
    // A node that is only measured is not connected.
    expect_fault("V1 a 0 1\nR1 a 0 1\nE1 b 0 open 0 1\nR2 b 0 1\n", ErrorKind::floating_nodes, {"open"});
    EXPECT_NE(std::string(error_of("V1 a 0 1\nR1 a 0 1\nR2 x x 1\n").what()).find("node 'x' has no connection"), std::string::npos);
}

TEST(Structure, MinimalConductanceDoesNotHideAFloatingNode) {
    expect_fault(".options gmin=1\nV1 a 0 1\nR1 a 0 1\nD1 x y\n", ErrorKind::floating_nodes, {"x", "y"});
}

TEST(Structure, NoPathForTheCurrent) {
    expect_fault("I1 0 a 1\nC1 a 0 1\n", ErrorKind::no_current_path, {"a", "I1", "C1"});
    expect_fault("V1 in 0 1\nG1 a 0 in 0 1\n", ErrorKind::no_current_path, {"a", "G1"});
    expect_fault("V1 in 0 1\nR1 in 0 1\nF1 a 0 V1 1\nR2 a b 1\nR3 a b 2\n", ErrorKind::no_current_path, {"a", "b", "F1"});
    expect_fault("V1 a 0 1\nC1 a b 1\nC2 b 0 1\n", ErrorKind::no_current_path, {"b", "C1", "C2"});
}

TEST(Structure, LoopsOfSources) {
    expect_fault("V1 a 0 5\nV2 a 0 6\nR1 a 0 1\n", ErrorKind::source_loop, {"V1", "V2"});
    expect_fault("V1 a 0 5\nV2 a 0 5\nR1 a 0 1\n", ErrorKind::source_loop, {"V1", "V2"});  // the split is undefined
    expect_fault("V1 a 0 5\nW1 a b\nW2 b 0\n", ErrorKind::source_loop, {"V1", "W1", "W2"});
    expect_fault("V1 a 0 5\nL1 a 0 1\n", ErrorKind::source_loop, {"V1", "L1"});
    expect_fault("V1 a 0 5\nR1 a 0 1\nE1 b 0 a 0 2\nH1 b 0 V1 2\n", ErrorKind::source_loop, {"E1", "H1"});
    expect_fault("V1 a 0 5\nR1 a 0 1\nL1 a a 1\n", ErrorKind::source_loop, {"L1"});
}

TEST(Structure, LoopsOfWires) {
    expect_fault("V1 a 0 5\nR1 a 0 1\nW1 a b\nW2 b c\nW3 c a\nW4 c d\n", ErrorKind::wire_loop, {"W1", "W2", "W3"});
    expect_fault("V1 a 0 5\nW1 a b\nW2 b a\nV2 b 0 5\n", ErrorKind::wire_loop, {"W1", "W2"});
}

TEST(Structure, OnlyThePartsOfTheLoopAreNamed) {
    std::string netlist = "V1 n0 0 1\nR1 n0 0 1\n";
    for (int i = 0; i < 100; ++i) netlist += "W" + std::to_string(i) + " n" + std::to_string(i) + " n" + std::to_string(i + 1) + "\n";
    const Error error = error_of(netlist + "Wx n40 n42\n");
    EXPECT_EQ(error.names(), (Names{"W40", "W41", "Wx"}));
}

TEST(Structure, LongListsAreShortenedInTheText) {
    std::string netlist = "V1 a 0 1\nR1 a 0 1\n";
    for (int i = 0; i < 1000; ++i) netlist += "R" + std::to_string(i + 2) + " x" + std::to_string(i) + " x" + std::to_string(i + 1) + " 1\n";
    const Error error = error_of(netlist);
    EXPECT_EQ(error.names().size(), 1001U);
    EXPECT_LT(std::string(error.what()).size(), 300U);
}

TEST(Structure, ControlledSourcesCanTakeThePlaceOfAResistor) {
    // G1 is a conductance of 0.5 S, H1 a resistance of 5 ohm, and two sources G make a gyrator.
    EXPECT_EQ(operating_point(read("I1 0 a 1\nG1 a 0 a 0 0.5\n")).voltage("a"), 2);
    test::expect_close(operating_point(read("V1 a 0 1\nH1 a 0 H1 5\n")).current("H1"), 0.2, 1e-15);
    test::expect_close(operating_point(read("I1 0 a 3\nG1 a 0 b 0 2\nG2 b 0 a 0 2\nI2 0 b 5\n")).voltage("a"), 2.5, 1e-15);
    // Here the sources sense a difference inside of the group, or something else altogether.
    expect_fault("I1 0 a 1\nG1 a 0 a b 0.5\nR1 a b 1\n", ErrorKind::no_current_path, {"a", "b", "I1", "G1"});
    EXPECT_EQ(error_of("V1 a 0 1\nH1 a 0 H1 0\n").kind(), ErrorKind::singular);
}

TEST(Structure, ManyGroupsAreCheckedQuickly) {
    std::string netlist = "V1 a 0 1\nR1 a 0 1\n";
    for (int i = 0; i < 2000; ++i) netlist += "G" + std::to_string(i) + " x" + std::to_string(i) + " 0 x" + std::to_string(i) + " 0 1\n";
    EXPECT_EQ(operating_point(read(netlist)).voltage("x7"), 0);
}

TEST(Structure, StoragesInMotionAreNoFaults) {
    // Neither circuit has a state of rest, but both have a definite course from given initial values.
    const Circuit charged = read("I1 0 a 1m\nC1 a 0 1u ic=1\n.tran 1u 1m uic\n");
    EXPECT_EQ(error_of([&] { operating_point(charged); }).kind(), ErrorKind::no_current_path);
    check_structure(charged, charged.analyses()[0]);
    const Circuit rising = read("V1 a 0 1\nL1 a 0 1m\n.tran 1u 1m uic\n");
    EXPECT_EQ(error_of([&] { operating_point(rising); }).kind(), ErrorKind::source_loop);
    check_structure(rising, rising.analyses()[0]);
}

TEST(Structure, EveryAnalysisChecks) {
    const Circuit circuit = read("V1 a 0 1\nR1 a 0 1\nR2 x y 1\n");
    const DcSweep sweep{{"V1", 0, 1, 1}, {}};
    EXPECT_EQ(error_of([&] { dc_sweep(circuit, sweep); }).kind(), ErrorKind::floating_nodes);
    EXPECT_EQ(error_of([&] { ac_sweep(circuit, {}); }).kind(), ErrorKind::floating_nodes);
    EXPECT_EQ(error_of([&] { transient(circuit, {1, 1}); }).kind(), ErrorKind::floating_nodes);
    EXPECT_EQ(error_of([&] { transient(circuit, {1, 1, 0, true}); }).kind(), ErrorKind::floating_nodes);
    EXPECT_EQ(error_of([&] { check_structure(circuit); }).kind(), ErrorKind::floating_nodes);
}

}  // namespace
}  // namespace nodewise
