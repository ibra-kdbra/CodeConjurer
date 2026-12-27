#include "support.hpp"

namespace nodewise {
namespace {

using test::error_of;
using test::expect_balance;
using test::expect_close;
using test::read;

OperatingPoint solve(std::string_view netlist) {
    const Circuit circuit = read(netlist);
    OperatingPoint point = operating_point(circuit);
    expect_balance(circuit, point);
    return point;
}

// ---- small circuits with well-known results -------------------------------------------------------------------------

TEST(OperatingPoint, SingleResistor) {
    const OperatingPoint point = solve("V1 a 0 12\nR1 a 0 5\n");
    EXPECT_EQ(point.current("V1"), -2.4);
    EXPECT_EQ(point.power("V1"), -28.8);
    EXPECT_EQ(point.current("R1"), 2.4);
    EXPECT_EQ(point.power("R1"), 28.8);
    EXPECT_EQ(point.voltage("a"), 12);
    EXPECT_EQ(point.voltage("0"), 0);
    EXPECT_EQ(point.voltage("gnd", "a"), -12);
    EXPECT_EQ(point.delivered_power(), 28.8);
    EXPECT_EQ(point.absorbed_power(), 28.8);
    EXPECT_EQ(point.method(), OperatingPoint::Method::direct);
}

TEST(OperatingPoint, SeriesAndParallel) {
    const OperatingPoint series = solve("V1 a 0 12\nR1 a m 2\nR2 m 0 4\n");
    expect_close(series.current("R1"), 2, 1e-15);
    expect_close(series.part_result("R1").voltage, 4, 1e-15);
    expect_close(series.part_result("R2").voltage, 8, 1e-15);

    const OperatingPoint parallel = solve("V1 a 0 12\nR1 a 0 6\nR2 a 0 3\n");
    expect_close(parallel.current("R1"), 2, 1e-15);
    expect_close(parallel.current("R2"), 4, 1e-15);
    expect_close(parallel.current("V1"), -6, 1e-15);

    const OperatingPoint mixed = solve("V1 a 0 10\nR1 a m 2\nR2 m 0 6\nR3 m 0 3\n");
    expect_close(mixed.current("R1"), 2.5, 1e-15);
    expect_close(mixed.current("R2"), 5.0 / 6, 1e-15);
    expect_close(mixed.current("R3"), 5.0 / 3, 1e-15);
}

TEST(OperatingPoint, SeveralSources) {
    expect_close(solve("V1 a 0 5\nV2 c a 7\nR1 c 0 6\n").current("R1"), 2, 1e-15);
    const OperatingPoint opposed = solve("V1 a 0 5\nV2 a c 7\nR1 c 0 2\n");
    expect_close(opposed.current("R1"), -1, 1e-15);
    EXPECT_GT(opposed.power("V1"), 0) << "the weaker battery is being charged";
    expect_close(solve("V1 a 0 -10\nR1 a 0 5\n").current("R1"), -2, 1e-15);
}

TEST(OperatingPoint, Bridge) {
    const OperatingPoint point = solve("V1 a 0 10\nR1 a x 1\nR2 a y 2\nR3 x 0 3\nR4 y 0 4\nR5 x y 5\n");
    expect_close(point.voltage("x"), 126.0 / 17, 1e-15);
    expect_close(point.voltage("y"), 116.0 / 17, 1e-15);
    expect_close(point.current("V1"), -71.0 / 17, 1e-15);
    expect_close(point.current("R5"), 2.0 / 17, 1e-15);
    EXPECT_EQ(solve("V1 a 0 10\nR1 a x 1\nR2 a y 2\nR3 x 0 2\nR4 y 0 4\nR5 x y 5\n").current("R5"), 0) << "in balance";
}

// ---- shapes that need a general method --------------------------------------------------------------------------------

TEST(OperatingPoint, ALooseEndCarriesNoCurrent) {
    const OperatingPoint point = solve("V1 a 0 12\nR1 a 0 5\nR2 a loose 7\n");
    EXPECT_EQ(point.current("R1"), 2.4);
    EXPECT_EQ(point.current("R2"), 0);
    EXPECT_EQ(point.voltage("loose"), 12);
}

TEST(OperatingPoint, AWireAcrossAResistor) {
    const OperatingPoint point = solve("V1 a 0 12\nR1 a m 6\nR2 m 0 6\nW1 m 0\n");
    expect_close(point.current("R1"), 2, 1e-15);
    expect_close(point.current("W1"), 2, 1e-15);
    EXPECT_EQ(point.current("R2"), 0);
    EXPECT_EQ(point.power("W1"), 0);
}

TEST(OperatingPoint, TwoCircuitsThatShareTheReference) {
    const OperatingPoint point = solve("V1 a 0 12\nR1 a 0 5\nV2 b 0 3\nR2 b 0 1\n");
    EXPECT_EQ(point.current("R1"), 2.4);
    EXPECT_EQ(point.current("R2"), 3);
}

TEST(OperatingPoint, ALoopThatHangsOnOneNode) {
    const OperatingPoint point = solve("V1 a 0 12\nR1 a 0 5\nR2 a b 1\nR3 a b 2\n");
    EXPECT_EQ(point.current("R1"), 2.4);
    EXPECT_EQ(point.current("R2"), 0);
    EXPECT_EQ(point.current("R3"), 0);
}

TEST(OperatingPoint, BothEndsOnOneNode) {
    const OperatingPoint point = solve("V1 a 0 12\nR1 a 0 5\nR2 a a 1\nW1 a a\nC1 a a 1\nI1 a a 5\nG1 a a a 0 1\nD1 a a\n");
    for (const char* name : {"R2", "W1", "C1", "D1"}) EXPECT_EQ(point.current(name), 0) << name;
    EXPECT_EQ(point.current("I1"), 5);
    EXPECT_EQ(point.power("I1"), 0);
    EXPECT_EQ(point.current("V1"), -2.4);
}

TEST(OperatingPoint, VerySmallResistance) {
    const OperatingPoint point = solve("V1 a 0 12\nR1 a b 1e-6\nR2 b 0 5\n");
    expect_close(point.current("R1"), 12 / 5.000001, 1e-15);
    expect_close(point.part_result("R1").voltage, 12 / 5.000001 * 1e-6, 1e-15);
    expect_close(solve("V1 a 0 12\nR1 a 0 0.0002\n").current("R1"), 60000, 1e-15);
}

TEST(OperatingPoint, SmallCurrentsKeepTheirDigitsAndSign) {
    const OperatingPoint point = solve("V1 a 0 -1\nR1 a 0 7.5meg\n");
    expect_close(point.current("R1"), -1 / 7.5e6, 1e-15);
}

TEST(OperatingPoint, EighteenOrdersOfMagnitudeInOneCircuit) {
    // By hand: b and c are connected by 1 uohm, everything else is 1 Tohm.
    const OperatingPoint point = solve("V1 a 0 12\nR1 a b 1e12\nR2 b c 1e-6\nR3 c 0 1e12\nR4 a d 1e-6\nR5 d 0 1e12\nR6 b 0 1\n");
    const double through_r1 = 12 / (1e12 + 1 / (1 + 1 / (1e12 + 1e-6)));
    expect_close(point.current("R1"), through_r1, 1e-13);
    expect_close(point.current("R3"), through_r1 / (1 + 1e12 + 1e-6), 1e-13);
    expect_close(point.current("R2"), through_r1 / (1 + 1e12 + 1e-6), 1e-13);
    expect_close(point.current("R4"), 12 / (1e12 + 1e-6), 1e-13);
    expect_close(point.part_result("R4").voltage, 12e-18, 1e-13);
}

TEST(OperatingPoint, StoragesAtRest) {
    const OperatingPoint point = solve("V1 a 0 12\nR1 a b 5\nL1 b c 1m\nR2 c 0 1\nC1 c 0 1u\nC2 a c 1u\n");
    expect_close(point.current("L1"), 2, 1e-15);
    EXPECT_EQ(point.part_result("L1").voltage, 0);
    EXPECT_EQ(point.current("C1"), 0);
    expect_close(point.part_result("C2").voltage, 10, 1e-15);
}

TEST(OperatingPoint, WaveformsCountAtTimeZero) {
    EXPECT_EQ(solve("V1 a 0 sin(1 2 50 0 0 90)\nR1 a 0 1\n").voltage("a"), 3);
    EXPECT_EQ(solve("V1 a 0 sin(1 2 50)\nR1 a 0 1\n").voltage("a"), 1);
    EXPECT_EQ(solve("V1 a 0 pulse(3 5 1)\nR1 a 0 1\n").voltage("a"), 3);
    EXPECT_EQ(solve("V1 a 0 exp(4 5 1)\nR1 a 0 1\n").voltage("a"), 4);
    EXPECT_EQ(solve("V1 a 0 pwl(1 7 2 8)\nR1 a 0 1\n").voltage("a"), 7);
    EXPECT_EQ(solve("V1 a 0 9 pwl(1 7 2 8)\nR1 a 0 1\n").voltage("a"), 9) << "a DC value has priority";
    EXPECT_EQ(solve("V1 a 0\nR1 a 0 1\n").voltage("a"), 0);
}

// ---- sources ---------------------------------------------------------------------------------------------------------

TEST(OperatingPoint, CurrentSourceDirection) {
    // 1 A flows from a through the source to 0, so it is pulled out of a.
    const OperatingPoint point = solve("I1 a 0 1\nR1 a 0 5\n");
    EXPECT_EQ(point.voltage("a"), -5);
    EXPECT_EQ(point.current("I1"), 1);
    EXPECT_EQ(point.power("I1"), -5);
}

TEST(OperatingPoint, ControlledSources) {
    const std::string control = "V1 in 0 2\nR1 in m 100\nW1 m 0\n";  // 20 mA through W1
    EXPECT_EQ(solve(control + "E1 out 0 in 0 -10\nR2 out 0 1k\n").voltage("out"), -20);
    expect_close(solve(control + "G1 out 0 in 0 1m\nR2 out 0 1k\n").voltage("out"), -2, 1e-15);
    expect_close(solve(control + "F1 out 0 W1 50\nR2 out 0 10\n").voltage("out"), -10, 1e-15);
    expect_close(solve(control + "H1 out 0 W1 50\nR2 out 0 10\n").voltage("out"), 1, 1e-15);
    expect_close(solve(control + "F1 out 0 V1 50\nR2 out 0 10\n").voltage("out"), 10, 1e-15);
    // The sensing pair carries no current, and the power is that of the output pair.
    const OperatingPoint point = solve(control + "E1 out 0 x 0 3\nR2 out 0 6\nR3 in x 1meg\n");
    EXPECT_EQ(point.current("R3"), 0);
    expect_close(point.power("E1"), -6, 1e-15);
}

TEST(OperatingPoint, EveryKindOfControllingPart) {
    const std::string common = "I1 0 a 2\nR1 b 0 1\nF1 out 0 X 3\nR2 out 0 1\n";
    for (const char* sensor : {"V1 a b 0", "W1 a b", "L1 a b 1", "E1 a b b 0 0.5", "H1 a b H1 0.5"}) {
        std::string netlist = std::string(sensor) + "\n" + common;
        netlist.replace(netlist.find(" X "), 3, " " + std::string(sensor, 2) + " ");
        expect_close(solve(netlist).current("F1"), 6, 1e-15, sensor);
    }
}

TEST(OperatingPoint, SourcesControlledByThemselves) {
    // A transconductance across its own output is a resistor.
    expect_close(solve("V1 a 0 1\nR1 a b 1\nG1 b 0 b 0 1\n").voltage("b"), 0.5, 1e-15);
    // So is a current controlled voltage source that measures its own current.
    expect_close(solve("V1 a 0 1\nR1 a b 1\nH1 b 0 H1 1\n").voltage("b"), 0.5, 1e-15);
    // An amplifier with feedback: gain 1e6, ideal result 1 + 9.
    expect_close(solve("V1 in 0 1\nE1 out 0 in fb 1e6\nR1 out fb 9k\nR2 fb 0 1k\n").voltage("out"), 1 / (1e-6 + 0.1), 1e-14);
}

TEST(OperatingPoint, AControlledSourceCanMakeTheCircuitUnsolvable) {
    // Each source cancels the conductance of its resistor exactly, or up to the rounding of the numbers.
    for (const char* netlist :
         {"I1 0 a 1\nR1 a 0 1\nG1 a 0 a 0 -1\n", "I1 0 a 1\nR1 a 0 0.3\nG1 a 0 a 0 -3.3333333333333335\n",
          "I1 0 a 1\nR1 a 0 3e6\nR2 a 0 1.5e6\nG1 a 0 a 0 -1e-6\n", "E1 a 0 a 0 1\nR1 a 0 1\n",
          "V1 b 0 1\nR1 b a 0.1\nR2 a 0 0.7\nG1 a 0 a 0 -11.428571428571429\n",
          "V1 a 0 1\nR1 a b 49\nH1 b 0 H1 -49\n",
          ".options negr=1\nV1 a 0 1\nR1 a b 0.1\nR2 b c 0.2\nR3 c 0 -0.3\n"}) {
        const Error error = error_of(netlist);
        EXPECT_EQ(error.kind(), ErrorKind::singular) << netlist;
        ASSERT_EQ(error.names().size(), 1U) << netlist;
    }
    const Error error = error_of("I1 0 a 1\nR1 a 0 1\nG1 a 0 a 0 -1\n");
    EXPECT_EQ(error.names()[0], "a");
    EXPECT_NE(std::string(error.what()).find("the voltage of node 'a'"), std::string::npos) << error.what();
}

TEST(OperatingPoint, AlmostUnsolvableIsStillSolved) {
    // One part in 10^9 away from the singular case is a legitimate, if unusual, circuit.
    expect_close(solve("I1 0 a 1\nR1 a 0 1\nG1 a 0 a 0 -0.999999999\n").voltage("a"), 1e9, 1e-6);
    // Large and small resistances alone never make a circuit singular.
    solve("V1 a 0 1\nR1 a b 1e-6\nR2 b c 1e12\nR3 c d 1e-6\nR4 d 0 1e12\nG1 c 0 b 0 1e-12\n");
}

TEST(OperatingPoint, HugeAndTinyNumbers) {
    expect_close(solve("V1 a 0 1e100\nR1 a 0 1e-100\n").current("R1"), 1e200, 1e-15);
    EXPECT_EQ(solve("V1 a 0 1e-150\nR1 a b 1\nR2 b 0 1\n").voltage("b"), 0.5e-150);
    // The current, the power of one part and the power of all parts together that no number can hold.
    for (const char* netlist : {"V1 a 0 1e300\nR1 a 0 1e-300\n", "V1 a 0 1e200\nR1 a 0 1\n", "V1 a 0 1e154\nR1 a 0 1\nR2 a 0 1\n"}) {
        const Error error = error_of(netlist);
        EXPECT_EQ(error.kind(), ErrorKind::overflow) << netlist << error.what();
    }
}

TEST(OperatingPoint, SmallResultsBesideLargeOnes) {
    // Two circuits that share nothing but the reference.
    const OperatingPoint two = solve("V1 a 0 1e30\nR1 a 0 1\nV2 b 0 1\nR2 b 0 1\n");
    EXPECT_EQ(two.voltage("b"), 1);
    EXPECT_EQ(two.current("V2"), -1);
    // Every stage of this attenuator divides by about 10.9.
    std::string netlist = "V1 n0 0 1\n";
    for (int i = 0; i < 40; ++i) {
        const std::string end = " n" + std::to_string(i + 1) + " ";
        netlist += "Ra" + std::to_string(i) + " n" + std::to_string(i) + end + "9k\nRb" + std::to_string(i) + end + "0 1k\n";
    }
    const OperatingPoint point = solve(netlist);
    // Backwards from 1 V at the open end, with exact numbers.
    long double voltage = 1;
    long double current = 0;
    for (int i = 0; i < 40; ++i) {
        current += voltage / 1000;
        voltage += 9000 * current;
    }
    EXPECT_LT(voltage, 1e42L);
    expect_close(point.voltage("n40"), static_cast<double>(1 / voltage), 1e-14);
}

TEST(OperatingPoint, DifferencesOfAlmostEqualVoltages) {
    // 1 mA through 1 nano-ohm at 1000 V: the voltages of a and b are equal in the first 15 digits.
    const OperatingPoint point = solve("V1 a 0 1000\nR1 a b 1e-9\nR2 b 0 1e6\n");
    expect_close(point.voltage("a", "b"), 1e-12, 1e-14);
    EXPECT_EQ(point.voltage("a", "b"), point.part_result("R1").voltage);
    EXPECT_EQ(point.voltage("b", "a"), -point.voltage("a", "b"));
    EXPECT_EQ(point.value(Quantity::voltage("a", "b")), point.voltage("a", "b"));
    const OperatingPoint balanced = solve("V1 a 0 1\nR1 a x 3\nR2 x 0 7\nR3 a y 30\nR4 y 0 70\n");
    EXPECT_EQ(balanced.voltage("x", "y"), 0);
}

TEST(OperatingPoint, Scaling) {
    // All voltages in proportion to a source, also when they are far below any usual tolerance.
    const auto voltage = [](const std::string& source) {
        return solve("V1 a 0 " + source + "\nR1 a b 3\nR2 b 0 4\nR3 b c 5\nR4 c 0 6\n").voltage("c");
    };
    expect_close(voltage("1e-30"), voltage("1") * 1e-30, 1e-14);
}

TEST(OperatingPoint, NoVoltageMeansZeroEverywhere) {
    const OperatingPoint point = solve("V1 a 0 0\nR1 a b 3\nD1 b c\nR2 c 0 4\nD2 0 c\n");
    for (const NodeResult& node : point.nodes()) EXPECT_EQ(node.voltage, 0) << node.name;
    for (const PartResult& part : point.parts()) EXPECT_EQ(part.current, 0) << part.name;
}

TEST(OperatingPoint, ResultsAreFoundByName) {
    const OperatingPoint point = solve("V1 In 0 12\nRload In 0 5\n");
    EXPECT_EQ(point.current("rLOAD"), 2.4);
    EXPECT_EQ(point.value(Quantity::voltage("in", "0")), 12);
    EXPECT_EQ(point.value(Quantity::power("RLOAD")), 28.8);
    ASSERT_EQ(point.nodes().size(), 1U);
    EXPECT_EQ(point.nodes()[0].name, "In");
    EXPECT_EQ(error_of([&] { point.voltage("x"); }).kind(), ErrorKind::unknown_name);
    EXPECT_EQ(error_of([&] { point.current("x"); }).kind(), ErrorKind::unknown_name);
}

// ---- diodes ----------------------------------------------------------------------------------------------------------

constexpr const char* strict = ".options reltol=1e-9 gmin=1e-30\n";

TEST(Diode, ReferenceValues) {
    const OperatingPoint five = solve(std::string(strict) + "V1 a 0 5\nR1 a b 1k\nD1 b 0\n");
    expect_close(five.voltage("b"), 0.692887832, 1e-9);
    expect_close(five.current("D1"), 4.30711217e-3, 1e-9);
    EXPECT_EQ(five.method(), OperatingPoint::Method::newton);
    const OperatingPoint one = solve(std::string(strict) + "V1 a 0 1\nR1 a b 1k\nD1 b 0\n");
    expect_close(one.voltage("b"), 0.629440911, 1e-9);
    expect_close(one.current("D1"), 0.370559089e-3, 1e-8);
}

// Finds the voltage of a diode behind a resistor by halving an interval, without anything from the library.
double by_bisection(const std::function<double(double)>& diode_current, double source, double resistance) {
    double low = std::min(source, 0.0);
    double high = std::max(source, 0.0);
    for (int i = 0; i < 200; ++i) {
        const double middle = (low + high) / 2;
        ((source - middle) / resistance > diode_current(middle) ? low : high) = middle;
    }
    return low;
}

TEST(Diode, FollowsItsEquation) {
    constexpr double thermal = 1.380649e-23 / 1.602176634e-19;
    for (const double celsius : {-40.0, 27.0, 125.0}) {
        for (const double source : {-60.0, -20.0, -0.3, 0.0, 0.1, 0.5, 3.0, 1000.0}) {
            for (const double ohms : {0.1, 50.0, 1e6}) {
                const double scale = 1.8 * thermal * (celsius + 273.15);
                const auto current = [&](double v) {
                    return 2.5e-9 * std::expm1(v / scale) + 1e-12 * v -
                           1e-6 * (std::exp(-(v + 50) / scale) - std::exp(-50 / scale));
                };
                Circuit circuit = read(".model d d(is=2.5n n=1.8 bv=50 ibv=1u)\n.options reltol=1e-6\nD1 b 0 d\n");
                circuit.add(voltage_source("V1", "a", "0", source)).add(resistor("R1", "a", "b", ohms));
                circuit.set_temperature(celsius);
                const OperatingPoint point = operating_point(circuit);
                const double expected = by_bisection(current, source, ohms);
                EXPECT_NEAR(point.voltage("b"), expected, 1e-9 + 1e-9 * std::fabs(expected))
                    << celsius << " C, " << source << " V, " << ohms << " ohm";
                expect_balance(circuit, point);
            }
        }
    }
}

TEST(Diode, SeriesResistance) {
    const OperatingPoint inside = solve(std::string(strict) + ".model m d(rs=10)\nV1 a 0 5\nR1 a b 1k\nD1 b 0 m\n");
    const OperatingPoint outside = solve(std::string(strict) + "V1 a 0 5\nR1 a b 1k\nR2 b c 10\nD1 c 0\n");
    expect_close(inside.voltage("b"), outside.voltage("b"), 1e-9);
    expect_close(inside.current("D1"), outside.current("D1"), 1e-9);
}

TEST(Diode, CircuitsWithManyDiodes) {
    // A bridge rectifier, a long chain, diodes against each other, and a diode directly across a source.
    const OperatingPoint bridge = solve("V1 a b 10\nR1 b 0 1k\nD1 a p\nD2 b p\nD3 n a\nD4 n b\nRl p n 100\n");
    EXPECT_GT(bridge.voltage("p", "n"), 8);
    EXPECT_LT(bridge.voltage("p", "n"), 8.8);
    std::string chain = "V1 n0 0 50\nR1 n40 0 100\n";
    for (int i = 0; i < 40; ++i) chain += "D" + std::to_string(i) + " n" + std::to_string(i) + " n" + std::to_string(i + 1) + "\n";
    const OperatingPoint drops = solve(chain);
    expect_close(drops.voltage("n0", "n1"), drops.voltage("n39", "n40"), 1e-6);
    solve("V1 a 0 5\nD1 a b\nD2 c b\nR1 c 0 1k\n");
    solve("V1 a 0 0.8\nD1 a 0\n");
    solve("V1 a 0 100\nR1 a b 0.01\nD1 b 0\nD2 0 b\n");
}

TEST(Diode, CurrentForcedThroughIt) {
    const OperatingPoint point = solve(std::string(strict) + "I1 0 a 1m\nD1 a 0\n");
    expect_close(point.voltage("a"), 0.025864926 * std::log(1e-3 / 1e-14), 1e-7);
}

TEST(Diode, AFailureNamesTheRestlessNode) {
    const Error error = error_of(".options itl=1 reltol=1e-9\nV1 a 0 5\nR1 a busy 1\nD1 busy 0\n");
    EXPECT_EQ(error.kind(), ErrorKind::no_convergence);
    EXPECT_NE(std::string(error.what()).find("'busy'"), std::string::npos) << error.what();
}

constexpr double thermal_voltage = 1.380649e-23 / 1.602176634e-19 * 300.15;

TEST(Diode, SteppingHelpsWhenNewtonsMethodAloneDoesNot) {
    // G1 and R1 are a negative resistance, which sends the first method back and forth between the two bends of D1.
    const OperatingPoint shunted =
        solve(".model z d(bv=5 rs=1)\nV1 a 0 -38\nR1 a b 1k\nD1 0 b z\nG1 b a b a -5m\n");
    EXPECT_EQ(shunted.method(), OperatingPoint::Method::conductance_stepping);
    const double junction = shunted.part_result("D1").voltage - 1 * shunted.current("D1");
    expect_close(shunted.current("D1"), -1e-10 * std::exp(-(junction + 5) / thermal_voltage), 1e-9);
    // The voltage of a diode rises by a few tenths of a volt with every iteration, so 15 V are far away.
    const OperatingPoint raised = solve("V1 a 0 15\nD1 a 0\n");
    EXPECT_EQ(raised.method(), OperatingPoint::Method::source_stepping);
    expect_close(raised.current("D1"), 1e-14 * std::expm1(15 / thermal_voltage), 1e-9);
}

TEST(Diode, ACircuitWithoutSolution) {
    // G1 and R1 are a negative resistance of 250 ohm, which cannot feed the diode in either direction.
    EXPECT_EQ(error_of("V1 a 0 38\nR1 a b 1k\nD1 b 0\nG1 b a b a -5m\n").kind(), ErrorKind::no_convergence);
}

TEST(Diode, ACurrentBeyondAllNumbers) {
    const Error error = error_of("V1 a 0 50\nD1 a 0\n");
    EXPECT_EQ(error.kind(), ErrorKind::overflow);
    EXPECT_EQ(error.names(), std::vector<std::string>{"D1"});
}

}  // namespace
}  // namespace nodewise
