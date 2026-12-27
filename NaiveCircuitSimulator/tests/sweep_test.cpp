#include <complex>

#include "support.hpp"

namespace nodewise {
namespace {

using test::error_of;
using test::expect_close;
using test::read;

constexpr double pi = 3.14159265358979323846;

Table run_dc(std::string_view netlist) {
    const Circuit circuit = read(netlist);
    return dc_sweep(circuit, std::get<DcSweep>(circuit.analyses().at(0)), circuit.outputs());
}
AcTable run_ac(std::string_view netlist) {
    const Circuit circuit = read(netlist);
    return ac_sweep(circuit, std::get<AcSweep>(circuit.analyses().at(0)), circuit.outputs());
}

// ---- .dc -------------------------------------------------------------------------------------------------------------

TEST(DcSweep, VoltageSource) {
    const Table table = run_dc("V1 a 0 99\nR1 a b 1\nR2 b 0 1\n.dc V1 -1 1 0.5\n.print v(b) i(R1)\n");
    ASSERT_EQ(table.columns.size(), 3U);
    EXPECT_EQ(table.columns[0].name, "V1");
    EXPECT_EQ(table.columns[0].unit, "V");
    EXPECT_EQ(table.columns[2].unit, "A");
    EXPECT_EQ(table.column("v1"), (std::vector<double>{-1, -0.5, 0, 0.5, 1}));
    EXPECT_EQ(table.column("v(b)"), (std::vector<double>{-0.5, -0.25, 0, 0.25, 0.5}));
    EXPECT_EQ(error_of([&] { table.column("v(c)"); }).kind(), ErrorKind::unknown_name);
}

TEST(DcSweep, TheLastPointIsReachedInSpiteOfRounding) {
    // 0.1 is not a binary fraction: neither ten additions nor one division give exactly 1.
    const std::vector<double> values = run_dc("V1 a 0\nR1 a 0 1\n.dc V1 0 1 0.1\n").column("V1");
    ASSERT_EQ(values.size(), 11U);
    EXPECT_EQ(values.back(), 1);
    EXPECT_EQ(values[3], 3 * 0.1);
    EXPECT_EQ(run_dc("V1 a 0\nR1 a 0 1\n.dc V1 0 0.7 0.1\n").column("V1").back(), 0.7);
    EXPECT_EQ(run_dc("V1 a 0\nR1 a 0 1\n.dc V1 1 0 -0.1\n").rows.size(), 11U);
    EXPECT_EQ(run_dc("V1 a 0\nR1 a 0 1\n.dc V1 0 1 0.3\n").column("V1").back(), 3 * 0.3) << "1 is not a multiple";
    EXPECT_EQ(run_dc("V1 a 0\nR1 a 0 1\n.dc V1 2 2 1\n").rows.size(), 1U);
    EXPECT_EQ(run_dc("V1 a 0\nR1 a 0 1\n.dc V1 0 1 5\n").rows.size(), 1U);
    const std::vector<double> fine = run_dc("V1 a 0\nR1 a 0 1\n.dc V1 0 1 1e-5\n").column("V1");
    EXPECT_EQ(fine.size(), 100001U);
    EXPECT_EQ(fine.back(), 1);
}

TEST(DcSweep, CurrentSourceAndResistor) {
    const Table current = run_dc("I1 0 a 1\nR1 a 0 5\n.dc I1 0 2 1\n");
    EXPECT_EQ(current.columns[0].unit, "A");
    EXPECT_EQ(current.column("v(a)"), (std::vector<double>{0, 5, 10}));
    const Table resistor = run_dc("V1 a 0 12\nR1 a b 6\nR2 b 0 6\n.dc R2 2 6 2\n.print v(b)\n");
    EXPECT_EQ(resistor.columns[0].unit, "ohm");
    EXPECT_EQ(resistor.rows[0][1], 3);
    expect_close(resistor.rows[1][1], 4.8, 1e-15);
    expect_close(resistor.rows[2][1], 6, 1e-15);
}

TEST(DcSweep, TheFirstPartIsTheInnerLoop) {
    const Table table = run_dc("V1 a 0\nR1 a b 1\nR2 b 0 1\n.dc V1 0 2 2 R2 1 3 2\n.print v(b)\n");
    EXPECT_EQ(table.rows, (std::vector<std::vector<double>>{{0, 1, 0}, {2, 1, 1}, {0, 3, 0}, {2, 3, 1.5}}));
    EXPECT_EQ(table.columns[1].name, "R2");
}

TEST(DcSweep, EveryPointIsAnOperatingPoint) {
    const std::string parts = "R1 a b 100\nD1 b 0\nD2 b c\nR2 c 0 10\n.options reltol=1e-6\n";
    const Table table = run_dc("V1 a 0\n" + parts + ".dc V1 -5 5 0.25\n.print v(b) i(D2)\n");
    ASSERT_EQ(table.rows.size(), 41U);
    for (const std::vector<double>& row : table.rows) {
        Circuit circuit = read(parts);
        circuit.add(voltage_source("V1", "a", "0", row[0]));
        const OperatingPoint point = operating_point(circuit);
        EXPECT_NEAR(row[1], point.voltage("b"), 1e-9 + 1e-9 * std::fabs(row[1])) << row[0];
        EXPECT_NEAR(row[2], point.current("D2"), 1e-12 + 1e-9 * std::fabs(row[2])) << row[0];
    }
}

TEST(DcSweep, TooManyRowsAreRefusedAtOnce) {
    const Circuit circuit = read("V1 a 0\nR1 a 0 1\n");
    int calls = 0;
    const Receiver receiver{[&](const auto&) { ++calls; }, [&](const auto&) { ++calls; }};
    const DcSweep huge{{"V1", 0, 1, 1e-300}, {}};
    EXPECT_EQ(error_of([&] { dc_sweep(circuit, huge, {}, receiver); }).kind(), ErrorKind::limit_exceeded);
    const DcSweep nested{{"V1", 0, 9, 1}, DcSweep::Axis{"R1", 1, 10, 1}};
    EXPECT_EQ(error_of([&] { dc_sweep(circuit, nested, {}, receiver, {99}); }).kind(), ErrorKind::limit_exceeded);
    EXPECT_EQ(calls, 0);
    dc_sweep(circuit, nested, {}, receiver, {100});
    EXPECT_EQ(calls, 101);
}

TEST(DcSweep, AnErrorNamesThePoint) {
    const Error error = error_of([] {
        run_dc(".options negr=1\nV1 a 0 1\nR1 a b 5\nR2 b 0 1\n.dc R2 -6 -4 1\n");
    });
    EXPECT_EQ(error.kind(), ErrorKind::singular);
    EXPECT_NE(std::string(error.what()).find("R2 = -5 ohm"), std::string::npos) << error.what();
}

TEST(DcSweep, ResultsBeyondAllNumbers) {
    const Error error = error_of([] { run_dc("V1 a 0 1\nR1 a 0 1\n.dc V1 1 1e200 9e199\n.print p(R1)\n"); });
    EXPECT_EQ(error.kind(), ErrorKind::overflow) << error.what();
    EXPECT_NE(std::string(error.what()).find("p(R1)"), std::string::npos) << error.what();
}

// ---- .ac -------------------------------------------------------------------------------------------------------------

TEST(AcSweep, LowPass) {
    const AcTable table = run_ac("V1 a 0 dc 3 ac 1\nR1 a b 1k\nC1 b 0 1u\n.ac lin 1 159.1549431 159.1549431\n.print v(b)\n");
    ASSERT_EQ(table.rows.size(), 1U);
    const std::complex<double> value = table.rows[0][1];
    expect_close(std::abs(value), 0.707106781, 1e-9);
    expect_close(decibel(value), -3.01029996, 1e-8);
    expect_close(phase_degrees(value), -45, 1e-9);
    EXPECT_EQ(table.columns[0].name, "frequency");
}

TEST(AcSweep, EveryKindOfPartAgainstComplexArithmetic) {
    // A ladder calculated by hand from its end, with a controlled source in front.
    const Circuit circuit = read(
        "V1 in 0 ac 2 30\nG1 0 a in 0 0.5\nR1 a 0 4\nL1 a b 3m ic=1\nR2 b c 7\nC1 c 0 20u\n"
        "E1 d 0 c 0 3\nH1 e 0 L1 2\nF1 f 0 L1 5\nW1 f g\nR3 g 0 1\nR4 d 0 1\nR5 e 0 1\nI1 0 h ac 1 -90\nR6 h 0 2\n");
    const AcTable table = ac_sweep(circuit, {AcSweep::Spacing::decade, 5, 1, 1e6},
                                   {Quantity::voltage("a"), Quantity::voltage("a", "b"), Quantity::current("L1"),
                                    Quantity::current("C1"), Quantity::voltage("d"), Quantity::voltage("e"),
                                    Quantity::voltage("g"), Quantity::voltage("h"), Quantity::current("W1")});
    ASSERT_EQ(table.rows.size(), 31U);
    using Complex = std::complex<double>;
    for (const auto& row : table.rows) {
        const Complex s(0, 2 * pi * row[0].real());
        const Complex chain = s * 3e-3 + 7.0 + 1.0 / (s * 20e-6);
        const Complex drive = 0.5 * std::polar(2.0, pi / 6);
        const Complex a = drive / (1.0 / 4 + 1.0 / chain);
        const Complex current = a / chain;
        const Complex expected[] = {a, current * s * 3e-3, current, current, 3.0 * current / (s * 20e-6), 2.0 * current,
                                    -5.0 * current, Complex(0, -2), -5.0 * current};
        for (std::size_t i = 0; i < std::size(expected); ++i)
            EXPECT_LE(std::abs(row[i + 1] - expected[i]), 1e-13 * std::abs(expected[i])) << table.columns[i + 1].name << " at " << row[0];
    }
}

TEST(AcSweep, DeepInTheStopBand) {
    // Far above the corner each of the 8 stages divides by 2 pi f R C, 1.6e36 in all at 1 GHz. That is little, not nothing.
    std::string netlist = "V1 n0 0 ac 1\n.ac dec 1 1meg 1g\n.print v(n8) i(R8)\n";
    for (int i = 1; i <= 8; ++i) {
        const std::string stage = std::to_string(i);
        netlist += "R" + stage + " n" + std::to_string(i - 1) + " n" + stage + " 1k\nC" + stage + " n" + stage + " 0 1u\n";
    }
    for (const auto& row : run_ac(netlist).rows) {
        // Backwards from 1 V at the open end.
        const std::complex<double> susceptance(0, 2 * pi * row[0].real() * 1e-6);
        std::complex<double> voltage = 1;
        std::complex<double> current = 0;
        for (int i = 0; i < 8; ++i) {
            current += voltage * susceptance;
            voltage += current * 1e3;
        }
        EXPECT_LE(std::abs(row[1] * voltage - 1.0), 1e-13) << row[0];
        EXPECT_LE(std::abs(row[2] * voltage / susceptance - 1.0), 1e-13) << row[0];
    }
}

TEST(AcSweep, Resonance) {
    const double resonance = 1 / (2 * pi * std::sqrt(1e-3 * 1e-6));
    expect_close(resonance, 5032.92121, 1e-9);
    const Circuit circuit = read("V1 a 0 ac 1\nR1 a b 10\nL1 b c 1m\nC1 c 0 1u\n");
    const AcTable table = ac_sweep(circuit, {AcSweep::Spacing::linear, 3, resonance * 0.99, resonance * 1.01}, {Quantity::current("R1")});
    expect_close(std::abs(table.rows[1][1]), 0.1, 1e-12);
    EXPECT_LT(std::abs(table.rows[0][1]), 0.0999);
    EXPECT_LT(std::abs(table.rows[2][1]), 0.0999);
}

TEST(AcSweep, Frequencies) {
    const auto frequencies = [](const std::string& sweep) {
        std::vector<double> list;
        for (const auto& row : run_ac("V1 a 0 ac 1\nR1 a 0 1\n.ac " + sweep + "\n").rows) list.push_back(row[0].real());
        return list;
    };
    const std::vector<double> decades = frequencies("dec 1 1 1meg");
    ASSERT_EQ(decades.size(), 7U);
    for (int i = 0; i < 7; ++i) expect_close(decades[static_cast<std::size_t>(i)], std::pow(10, i), 1e-15);
    EXPECT_EQ(decades.back(), 1e6);
    EXPECT_EQ(frequencies("dec 10 1 1000").size(), 31U);
    EXPECT_EQ(frequencies("oct 1 1 8"), (std::vector<double>{1, 2, 4, 8}));
    EXPECT_EQ(frequencies("oct 3 1 2").size(), 4U);
    EXPECT_EQ(frequencies("dec 1 1 50"), (std::vector<double>{1, 10}));
    EXPECT_EQ(frequencies("lin 5 1 2"), (std::vector<double>{1, 1.25, 1.5, 1.75, 2}));
    EXPECT_EQ(frequencies("lin 1 7 9"), std::vector<double>{7});
    EXPECT_EQ(frequencies("dec 5 7 7"), std::vector<double>{7});
    EXPECT_EQ(frequencies("dec 1 1e-200 1e200").size(), 401U) << "the ratio of the frequencies exceeds the numbers";
    EXPECT_EQ(error_of([&] { frequencies("dec 100000000 1 10"); }).kind(), ErrorKind::limit_exceeded);
    EXPECT_EQ(error_of([&] { frequencies("lin 18446744073709551615 1 10"); }).kind(), ErrorKind::limit_exceeded);
}

TEST(AcSweep, DiodesAreReplacedByTheirSlope) {
    const char* const netlist =
        ".options reltol=1e-9 gmin=1e-30\n.model d d(rs=3 cjo=10n)\nI1 0 a dc 2.5864926m ac 1\nD1 a 0 d\n"
        ".ac lin 1 1meg 1meg\n.print v(a) i(D1)\n";
    const AcTable table = run_ac(netlist);
    const std::complex<double> junction(0.1, 2 * pi * 1e6 * 10e-9);  // 2.586 mA / 25.86 mV
    EXPECT_LE(std::abs(table.rows[0][1] - (3.0 + 1.0 / junction)), 1e-7 * std::abs(table.rows[0][1]));
    EXPECT_LE(std::abs(table.rows[0][2] - 1.0), 1e-14);
}

TEST(AcSweep, SourcesWithoutAcValueAreSilent) {
    const AcTable table = run_ac("V1 a 0 5\nR1 a b 1\nR2 b 0 1\nI1 b 0 1\n.ac dec 1 1 1\n");
    for (std::size_t i = 1; i < table.columns.size(); ++i) EXPECT_EQ(table.rows[0][i], 0.0);
}

TEST(AcSweep, AnUndampedResonatorHasNoAnswerAtItsResonance) {
    const Circuit circuit = read("I1 0 a ac 1\nL1 a 0 1\nC1 a 0 1\nR1 b a 1\n");
    const double resonance = 1 / (2 * pi);
    const Error error = error_of([&] { ac_sweep(circuit, {AcSweep::Spacing::linear, 1, resonance, resonance}); });
    EXPECT_EQ(error.kind(), ErrorKind::singular) << error.what();
    ac_sweep(circuit, {AcSweep::Spacing::linear, 1, resonance * 1.001, resonance * 1.001});
}

TEST(AcValues, PhaseAndDecibel) {
    EXPECT_EQ(phase_degrees({1, 0}), 0);
    EXPECT_EQ(phase_degrees({0, 1}), 90);
    EXPECT_EQ(phase_degrees({0, -1}), -90);
    EXPECT_EQ(phase_degrees({-1, 0}), 180);
    EXPECT_EQ(phase_degrees({-1, -0.0}), 180);
    EXPECT_EQ(phase_degrees({0, 0}), 0);
    EXPECT_GT(phase_degrees({-1, -1e-3}), -180);
    EXPECT_EQ(decibel({10, 0}), 20);
    EXPECT_EQ(decibel({0, 0}), -std::numeric_limits<double>::infinity());
}

}  // namespace
}  // namespace nodewise
