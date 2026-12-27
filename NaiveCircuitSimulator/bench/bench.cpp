// Measures how long some typical and some unpleasant circuits take. Every line is the fastest of three runs.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <string>

#include "nodewise/simulate.hpp"
#include "nodewise/version.hpp"

namespace {

using nodewise::Circuit;

std::string node(std::size_t number) { return number == 0 ? "0" : "n" + std::to_string(number); }

struct Builder {
    Circuit circuit;
    std::size_t count = 0;
    void resistor(std::size_t a, std::size_t b, double ohms) {
        circuit.add(nodewise::resistor("R" + std::to_string(++count), node(a), node(b), ohms));
    }
    void source(std::size_t a, nodewise::Source source) { circuit.add(nodewise::voltage_source("V1", node(a), "0", std::move(source))); }
};

Circuit ladder(std::size_t stages) {
    Builder builder;
    builder.source(1, 1);
    for (std::size_t i = 1; i <= stages; ++i) {
        builder.resistor(i, i + 1, 10);
        builder.resistor(i + 1, 0, 1000);
    }
    return std::move(builder.circuit);
}

Circuit grid(std::size_t side) {
    Builder builder;
    builder.source(side * side - 1, 1);
    for (std::size_t y = 0; y < side; ++y) {
        for (std::size_t x = 0; x < side; ++x) {
            if (x + 1 < side) builder.resistor(y * side + x, y * side + x + 1, 1);
            if (y + 1 < side) builder.resistor(y * side + x, (y + 1) * side + x, 1);
        }
    }
    return std::move(builder.circuit);
}

Circuit random_graph(std::size_t nodes, std::size_t resistors) {
    Builder builder;
    builder.source(1, 1);
    std::uint64_t state = 1;
    const auto below = [&](std::size_t limit) {
        state = state * 6364136223846793005U + 1442695040888963407U;
        return static_cast<std::size_t>(state >> 33) % limit;
    };
    for (std::size_t i = 1; i < nodes; ++i) builder.resistor(i, below(i), 1 + static_cast<double>(below(1000)));
    while (builder.count < resistors) {
        const std::size_t a = below(nodes);
        const std::size_t b = below(nodes);
        if (a != b) builder.resistor(a, b, 1 + static_cast<double>(below(1000)));
    }
    return std::move(builder.circuit);
}

Circuit mesh(std::size_t nodes) {
    Builder builder;
    builder.source(1, 1);
    for (std::size_t a = 0; a < nodes; ++a) {
        for (std::size_t b = a + 1; b < nodes; ++b) builder.resistor(a, b, 1 + static_cast<double>((a * 7 + b * 13) % 100));
    }
    return std::move(builder.circuit);
}

Circuit rc_line(std::size_t stages) {
    Builder builder;
    nodewise::Source step;
    step.waveform = nodewise::PulseWave{0, 1, 0, 1e-9, 1e-9};
    builder.source(1, step);
    for (std::size_t i = 1; i <= stages; ++i) {
        builder.resistor(i, i + 1, 10);
        builder.circuit.add(nodewise::capacitor("C" + std::to_string(i), node(i + 1), "0", 1e-9));
    }
    return std::move(builder.circuit);
}

Circuit rectifiers(std::size_t count) {
    Builder builder;
    nodewise::Source mains;
    mains.waveform = nodewise::SineWave{0, 12, 50};
    builder.source(1, mains);
    for (std::size_t i = 0; i < count; ++i) {
        const std::string out = node(2 + i);
        builder.circuit.add(nodewise::diode("D" + std::to_string(i), node(1), out));
        builder.circuit.add(nodewise::capacitor("C" + std::to_string(i), out, "0", 100e-6));
        builder.resistor(2 + i, 0, 1000);
    }
    return std::move(builder.circuit);
}

void measure(const char* name, const Circuit& circuit, const std::function<void(const Circuit&)>& work) {
    double best = std::numeric_limits<double>::infinity();
    for (int run = 0; run < 3; ++run) {
        const auto begin = std::chrono::steady_clock::now();
        work(circuit);
        best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
    }
    std::printf("%-46s %7zu %7zu %10.1f ms\n", name, circuit.node_count(), circuit.parts().size(), best * 1e3);
    std::fflush(stdout);
}

}  // namespace

int main() {
    const auto point = [](const Circuit& circuit) { nodewise::operating_point(circuit); };
    const auto run = [](double step, double stop) {
        return [=](const Circuit& circuit) { nodewise::transient(circuit, {step, stop}, {nodewise::Quantity::voltage("n2")}); };
    };
    std::printf("nodewise %s, fastest of 3 runs, one thread\n\n%-46s %7s %7s %13s\n", nodewise::version, "", "nodes", "parts", "time");
    measure("operating point, ladder", ladder(4990), point);
    measure("operating point, grid 70 x 70", grid(70), point);
    measure("operating point, random connections", random_graph(1000, 3000), point);
    measure("operating point, everything connected", mesh(200), point);
    measure("transient, RC line, 1000 rows", rc_line(300), run(1e-7, 1e-4));
    measure("transient, 50 rectifiers, 5 periods, 1000 rows", rectifiers(50), run(1e-4, 0.1));
}
