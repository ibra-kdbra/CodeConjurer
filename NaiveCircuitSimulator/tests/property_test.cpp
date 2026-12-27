#include <complex>
#include <random>

#include "exact.hpp"
#include "support.hpp"

namespace nodewise {
namespace {

using test::expect_balance;
using test::expect_close;

// std::uniform_int_distribution differs between standard libraries; this does not.
class Dice {
public:
    explicit Dice(std::uint32_t seed) : engine_(seed) {}
    int below(int limit) { return static_cast<int>(engine_() % static_cast<std::uint32_t>(limit)); }
    int from_to(int low, int high) { return low + below(high - low + 1); }

private:
    std::mt19937 engine_;
};

std::string node_name(int index) { return index == 0 ? "0" : "n" + std::to_string(index); }

// Any mixture of parts with small whole numbers as values, not necessarily connected and not necessarily solvable.
Circuit any_network(Dice& dice, const std::string& letters) {
    Circuit circuit;
    const int nodes = dice.from_to(1, 5);
    const int parts = dice.from_to(2, 9);
    std::vector<std::string> controls;
    const auto node = [&] { return node_name(dice.below(nodes + 1)); };
    for (int i = 0; i < parts; ++i) {
        const char letter = letters[static_cast<std::size_t>(dice.below(static_cast<int>(letters.size())))];
        const std::string name = letter + std::to_string(i);
        const std::string first = node();
        std::string second = node();
        for (int tries = 0; second == first && tries < 3; ++tries) second = node();
        const double value = dice.from_to(-3, 3);
        const bool voltage_would_not_fit = second == first;
        switch (letter) {
            case 'R': circuit.add(resistor(name, first, second, dice.from_to(1, 9))); break;
            case 'W': circuit.add(wire(name, first, second)); break;
            case 'C': circuit.add(capacitor(name, first, second, 1)); break;
            case 'L': circuit.add(inductor(name, first, second, 1)); break;
            case 'V': circuit.add(voltage_source(name, first, second, voltage_would_not_fit ? 0 : value)); break;
            case 'I': circuit.add(current_source(name, first, second, value)); break;
            case 'G': circuit.add(voltage_controlled_current(name, first, second, node(), node(), value)); break;
            case 'E':
                circuit.add(voltage_controlled_voltage(name, first, second, node(), node(), voltage_would_not_fit ? 0 : value));
                break;
            default:
                if (controls.empty()) continue;
                const std::string& control = controls[static_cast<std::size_t>(dice.below(static_cast<int>(controls.size())))];
                if (letter == 'F') circuit.add(current_controlled_current(name, first, second, control, value));
                else circuit.add(current_controlled_voltage(name, first, second, control, value));
        }
        if (std::string("VWLEH").find(letter) != std::string::npos) controls.push_back(name);
    }
    return circuit;
}

struct Tally {
    int solved = 0;
    int refused = 0;
    int too_long = 0;
};

// The library must find a solution exactly when there is exactly one, and it must be the right one.
Tally compare(const std::string& letters, int count, std::uint32_t seed) {
    Dice dice(seed);
    Tally tally;
    for (int round = 0; round < count; ++round) {
        const Circuit circuit = any_network(dice, letters);
        if (circuit.parts().empty()) continue;
        std::optional<test::ExactSolution> exact;
        try {
            exact = test::solve_exactly(circuit);
        } catch (const test::FractionOverflow&) {
            ++tally.too_long;
            continue;
        }
        try {
            const OperatingPoint point = operating_point(circuit);
            EXPECT_TRUE(exact) << "a solution was invented for\n" << write_netlist(circuit);
            if (!exact) continue;
            ++tally.solved;
            double largest = 0;
            for (const double voltage : exact->voltages) largest = std::max(largest, std::fabs(voltage));
            for (std::size_t i = 0; i < exact->nodes.size(); ++i)
                EXPECT_NEAR(point.voltage(exact->nodes[i]), exact->voltages[i], 1e-13 * largest) << write_netlist(circuit);
            for (const double current : exact->currents) largest = std::max(largest, std::fabs(current));
            for (std::size_t i = 0; i < exact->currents.size(); ++i)
                EXPECT_NEAR(point.parts()[i].current, exact->currents[i], 1e-13 * largest) << write_netlist(circuit);
            expect_balance(circuit, point);
        } catch (const Error& error) {
            ++tally.refused;
            EXPECT_TRUE(is_circuit_fault(error.kind())) << error.what();
            EXPECT_FALSE(exact) << error.what() << "\n" << write_netlist(circuit);
        }
        if (::testing::Test::HasFailure()) {  // one example is enough
            ADD_FAILURE() << "the circuit was\n" << write_netlist(circuit);
            break;
        }
    }
    return tally;
}

TEST(Property, ResistorsAndSourcesAgainstExactFractions) {
    const Tally tally = compare("RRRRRVIW", 4000, 1);
    EXPECT_GT(tally.solved, 700);
    EXPECT_GT(tally.refused, 700);
    EXPECT_LT(tally.too_long, 40);
}

TEST(Property, EveryLinearPartAgainstExactFractions) {
    const Tally tally = compare("RRRRRRRVVIWCLEGFH", 8000, 2);
    EXPECT_GT(tally.solved, 1000);
    EXPECT_GT(tally.refused, 1000);
    EXPECT_LT(tally.too_long, 80);
}

TEST(Property, MostlyControlledSourcesAgainstExactFractions) {
    const Tally tally = compare("RRRVIWEGFHEGFH", 8000, 3);
    EXPECT_GT(tally.solved, 500);
    EXPECT_GT(tally.refused, 1000);
}

// A connected network of resistors between 1 mohm and 1 Mohm.
Circuit resistor_network(Dice& dice, int nodes) {
    Circuit circuit;
    for (int i = 1; i < nodes; ++i)
        circuit.add(resistor("R" + std::to_string(i), node_name(i), node_name(dice.below(i)), std::pow(10, dice.from_to(-3, 6)) * dice.from_to(1, 9)));
    for (int i = 0; i < nodes; ++i)
        circuit.add(resistor("Rx" + std::to_string(i), node_name(dice.below(nodes)), node_name(dice.below(nodes)), dice.from_to(1, 1000)));
    return circuit;
}

TEST(Property, ReciprocityOfResistors) {
    Dice dice(4);
    for (int round = 0; round < 200; ++round) {
        const Circuit network = resistor_network(dice, 12);
        const std::string a = node_name(dice.from_to(1, 11));
        const std::string b = node_name(dice.from_to(1, 11));
        Circuit one = network;
        one.add(current_source("I1", "0", a, 1));
        Circuit two = network;
        two.add(current_source("I1", "0", b, 1));
        expect_close(operating_point(one).voltage(b), operating_point(two).voltage(a), 1e-13);
        expect_balance(one, operating_point(one));
    }
}

TEST(Property, SuperpositionAndScaling) {
    Dice dice(5);
    for (int round = 0; round < 100; ++round) {
        const Circuit network = resistor_network(dice, 10);
        const auto with = [&](double volts, double amps) {
            Circuit circuit = network;
            circuit.add(voltage_source("V1", "n3", "0", volts)).add(current_source("I1", "n7", "n9", amps));
            circuit.add(voltage_controlled_current("G1", "n5", "n2", "n3", "n8", 1e-4));
            return operating_point(circuit);
        };
        const OperatingPoint first = with(5, 0);
        const OperatingPoint second = with(0, 0.25);
        const OperatingPoint both = with(5, 0.25);
        const OperatingPoint scaled = with(-15, -0.75);
        for (const NodeResult& node : both.nodes()) {
            const double size = std::max(std::fabs(first.voltage(node.name)), std::fabs(second.voltage(node.name)));
            EXPECT_NEAR(node.voltage, first.voltage(node.name) + second.voltage(node.name), 1e-13 * size);
            EXPECT_NEAR(scaled.voltage(node.name), -3 * node.voltage, 1e-13 * size);
        }
    }
}

TEST(Property, OrderNamesAndDirectionsDoNotMatter) {
    Dice dice(6);
    for (int round = 0; round < 100; ++round) {
        Circuit circuit = resistor_network(dice, 10);
        circuit.add(voltage_source("V1", "n3", "0", 5)).add(current_source("I1", "n7", "n9", 0.1)).add(diode("D1", "n4", "n6"));
        const OperatingPoint point = operating_point(circuit);

        std::vector<Part> parts = circuit.parts();
        for (std::size_t i = parts.size(); i > 1; --i) std::swap(parts[i - 1], parts[static_cast<std::size_t>(dice.below(static_cast<int>(i)))]);
        Circuit other;
        const auto renamed = [](const std::string& node) { return is_reference(node) ? "GND" : "x." + node + "/z"; };
        for (Part& part : parts) {
            part.first = renamed(part.first);
            part.second = renamed(part.second);
            if (part.kind == PartKind::resistor) std::swap(part.first, part.second);
            other.add(part);
        }
        const OperatingPoint again = operating_point(other);
        for (const PartResult& part : point.parts()) {
            const double sign = circuit.part(part.name).kind == PartKind::resistor ? -1 : 1;
            EXPECT_NEAR(again.current(part.name), sign * part.current, 1e-9 * std::fabs(part.current) + 1e-14) << part.name;
        }
    }
}

TEST(Property, LargeNetworksKeepTheBalance) {
    Dice dice(7);
    Circuit circuit = resistor_network(dice, 600);
    circuit.add(voltage_source("V1", "n3", "0", 5));
    for (int i = 0; i < 100; ++i)
        circuit.add(diode("D" + std::to_string(i), node_name(dice.from_to(1, 599)), node_name(dice.from_to(1, 599))));
    expect_balance(circuit, operating_point(circuit), 1e-11);
}

}  // namespace
}  // namespace nodewise
