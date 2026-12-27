#include "nodewise/circuit.hpp"

#include <limits>

#include "support.hpp"

namespace nodewise {
namespace {

using test::error_of;

constexpr double nan_value = std::numeric_limits<double>::quiet_NaN();
constexpr double infinite = std::numeric_limits<double>::infinity();

ErrorKind refusal(const Part& part) {
    Circuit circuit;
    const ErrorKind kind = error_of([&] { circuit.add(part); }).kind();
    EXPECT_TRUE(circuit.parts().empty());
    EXPECT_EQ(circuit.node_count(), 0U);
    return kind;
}

TEST(Circuit, IsBuiltStepByStep) {
    Circuit circuit;
    circuit.add(voltage_source("V1", "a", "0", 12)).add(resistor("R1", "a", "0", 5));
    ASSERT_EQ(circuit.parts().size(), 2U);
    EXPECT_EQ(circuit.part("r1").value, 5);
    EXPECT_EQ(circuit.find("R2"), nullptr);
    EXPECT_EQ(error_of([&] { circuit.part("R2"); }).kind(), ErrorKind::unknown_name);
    EXPECT_EQ(circuit.nodes(), (std::vector<std::string>{"a", "0"}));
}

TEST(Circuit, NamesAreNotCaseSensitiveAndKeepTheirFirstSpelling) {
    Circuit circuit;
    circuit.add(resistor("Rload", "Out", "gnd", 1)).add(resistor("r2", "OUT", "0", 1));
    EXPECT_EQ(circuit.node_count(), 2U);
    EXPECT_EQ(circuit.nodes(), (std::vector<std::string>{"Out", "0"}));
    EXPECT_EQ(circuit.find_node("out"), "Out");
    EXPECT_EQ(circuit.find_node("GND"), "0");
    EXPECT_EQ(circuit.find("RLOAD")->name, "Rload");
    const Error error = error_of([&] { circuit.add(resistor("RLoad", "a", "b", 1)); });
    EXPECT_EQ(error.kind(), ErrorKind::duplicate_name);
    EXPECT_EQ(circuit.node_count(), 2U);
}

TEST(Circuit, UnusualButLegalNames) {
    Circuit circuit;
    circuit.add(voltage_source("Vp", "p", "0", 1))
        .add(resistor("Rq", "p", "q", 1))
        .add(resistor("Rq+p", "q", "q+p", 1))
        .add(resistor("R[3].x/y$z:1-2_", "q+p", "0", 1));
    EXPECT_NEAR(operating_point(circuit).current("rq+P"), 1.0 / 3, 1e-15);
}

TEST(Circuit, RefusesIllegalNames) {
    EXPECT_EQ(refusal(resistor("", "a", "b", 1)), ErrorKind::invalid_name);
    EXPECT_EQ(refusal(resistor("X1", "a", "b", 1)), ErrorKind::invalid_name);
    EXPECT_EQ(refusal(resistor("C1", "a", "b", 1)), ErrorKind::invalid_name);
    EXPECT_EQ(refusal(resistor("R 1", "a", "b", 1)), ErrorKind::invalid_name);
    EXPECT_EQ(refusal(resistor("R1", "", "b", 1)), ErrorKind::invalid_name);
    EXPECT_EQ(refusal(resistor("R1", "a", "b(", 1)), ErrorKind::invalid_name);
    EXPECT_EQ(refusal(resistor("R1", "a", "b\n", 1)), ErrorKind::invalid_name);
    EXPECT_EQ(refusal(resistor("R" + std::string(64, '1'), "a", "b", 1)), ErrorKind::invalid_name);
    EXPECT_EQ(refusal(voltage_controlled_current("G1", "a", "b", "c", "", 1)), ErrorKind::invalid_name);
    EXPECT_EQ(refusal(current_controlled_current("F1", "a", "b", "", 1)), ErrorKind::invalid_name);
    Circuit circuit;
    circuit.add(resistor("R" + std::string(63, '1'), std::string(64, 'n'), "0", 1));
}

TEST(Circuit, RefusesValuesWithoutMeaning) {
    for (const double value : {0.0, -5.0, nan_value, infinite, -infinite}) {
        EXPECT_EQ(refusal(resistor("R1", "a", "b", value)), ErrorKind::invalid_value) << value;
        EXPECT_EQ(refusal(capacitor("C1", "a", "b", value)), ErrorKind::invalid_value) << value;
        EXPECT_EQ(refusal(inductor("L1", "a", "b", value)), ErrorKind::invalid_value) << value;
    }
    EXPECT_EQ(refusal(voltage_source("V1", "a", "b", nan_value)), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(current_source("I1", "a", "b", infinite)), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(voltage_controlled_voltage("E1", "a", "b", "c", "d", nan_value)), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(capacitor("C1", "a", "b", 1, nan_value)), ErrorKind::invalid_value);
    EXPECT_NE(std::string(error_of([] { Circuit().add(resistor("R1", "a", "b", 0)); }).what()).find("part W"),
              std::string::npos);
}

TEST(Circuit, NegativeResistanceNeedsTheOption) {
    Circuit circuit;
    SolverOptions options;
    options.allow_negative_resistance = true;
    circuit.set_options(options);
    circuit.add(voltage_source("V1", "a", "0", 1)).add(resistor("R1", "a", "b", 10)).add(resistor("R2", "b", "0", -5));
    EXPECT_NEAR(operating_point(circuit).current("R1"), 0.2, 1e-15);
    EXPECT_EQ(error_of([&] { circuit.add(resistor("R3", "b", "0", 0)); }).kind(), ErrorKind::invalid_value);
    // The option cannot be withdrawn while a part depends on it.
    options.allow_negative_resistance = false;
    EXPECT_EQ(error_of([&] { circuit.set_options(options); }).kind(), ErrorKind::invalid_value);
    EXPECT_TRUE(circuit.options().allow_negative_resistance);
}

TEST(Circuit, SourceAcrossASingleNode) {
    EXPECT_EQ(refusal(voltage_source("V1", "a", "A", 1)), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(voltage_controlled_voltage("E1", "0", "gnd", "c", "d", 2)), ErrorKind::invalid_value);
    Circuit circuit;
    circuit.add(voltage_source("V1", "a", "a", 0)).add(resistor("R1", "a", "0", 1));
    EXPECT_EQ(operating_point(circuit).current("V1"), 0);
}

TEST(Circuit, RefusesWaveformsWithoutMeaning) {
    const auto with = [](Waveform wave) {
        Source source;
        source.waveform = std::move(wave);
        return voltage_source("V1", "a", "0", source);
    };
    EXPECT_EQ(refusal(with(SineWave{0, 1, 0})), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(with(SineWave{0, nan_value, 1})), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(with(SineWave{0, 1, 1, -1})), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(with(PulseWave{0, 1, 0, -1})), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(with(PulseWave{0, 1, 0, 1, 1, 1, 2.5})), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(with(PulseWave{0, 1, 0, 1, 1, std::nullopt, 5})), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(with(ExponentialWave{0, 1, 2, 1, 1, 1})), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(with(PiecewiseLinearWave{})), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(with(PiecewiseLinearWave{{{0, 0}, {1, 1}, {1, 2}}})), ErrorKind::invalid_value);
    EXPECT_EQ(refusal(with(PiecewiseLinearWave{{{0, 0}, {-1, 1}}})), ErrorKind::invalid_value);
}

TEST(Circuit, ReplacingAndRemoving) {
    Circuit circuit = test::read("V1 a 0 12\nR1 a b 2\nR2 b 0 4\nR3 b c 1\n");
    circuit.replace("r2", resistor("Rnew", "b", "0", 10));
    EXPECT_EQ(circuit.parts()[2].name, "Rnew");
    EXPECT_EQ(circuit.find("R2"), nullptr);
    EXPECT_NEAR(operating_point(circuit).current("R1"), 1, 1e-15);

    EXPECT_EQ(error_of([&] { circuit.replace("Rnew", resistor("R1", "b", "0", 1)); }).kind(), ErrorKind::duplicate_name);
    EXPECT_EQ(error_of([&] { circuit.replace("Rnew", resistor("Rnew", "b", "0", -1)); }).kind(), ErrorKind::invalid_value);
    EXPECT_EQ(circuit.part("Rnew").value, 10);

    EXPECT_EQ(circuit.node_count(), 4U);
    circuit.remove("R3");
    EXPECT_EQ(circuit.node_count(), 3U);
    EXPECT_EQ(circuit.find_node("c"), std::nullopt);
    EXPECT_EQ(circuit.part("Rnew").value, 10);
    EXPECT_EQ(error_of([&] { circuit.remove("R3"); }).kind(), ErrorKind::unknown_name);
}

TEST(Circuit, SolvingDoesNotChangeIt) {
    const Circuit circuit = test::read("V1 a 0 5\nV2 a c 7\nR1 c 0 6\nR2 c d 0.0002\nD1 d 0\n.dc V1 0 5 1\n");
    const Circuit before = circuit;
    operating_point(circuit);
    dc_sweep(circuit, std::get<DcSweep>(circuit.analyses()[0]));
    EXPECT_EQ(circuit, before);
    EXPECT_EQ(circuit.part("V2").source.dc, 7);
    EXPECT_EQ(circuit.part("R2").value, 0.0002);
}

TEST(Circuit, AFailedSolveLeavesItUsable) {
    Circuit circuit = test::read("V1 a 0 1\nR1 b 0 1\nR2 a 0 1\nR3 x y 5\n");
    const Circuit before = circuit;
    EXPECT_EQ(error_of([&] { operating_point(circuit); }).kind(), ErrorKind::floating_nodes);
    EXPECT_EQ(circuit, before);
    circuit.add(resistor("R4", "y", "0", 1));
    EXPECT_EQ(operating_point(circuit).current("R2"), 1);
}

TEST(Circuit, Equality) {
    const Circuit one = test::read("V1 a 0 1\nR1 a 0 1k\n.op\n");
    EXPECT_EQ(one, test::read("v1 A gnd 1\nr1 a 0 1000\n.op\n"));
    EXPECT_NE(one, test::read("V1 a 0 1\nR1 a 0 1001\n.op\n"));
    EXPECT_NE(one, test::read("V1 a 0 1\nR1 0 a 1k\n.op\n"));
    EXPECT_NE(one, test::read("R1 a 0 1k\nV1 a 0 1\n.op\n"));
    EXPECT_NE(one, test::read("V1 a 0 1\nR1 a 0 1k\n"));
    EXPECT_NE(one, test::read("V1 a 0 1\nR1 a 0 1k\n.op\n.temp 30\n"));
    EXPECT_NE(one, test::read("V1 a 0 1\nR1 a 0 1k\n.op\n.print v(a)\n"));
    EXPECT_NE(one, test::read("V1 a 0 1\nR1 a 0 1k\n.op\n.options itl=7\n"));
}

TEST(Circuit, SettingsAreChecked) {
    Circuit circuit;
    SolverOptions options;
    options.relative_tolerance = 0;
    EXPECT_EQ(error_of([&] { circuit.set_options(options); }).kind(), ErrorKind::invalid_value);
    EXPECT_EQ(error_of([&] { circuit.set_temperature(-300); }).kind(), ErrorKind::invalid_value);
    EXPECT_EQ(error_of([&] { circuit.set_title("a;b"); }).kind(), ErrorKind::invalid_value);
    EXPECT_EQ(error_of([&] { circuit.add_model({"m", -1}); }).kind(), ErrorKind::invalid_value);
    circuit.add_model({"m"});
    EXPECT_EQ(error_of([&] { circuit.add_model({"M"}); }).kind(), ErrorKind::duplicate_name);
}

TEST(Circuit, ReferencesAreCheckedBeforeSolving) {
    Circuit circuit = test::read("V1 a 0 1\nR1 a 0 1\n");
    Circuit with_model = circuit;
    with_model.add(diode("D1", "a", "0", "missing"));
    EXPECT_EQ(error_of([&] { operating_point(with_model); }).kind(), ErrorKind::unknown_name);
    Circuit with_control = circuit;
    with_control.add(current_controlled_current("F1", "a", "0", "R1", 1));
    EXPECT_EQ(error_of([&] { operating_point(with_control); }).kind(), ErrorKind::unsuitable_part);
    EXPECT_EQ(error_of([&] { ac_sweep(circuit, {}, {Quantity::voltage("x")}); }).kind(), ErrorKind::unknown_name);
    EXPECT_EQ(error_of([&] { ac_sweep(circuit, {}, {Quantity::power("R1")}); }).kind(), ErrorKind::unsuitable_part);
}

TEST(Circuit, AnalysesAreCheckedOneByOne) {
    // What an analysis does not need is not its concern, and thousands of requests are not checked thousands of times.
    Circuit circuit;
    circuit.add(voltage_source("V1", "a", "0", 1)).add(resistor("R1", "a", "0", 1));
    circuit.add_analysis(DcSweep{{"V9", 0, 1, 1}, {}});
    circuit.add_output(Quantity::voltage("nowhere"));
    EXPECT_EQ(test::error_of([&] { circuit.validate(); }).kind(), ErrorKind::unknown_name);
    EXPECT_EQ(operating_point(circuit).voltage("a"), 1);
    EXPECT_EQ(test::error_of([&] { dc_sweep(circuit, std::get<DcSweep>(circuit.analyses()[0])); }).kind(), ErrorKind::unknown_name);
    EXPECT_EQ(test::error_of([&] { dc_sweep(circuit, {{"V1", 0, 1, 1}, {}}, circuit.outputs()); }).kind(), ErrorKind::unknown_name);
    circuit.add(current_controlled_current("F1", "a", "0", "V9", 1));
    EXPECT_EQ(test::error_of([&] { operating_point(circuit); }).kind(), ErrorKind::unknown_name);
}

}  // namespace
}  // namespace nodewise
