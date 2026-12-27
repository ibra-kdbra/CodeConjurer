#include <random>

#include "support.hpp"

namespace nodewise {
namespace {

const char* const seeds[] = {
    ".title Bridge\nV1 a 0 10\nR1 a x 1\nR2 a y 2\nR3 x 0 3\nR4 y 0 4\nR5 x y 5\n.op\n.dc V1 0 10 5 R1 1 2 1\n.print v(x,y) i(R5) p(V1)\n.end\n",
    ".param r = 1kohm\n.param again={r}\nV1 in 0 dc 5 ac 1 45 pulse(0 5 1u 1u 1u 10u 40u)\nR1 in out {again}\nC1 out 0 1nF ic=0\n"
    "L1 out b 1u\nR2 b 0 50\n.tran 1u 100u uic\n.ac dec 3 1 1meg\n.options reltol=1e-4 method=be\n.place R1 0 0 1 0\n",
    ".model d1 d(is=1e-9 n=1.7 rs=0.1 cjo=1p bv=6 ibv=1m)\nI1 0 a sin(0 1m 1k 0 10 90)\nD1 a 0 d1\nD2 0 a d1\nR1 a 0 10k\n"
    "+ ; continued\nE1 e 0 a 0 10\nR2 e 0 1\nW1 e f\nF1 0 a W1 0.001\nR3 f 0 5\nH1 h 0 W1 2\nR4 h 0 7\nG1 0 h a 0 1m\n"
    "V9 z 0 exp(0 1 1m 1m 3m)\nV8 y 0 pwl(0 0, 1m 1, 2m 0)\nR9 z y 1\n.tran 0.1m 4m\n.temp 60\n",
};

// Whatever the text is, reading and solving it ends with a result or an Error, in a short time.
void survive(const std::string& text) {
    ReadLimits read_limits;
    read_limits.nodes = 200;
    const ReadResult result = read_netlist(text, read_limits);
    bool any_error = false;
    for (const Message& message : result.messages) {
        any_error = any_error || !message.is_warning;
        EXPECT_FALSE(message.text.empty());
        EXPECT_LT(format_message(message, "x").size(), 2000U);
    }
    EXPECT_NE(any_error, result.circuit.has_value()) << text;
    if (!result.circuit) return;
    const Circuit& circuit = *result.circuit;
    const std::string written = write_netlist(circuit);
    const ReadResult again = read_netlist(written);
    ASSERT_TRUE(again.circuit) << text << "\nbecame\n" << written;
    EXPECT_EQ(*again.circuit, circuit) << text << "\nbecame\n" << written;

    RunLimits limits;
    limits.rows = 300;
    limits.steps = 3000;
    std::vector<Quantity> no_power;
    for (const Quantity& quantity : circuit.outputs()) {
        if (quantity.kind != Quantity::Kind::power) no_power.push_back(quantity);
    }
    std::vector<Analysis> analyses = circuit.analyses();
    analyses.emplace_back(OperatingPointRequest{});
    for (const Analysis& analysis : analyses) {
        try {
            if (std::holds_alternative<OperatingPointRequest>(analysis)) operating_point(circuit);
            if (const auto* sweep = std::get_if<DcSweep>(&analysis)) dc_sweep(circuit, *sweep, circuit.outputs(), limits);
            if (const auto* sweep = std::get_if<AcSweep>(&analysis)) ac_sweep(circuit, *sweep, no_power, limits);
            if (const auto* run = std::get_if<TransientRun>(&analysis)) transient(circuit, *run, circuit.outputs(), limits);
        } catch (const Error& error) {
            EXPECT_NE(std::string(error.what()), "");
        }
    }
}

TEST(Hostile, CutOffNetlists) {
    for (const std::string seed : seeds) {
        for (std::size_t length = 0; length <= seed.size(); ++length) survive(seed.substr(0, length));
    }
}

TEST(Hostile, MutatedNetlists) {
    std::mt19937 engine(1);
    const auto below = [&](std::size_t limit) { return static_cast<std::size_t>(engine()) % limit; };
    const std::string interesting = "0123456789.eE+-(){}=,*;#\n\r\t \"'\\%kmMuGt\0\xff\xc2\xb5" + std::string(1, '\0');
    const char* const words[] = {"1e308", "1e-308", "-1", "0", "nan", "1e999", ".end", "uic", "{r}", "gnd", "1t", "ic=", "\n+ ", "99999999999"};
    for (int round = 0; round < 3000; ++round) {
        std::string text = seeds[below(std::size(seeds))];
        for (std::size_t changes = 1 + below(4); changes > 0; --changes) {
            const std::size_t at = below(text.size());
            switch (below(6)) {
                case 0: text[at] = interesting[below(interesting.size())]; break;
                case 1: text.erase(at, 1 + below(8)); break;
                case 2: text.insert(at, 1, interesting[below(interesting.size())]); break;
                case 3: text.insert(at, words[below(std::size(words))]); break;
                case 4: text.insert(at, text.substr(below(text.size()), below(40))); break;
                default: {
                    // One word becomes another one of the same text.
                    const std::size_t end = text.find_first_of(" \n()=", at);
                    const std::size_t from = text.find_first_of(" \n()=", below(text.size()));
                    if (end == std::string::npos || from == std::string::npos) break;
                    const std::string word = text.substr(from + 1, text.find_first_of(" \n()=", from + 1) - from - 1);
                    text.replace(at, end - at, word);
                }
            }
            if (text.empty()) text = "\n";
        }
        survive(text);
        if (HasFailure()) return;
    }
}

TEST(Hostile, RandomBytes) {
    std::mt19937 engine(2);
    for (int round = 0; round < 300; ++round) {
        std::string text(engine() % 300, '\0');
        for (char& c : text) c = static_cast<char>(engine() & 0xff);
        survive(text);
    }
}

TEST(Hostile, LongAndRepetitiveTexts) {
    const std::string blanks(1 << 20, ' ');
    survive(blanks);
    survive("R1 a 0 1" + blanks);
    survive("R1 a 0 " + std::string(1 << 19, '9'));
    survive("R1 a 0 " + std::string(1 << 19, '{'));
    survive(std::string(1 << 18, '\n') + "R1");
    std::string pluses;
    for (int i = 0; i < 100000; ++i) pluses += "+ 1 1\n";
    survive("V1 a 0 pwl(\n" + pluses);
    std::string points = "V1 a 0 pwl(0 0\n";
    for (int i = 1; i < 50000; ++i) points += "+ " + std::to_string(i) + "u " + std::to_string(i % 7) + "\n";
    survive(points + ")\nR1 a 0 1\n.tran 1m 40m\n");
    std::string errors;
    for (int i = 0; i < 100000; ++i) errors += "?\n";
    EXPECT_EQ(read_netlist(errors).omitted_errors, 100000U - most_errors);
}

TEST(Hostile, ExtremeValues) {
    // Everything that is allowed as a value, in combinations that nobody would choose.
    const char* const values[] = {"1e-308", "1e-150", "1e-30", "1", "1e30", "1e150", "1e308"};
    for (const char* volts : values) {
        for (const char* ohms : values) {
            for (const char* other : values) {
                survive(std::string("V1 a 0 dc ") + volts + " ac 1 sin(0 " + volts + " 1k)\nR1 a b " + ohms + "\nC1 b 0 " + other +
                        "\nL1 b c " + other + "\nR2 c 0 " + other + "\nD1 c 0\n.ac dec 1 1 1k\n.tran 10u 1m\n");
                survive(std::string(".model m d(is=") + volts + " n=" + ohms + " bv=" + other + ")\nV1 a 0 1\nR1 a b 1\nD1 b 0 m\nD2 0 b m\n");
            }
        }
    }
}

}  // namespace
}  // namespace nodewise
