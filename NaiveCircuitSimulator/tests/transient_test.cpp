#include <complex>

#include "nodewise/quantity.hpp"
#include "support.hpp"

namespace nodewise {
namespace {

using test::error_of;
using test::expect_close;
using test::read;

constexpr double pi = 3.14159265358979323846;

Table run(std::string_view netlist) {
    const Circuit circuit = read(netlist);
    return transient(circuit, std::get<TransientRun>(circuit.analyses().at(0)), circuit.outputs());
}

// The largest difference between a column and a function of time.
double worst(const Table& table, const std::function<double(double)>& expected, std::size_t column = 1) {
    double most = 0;
    for (const std::vector<double>& row : table.rows) most = std::max(most, std::fabs(row[column] - expected(row[0])));
    return most;
}

// ---- known courses ---------------------------------------------------------------------------------------------------

TEST(Transient, ChargingACapacitor) {
    const Table table = run(".options reltol=1e-7\nV1 a 0 5\nR1 a b 1k\nC1 b 0 1u ic=0\n.tran 1m 5m uic\n.print v(b) i(C1)\n");
    ASSERT_EQ(table.rows.size(), 6U);
    EXPECT_EQ(table.columns[0].name, "time");
    EXPECT_EQ(table.rows[0], (std::vector<double>{0, 0, 5e-3}));
    expect_close(table.rows[1][1], 3.160602794, 3e-6);
    expect_close(table.rows[2][1], 4.323323584, 3e-6);
    expect_close(table.rows[5][1], 4.966310265, 3e-6);
    EXPECT_LT(worst(table, [](double t) { return 5 * (1 - std::exp(-t / 1e-3)); }), 2e-5);
    EXPECT_LT(worst(table, [](double t) { return 5e-3 * std::exp(-t / 1e-3); }, 2), 2e-8);
}

TEST(Transient, TheDefaultToleranceGivesThreeDigits) {
    const Table table = run("V1 a 0 5\nR1 a b 1k\nC1 b 0 1u ic=0\n.tran 0.1m 5m uic\n.print v(b)\n");
    EXPECT_LT(worst(table, [](double t) { return 5 * (1 - std::exp(-t / 1e-3)); }), 5e-3);
}

TEST(Transient, DampedOscillation) {
    const Table table = run(
        ".options reltol=1e-7\nV1 a 0 1\nR1 a b 10\nL1 b c 1m ic=0\nC1 c 0 1u ic=0\n"
        ".tran 0.5u 300u uic\n.print v(c) i(L1)\n");
    const double decay = 10 / (2 * 1e-3);
    const double omega = std::sqrt(1e9 - decay * decay);
    EXPECT_LT(worst(table, [&](double t) {
                  return 1 - std::exp(-decay * t) * (std::cos(omega * t) + decay / omega * std::sin(omega * t));
              }), 1e-5);
    EXPECT_LT(worst(table, [&](double t) { return std::exp(-decay * t) * std::sin(omega * t) / (omega * 1e-3); }, 2), 1e-6);
    expect_close(table.rows[200][1], 1.604565789, 1e-5);
    const std::vector<double> voltage = table.column("v(c)");
    const auto peak = std::max_element(voltage.begin(), voltage.end());
    expect_close(*peak, 1.604679066, 1e-5);
    EXPECT_NEAR(static_cast<double>(peak - voltage.begin()) * 0.5e-6, 100.611486e-6, 0.5e-6);
}

TEST(Transient, StartsFromTheOperatingPoint) {
    const Table table = run("V1 a 0 12\nR1 a b 5\nL1 b c 1m\nR2 c 0 1\nC1 c 0 1u\n.tran 1u 100u\n.print v(c) i(L1) i(C1)\n");
    EXPECT_LT(worst(table, [](double) { return 2; }), 1e-12);
    EXPECT_LT(worst(table, [](double) { return 2; }, 2), 1e-12);
    EXPECT_LT(worst(table, [](double) { return 0; }, 3), 1e-12);
}

TEST(Transient, InitialValuesThatDefaultToZero) {
    const Table table = run("V1 a 0 1\nR1 a b 1k\nC1 b 0 1u\nR2 a c 1k\nL1 c 0 1\n.tran 1u 10u uic\n.print v(b) i(L1) v(c)\n");
    EXPECT_EQ(table.rows[0], (std::vector<double>{0, 0, 0, 1}));
}

TEST(Transient, InitialValuesHoldAtTimeZero) {
    // Behind several storages the first change is of higher order, 3 v(b) and 4 i(L2) in units of the short start.
    const Table table = run(
        "V1 a 0 1\nL1 a b 1\nC1 b 0 1\nL2 b c 1\nC2 c 0 1\nL3 c d 1\nC3 d 0 1 ic=2\nR1 d 0 1\n"
        ".tran 1 3 uic\n.print i(L1) v(b) i(L2) v(c) i(L3) v(d)\n");
    for (std::size_t i = 1; i <= 5; ++i) EXPECT_NEAR(table.rows[0][i], 0, 1e-40) << table.columns[i].name;
    EXPECT_EQ(table.rows[0][6], 2);
}

TEST(Transient, InitialCurrentOfAnInductor) {
    const Table table = run(".options reltol=1e-7\nR1 a 0 10\nL1 a 0 1m ic=2\n.tran 10u 500u uic\n.print i(L1) v(a)\n");
    EXPECT_LT(worst(table, [](double t) { return 2 * std::exp(-t / 1e-4); }), 1e-5);
    EXPECT_LT(worst(table, [](double t) { return -20 * std::exp(-t / 1e-4); }, 2), 1e-4);
}

TEST(Transient, InitialValuesThatContradictTheCircuit) {
    // C1 is at 3 V but lies directly across 5 V: it is recharged at once. The others share their charge.
    const Table direct = run("V1 a 0 5\nR1 a 0 1\nC1 a 0 1u ic=3\n.tran 1u 10u uic\n.print v(a) i(C1)\n");
    for (const std::vector<double>& row : direct.rows) {
        EXPECT_EQ(row[1], 5) << row[0];
        EXPECT_NEAR(row[2], 0, 1e-9) << row[0];
    }
    const Table shared = run("R1 a 0 1k\nC1 a 0 1u ic=3\nC2 a 0 2u ic=0\n.tran 1u 10u uic\n.print v(a)\n");
    expect_close(shared.rows[0][1], 1, 1e-6);
    expect_close(shared.rows[10][1], std::exp(-10e-6 / 3e-3), 1e-5);
}

TEST(Transient, CapacitorsInALoopWithASource) {
    // The current of a capacitor directly at a ramp jumps at every corner and is constant in between.
    const Table table = run("V1 a 0 pwl(0 0 1m 1 2m 1 3m 0)\nC1 a 0 1u\n.tran 0.25m 4m\n.print i(C1)\n");
    for (const std::vector<double>& row : table.rows) {
        const double t = row[0];
        if (std::fmod(t, 1e-3) < 1e-9) continue;  // on a corner either side is right
        const double expected = t < 1e-3 ? 1e-3 : t < 2e-3 ? 0 : t < 3e-3 ? -1e-3 : 0;
        EXPECT_NEAR(row[1], expected, 1e-9) << t;
    }
}

TEST(Transient, InductorInSeriesWithACurrentSource) {
    const Table table = run("I1 0 a pwl(0 0 1m 1 2m 1)\nL1 a 0 2\n.tran 0.3m 2m\n.print v(a)\n");
    EXPECT_NEAR(table.rows[1][1], 2000, 1e-3);
    EXPECT_NEAR(table.rows[3][1], 2000, 1e-3);
    EXPECT_NEAR(table.rows[4][1], 0, 1e-3);
}

TEST(Transient, AgreesWithTheAcAnalysis) {
    const std::string parts = "R1 a b 50\nL1 b c 2m\nR2 c 0 200\nC1 c 0 1u\n";
    const Circuit circuit = read(".options reltol=1e-6\nV1 a 0 ac 3 sin(0 3 1k)\n" + parts);
    const std::complex<double> amplitude =
        ac_sweep(circuit, {AcSweep::Spacing::linear, 1, 1000, 1000}, {Quantity::voltage("c")}).rows[0][1];
    // After 20 periods the start has decayed by e^-45 or more.
    const Table table = transient(circuit, {10e-6, 21e-3, 20e-3}, {Quantity::voltage("c")});
    ASSERT_EQ(table.rows.size(), 101U);
    EXPECT_LT(worst(table, [&](double t) { return (amplitude * std::polar(1.0, 2 * pi * 1000 * t)).imag(); }),
              1e-4 * std::abs(amplitude));
}

TEST(Transient, Rectifier) {
    const Table table = run("V1 a 0 sin(0 10 50)\nD1 a b\nC1 b 0 100u\nR1 b 0 1k\n.tran 0.1m 100m 60m\n.print v(b) v(a) i(D1)\n");
    for (const std::vector<double>& row : table.rows) {
        EXPECT_GT(row[1], 7.5);
        EXPECT_LT(row[1], 9.5);
        EXPECT_GT(row[3], -1e-5);
        const bool blocks = row[2] < row[1] - 0.1;
        EXPECT_TRUE(!blocks || row[3] < 1e-9) << "current through the blocking diode at " << row[0];
    }
}

TEST(Transient, JunctionCapacitance) {
    // Far below its knee, a diode is only its capacitance.
    const Table table = run(
        ".options reltol=1e-6 gmin=0\n.model d d(is=1e-20 cjo=1n rs=1)\nV1 a 0 -5\nR1 a b 1k\nD1 b 0 d\n.tran 0.1u 5u uic\n.print v(b)\n");
    // One ohm of the diode divides the step at time 0.
    EXPECT_LT(worst(table, [](double t) { return -5 * (1 - 1000.0 / 1001 * std::exp(-t / 1.001e-6)); }), 1e-4);
}

// ---- waveforms -------------------------------------------------------------------------------------------------------

Table source(const std::string& waveform, const std::string& analysis) {
    return run("V1 a 0 " + waveform + "\nR1 a 0 1\n.tran " + analysis + "\n");
}

TEST(Waveforms, Sine) {
    const Table table = source("sin(1 2 50 5m 20 30)", "0.1m 50m");
    // Between the calculated points, the output is interpolated.
    EXPECT_LT(worst(table, [](double t) {
                  if (t < 5e-3) return 1 + 2 * std::sin(pi / 6);
                  const double running = t - 5e-3;
                  return 1 + 2 * std::exp(-20 * running) * std::sin(2 * pi * 50 * running + pi / 6);
              }), 1e-3);
}

TEST(Waveforms, Pulse) {
    const Table table = source("pulse(1 5 2m 1m 2m 3m 10m)", "0.5m 25m");
    EXPECT_LT(worst(table, [](double t) {
                  if (t < 2e-3) return 1.0;
                  double running = std::fmod(t - 2e-3 + 1e-12, 10e-3);
                  if (running < 1e-3) return 1 + 4 * running / 1e-3;
                  if (running < 4e-3) return 5.0;
                  if (running < 6e-3) return 5 - 4 * (running - 4e-3) / 2e-3;
                  return 1.0;
              }), 1e-6);
}

TEST(Waveforms, PulseDefaults) {
    // Rise and fall take one print step; without a width the source stays high.
    const Table step = source("pulse(0 1 1m)", "0.1m 3m");
    EXPECT_EQ(step.rows[10][1], 0);
    EXPECT_NEAR(step.rows[11][1], 1, 1e-9);
    EXPECT_EQ(step.rows[30][1], 1);
    const Table single = source("pulse(0 1 1m 0 0 1m)", "0.1m 5m");
    EXPECT_NEAR(single.rows[21][1], 1, 1e-9);
    EXPECT_NEAR(single.rows[22][1], 0, 1e-9);
    EXPECT_EQ(single.rows[50][1], 0);
}

TEST(Waveforms, APulseThatDoesNotFitItsPeriod) {
    const Circuit circuit = read("V1 a 0 pulse(0 1 0 0 0 1m 1.5m)\nR1 a 0 1\n");
    transient(circuit, {0.1e-3, 5e-3});
    const Error error = error_of([&] { transient(circuit, {0.5e-3, 5e-3}); });
    EXPECT_EQ(error.kind(), ErrorKind::invalid_value) << error.what();
}

TEST(Waveforms, Exponential) {
    const Table table = source("exp(1 3 1m 2m 5m 1m)", "0.2m 12m");
    EXPECT_LT(worst(table, [](double t) {
                  double value = 1;
                  if (t > 1e-3) value += 2 * (1 - std::exp(-(t - 1e-3) / 2e-3));
                  if (t > 5e-3) value -= 2 * (1 - std::exp(-(t - 5e-3) / 1e-3));
                  return value;
              }), 1e-3);
}

TEST(Waveforms, PiecewiseLinear) {
    const Table table = source("pwl(1m 2 3m 4 3.5m -1)", "0.25m 5m");
    EXPECT_LT(worst(table, [](double t) {
                  if (t <= 1e-3) return 2.0;
                  if (t <= 3e-3) return 2 + (t - 1e-3) / 1e-3;
                  if (t <= 3.5e-3) return 4 - 5 * (t - 3e-3) / 0.5e-3;
                  return -1.0;
              }), 1e-9);
}

TEST(Waveforms, ShortPulsesAreNotSkipped) {
    // 1 ns within a second: the integral over the pulse charges the capacitor.
    const Table table = run("I1 0 a pulse(0 1 0.5 1n 1n 1n)\nC1 a 0 1n\nR1 a 0 1g\n.tran 0.1 1\n.print v(a)\n");
    EXPECT_NEAR(table.rows[4][1], 0, 1e-9);
    expect_close(table.rows[6][1], 2 * std::exp(-0.1), 1e-3);
}

// ---- rows of output --------------------------------------------------------------------------------------------------

TEST(Transient, RowsAreMultiplesOfTheStep) {
    const Table table = source("sin(0 1 50)", "0.1 1 0.35");
    std::vector<double> times;
    for (const std::vector<double>& row : table.rows) times.push_back(row[0]);
    ASSERT_EQ(times.size(), 7U);
    EXPECT_NEAR(times.front(), 0.4, 1e-15);
    EXPECT_EQ(times.back(), 1);
    EXPECT_EQ(source("1", "0.3 1").rows.size(), 4U);
    EXPECT_EQ(source("1", "1 1").rows.size(), 2U);
    EXPECT_EQ(source("1", "0.1 0.7").rows.size(), 8U);
    EXPECT_EQ(source("1", "0.1 1 0.4").rows.size(), 7U);
}

TEST(Transient, Limits) {
    const Circuit circuit = read("V1 a 0 sin(0 1 1meg)\nR1 a 0 1\n");
    EXPECT_EQ(error_of([&] { transient(circuit, {1e-9, 1}); }).kind(), ErrorKind::limit_exceeded);
    EXPECT_EQ(error_of([&] { transient(circuit, {1, 1e6}); }).kind(), ErrorKind::limit_exceeded) << "10^12 periods";
    RunLimits limits;
    limits.steps = 1000;
    EXPECT_EQ(error_of([&] { transient(circuit, {1e-3, 1e-3}, {}, limits); }).kind(), ErrorKind::limit_exceeded);
    // Known before the first row, not after millions of steps.
    const Circuit slow = read(".options maxstep=1e-11\nV1 a 0 1\nR1 a 0 1\n");
    bool any_row = false;
    const Receiver receiver = {[](const std::vector<Column>&) {}, [&](const std::vector<double>&) { any_row = true; }};
    EXPECT_EQ(error_of([&] { transient(slow, {1e-3, 1}, {}, receiver); }).kind(), ErrorKind::limit_exceeded);
    EXPECT_FALSE(any_row);
    // Times whose products with other values are no longer numbers.
    for (const double stop : {1e-300, 1e306}) {
        EXPECT_EQ(error_of([&] { transient(slow, {stop, stop}); }).kind(), ErrorKind::invalid_value) << stop;
    }
}

TEST(Transient, RowsWhereDiodesSwitch) {
    // Without a capacitance every row is an operating point of its own. This voltage crosses 6 V within 0.1 us.
    const std::string parts = "D1 a 0 z\nR1 a 0 1k\n.model z d(is=1e-14 bv=5 ibv=1m rs=0.1)\n";
    const Table table = run("I1 0 a sin(0 1 10k)\n" + parts + ".tran 2u 400u\n.print v(a) i(D1)\n");
    ASSERT_EQ(table.rows.size(), 201U);
    for (const std::vector<double>& row : table.rows) {
        Circuit circuit = read(parts);
        circuit.add(current_source("I1", "0", "a", std::sin(2 * pi * 1e4 * row[0])));
        const OperatingPoint point = operating_point(circuit);
        EXPECT_NEAR(row[1], point.voltage("a"), 1e-3 * std::fabs(point.voltage("a")) + 1e-6) << row[0];
        EXPECT_NEAR(row[2], point.current("D1"), 1e-3 * std::fabs(point.current("D1")) + 1e-9) << row[0];
    }
}

TEST(Transient, ResultsBeyondAllNumbers) {
    const Circuit circuit = read("V1 a 0 pulse(1 1e200 1)\nR1 a 0 1\n");
    const Error error = error_of([&] { transient(circuit, {0.1, 2}, {Quantity::power("R1")}); });
    EXPECT_EQ(error.kind(), ErrorKind::overflow) << error.what();
}

// ---- accuracy --------------------------------------------------------------------------------------------------------

// Error at the end of a decay, calculated with steps of a given length and a tolerance that never shortens them.
double error_with_step(const std::string& method, double step) {
    const Circuit circuit = read(".options reltol=1 vntol=1 method=" + method + " maxstep=" + write_number(step) +
                                 "\nR1 a 0 1k\nC1 a 0 1u ic=1\n.tran 0.5m 2m uic\n.print v(a)\n");
    return std::fabs(transient(circuit, std::get<TransientRun>(circuit.analyses()[0]), circuit.outputs()).rows.back()[1] - std::exp(-2.0));
}

TEST(Transient, OrderOfTheTrapezoidalRule) {
    const double ratio = error_with_step("trap", 20e-6) / error_with_step("trap", 10e-6);
    EXPECT_GT(ratio, 3.6);
    EXPECT_LT(ratio, 4.4);
}

TEST(Transient, OrderOfBackwardEuler) {
    const double ratio = error_with_step("be", 20e-6) / error_with_step("be", 10e-6);
    EXPECT_GT(ratio, 1.8);
    EXPECT_LT(ratio, 2.2);
    EXPECT_GT(error_with_step("be", 10e-6), 10 * error_with_step("trap", 10e-6));
}

TEST(Transient, TheToleranceControlsTheError) {
    double previous = 1;
    for (const char* tolerance : {"1e-3", "1e-5", "1e-7"}) {
        const Table table = run(".options vntol=1e-9 reltol=" + std::string(tolerance) +
                                "\nV1 a 0 1\nR1 a b 10\nL1 b c 1m\nC1 c 0 1u\n.tran 20u 300u uic\n.print v(c)\n");
        const double decay = 5e3;
        const double omega = std::sqrt(1e9 - decay * decay);
        const double error = worst(table, [&](double t) {
            return 1 - std::exp(-decay * t) * (std::cos(omega * t) + decay / omega * std::sin(omega * t));
        });
        EXPECT_LT(error, previous / 10) << tolerance;
        EXPECT_LT(error, 100 * std::stod(tolerance)) << tolerance;
        previous = error;
    }
}

TEST(Transient, VeryDifferentTimeConstants) {
    const Table table = run(
        "V1 a 0 pulse(0 1 0 1p)\nR1 a b 1\nC1 b 0 1p\nR2 b c 1k\nC2 c 0 1m\n.tran 0.1 5\n.print v(b) v(c)\n");
    // v(b) = v(c) + 0.001 of the difference, after a picosecond.
    EXPECT_LT(worst(table, [](double t) { return 1 - std::exp(-t / 1.001); }, 2), 1e-3);
}

TEST(Transient, AFailureStatesTheTimeReached) {
    // The ideal diode lies directly across a source that rises to 40 V.
    const Circuit circuit = read("V1 a 0 pwl(0 0 1 40)\nD1 a 0\n");
    const Error error = error_of([&] { transient(circuit, {0.01, 1}); });
    EXPECT_EQ(error.kind(), ErrorKind::time_step);
    EXPECT_NE(std::string(error.what()).find(" ms of 1 s"), std::string::npos) << error.what();
}

TEST(Transient, VeryFastPartsDoNotHoldUpTheRest) {
    // The trapezoidal rule answers a jump in a time constant of 1 fs with oscillations that never fade. They must not
    // force the steps of the whole analysis down.
    RunLimits limits;
    limits.steps = 3000;
    const Circuit jump = test::read("V1 a 0 pulse(0 5 1u 1n 1n 1m)\nR1 a b 1\nC1 b 0 1p\n");
    const Table first = transient(jump, {1e-6, 1e-3}, {}, limits);
    for (const auto& row : first.rows) EXPECT_NEAR(row[2], row[1], 0.01) << row[0];
    const Circuit two_speeds = test::read("I1 0 b pulse(0 1 0 1n 1n 1m)\nR1 b 0 1\nC1 b 0 1f\nR2 b c 1k\nC2 c 0 1u\n");
    const Table second = transient(two_speeds, {10e-6, 5e-3}, {}, limits);
    for (const auto& row : second.rows) {
        const double charging = 1 - std::exp(-std::min(row[0], 1e-3) / 1.001e-3);
        const double expected = row[0] <= 1e-3 ? charging : charging * std::exp(-(row[0] - 1e-3) / 1.001e-3);
        EXPECT_NEAR(row[2], expected, 2e-3) << row[0];
    }
}

}  // namespace
}  // namespace nodewise
