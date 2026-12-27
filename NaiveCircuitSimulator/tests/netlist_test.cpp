#include "nodewise/netlist.hpp"

#include "support.hpp"

namespace nodewise {
namespace {

using test::messages_of;
using test::read;
using Lines = std::vector<std::string>;

TEST(Netlist, EveryKindOfPart) {
    const Circuit circuit = read(
        "V1 in 0 12\n"
        "r1 in a 4.7kohm\n"
        "C1 a 0 100nF ic=2\n"
        "L1 a b 1m\n"
        "Wjoin b c\n"
        "D1 c 0 fast\n"
        "I1 0 c dc 1m ac 2 90\n"
        "E1 e 0 a b 10\n"
        "G1 0 e in 0 1m\n"
        "F1 e 0 V1 2\n"
        "H1 h 0 Wjoin 50\n"
        "R2 h 0 1\n"
        ".model fast D(IS=1n N = 1.5 rs=2 cjo=3p bv=50 ibv=1u)\n");
    ASSERT_EQ(circuit.parts().size(), 12U);
    EXPECT_EQ(circuit.part("V1").source.dc, 12);
    EXPECT_EQ(circuit.part("R1").value, 4700);
    EXPECT_EQ(circuit.part("C1").value, 1e-7);
    EXPECT_EQ(circuit.part("C1").initial, 2);
    EXPECT_FALSE(circuit.part("L1").initial);
    EXPECT_EQ(circuit.part("Wjoin").kind, PartKind::wire);
    EXPECT_EQ(circuit.part("D1").model, "fast");
    EXPECT_EQ(circuit.part("I1").source.ac_phase, 90);
    EXPECT_EQ(circuit.part("E1").sense_second, "b");
    EXPECT_EQ(circuit.part("G1").value, 1e-3);
    EXPECT_EQ(circuit.part("F1").control, "V1");
    EXPECT_EQ(circuit.part("H1").control, "Wjoin");
    const DiodeModel& model = *circuit.find_model("FAST");
    EXPECT_EQ(model.saturation_current, 1e-9);
    EXPECT_EQ(model.emission, 1.5);
    EXPECT_EQ(model.series_resistance, 2);
    EXPECT_EQ(model.capacitance, 3e-12);
    EXPECT_EQ(model.breakdown_voltage, 50);
    EXPECT_EQ(model.breakdown_current, 1e-6);
}

TEST(Netlist, EveryWaveform) {
    const Circuit circuit = read(
        "V1 a 0 sin(1 2 50Hz 1m 3 45)\n"
        "V2 b 0 5 pulse(0 1)\n"
        "V3 c 0 exp(0 1 1m 2m 5m 1m)\n"
        "I1 a 0 pwl(0,0 1m,5 2m 5)\n"
        "V4 d 0 dc 3 ac 1 pulse ( 0, 5, 1u, 2u, 3u, 4u, 20u )\n"
        "V5 e 0\n");
    const auto& sine = std::get<SineWave>(circuit.part("V1").source.waveform);
    EXPECT_EQ(sine.frequency, 50);
    EXPECT_EQ(sine.phase, 45);
    EXPECT_FALSE(circuit.part("V1").source.dc);
    const auto& step = std::get<PulseWave>(circuit.part("V2").source.waveform);
    EXPECT_EQ(circuit.part("V2").source.dc, 5);
    EXPECT_FALSE(step.width);
    EXPECT_EQ(std::get<ExponentialWave>(circuit.part("V3").source.waveform).fall_delay, 5e-3);
    const auto& list = std::get<PiecewiseLinearWave>(circuit.part("I1").source.waveform);
    ASSERT_EQ(list.points.size(), 3U);
    EXPECT_EQ(list.points[1], std::pair(1e-3, 5.0));
    const Source& all = circuit.part("V4").source;
    EXPECT_EQ(all.dc, 3);
    EXPECT_EQ(all.ac_magnitude, 1);
    EXPECT_EQ(std::get<PulseWave>(all.waveform).period, 20e-6);
    EXPECT_EQ(circuit.part("V5").source.dc, std::nullopt);
}

TEST(Netlist, EveryDirective) {
    const Circuit circuit = read(
        ".title Two  words = {odd} (characters), kept\n"
        ".op\n"
        ".dc V1 0 5 0.5 R1 1k 2k 1k\n"
        ".ac dec 10 1 1meg\n.ac OCT 3 1 8\n.ac lin 5 1k 2k\n"
        ".tran 1u 1m\n.tran 1u 1m 0.5m uic\n.tran 1u 1m uic\n"
        ".print v(a) V(a,b) i(r1) P(V1)\n.print v(a,0)\n"
        ".param ohms=1kohm\n.param again = { Ohms }\n"
        ".options reltol=1e-4 abstol=1p vntol=2u gmin=0 itl=50 method=be negr=1 maxstep=1u\n"
        ".temp 50\n"
        ".place R1 0 -3 1 -3\n"
        "V1 a 0 1\nR1 A b {again}\nR2 b 0 {ohms}\n"
        ".end\n");
    EXPECT_EQ(circuit.title(), "Two  words = {odd} (characters), kept");
    EXPECT_EQ(circuit.part("R1").value, 1000);
    ASSERT_EQ(circuit.analyses().size(), 8U);
    EXPECT_TRUE(std::holds_alternative<OperatingPointRequest>(circuit.analyses()[0]));
    const auto& sweep = std::get<DcSweep>(circuit.analyses()[1]);
    EXPECT_EQ(sweep.inner.part, "V1");
    EXPECT_EQ(sweep.outer->stop, 2000);
    EXPECT_EQ(std::get<AcSweep>(circuit.analyses()[3]).spacing, AcSweep::Spacing::octave);
    EXPECT_EQ(std::get<AcSweep>(circuit.analyses()[2]).stop, 1e6);
    EXPECT_FALSE(std::get<TransientRun>(circuit.analyses()[5]).use_initial);
    EXPECT_EQ(std::get<TransientRun>(circuit.analyses()[6]).start, 0.5e-3);
    EXPECT_TRUE(std::get<TransientRun>(circuit.analyses()[7]).use_initial);
    ASSERT_EQ(circuit.outputs().size(), 5U);
    EXPECT_EQ(circuit.outputs()[1].text(), "v(a,b)");
    EXPECT_EQ(circuit.outputs()[2].text(), "i(R1)");
    EXPECT_EQ(circuit.options().relative_tolerance, 1e-4);
    EXPECT_EQ(circuit.options().voltage_tolerance, 2e-6);
    EXPECT_EQ(circuit.options().junction_conductance, 0);
    EXPECT_EQ(circuit.options().iteration_limit, 50);
    EXPECT_EQ(circuit.options().integration, Integration::backward_euler);
    EXPECT_TRUE(circuit.options().allow_negative_resistance);
    EXPECT_EQ(circuit.options().largest_step, 1e-6);
    EXPECT_EQ(circuit.temperature(), 50);
    EXPECT_EQ(circuit.part("R1").placement->y1, -3);
}

TEST(Netlist, CommentsContinuationsAndLineEnds) {
    const Circuit circuit = read(
        "\xef\xbb\xbf* a comment = with ) odd } characters\r\n"
        "  * another one\r\n"
        "\r\n"
        "V1 a 0 ; the source\r\n"
        "* between\r\n"
        "  + 12 # volts\r\n"
        "\tR1\ta\t0\r\n"
        "+\r\n"
        "+5\r\n"
        ".end\r\n"
        "\r\n* after the end\r\n");
    EXPECT_EQ(circuit.part("V1").source.dc, 12);
    EXPECT_EQ(circuit.part("R1").value, 5);
    EXPECT_EQ(read("R1 a 0 5").part("R1").value, 5) << "the last line needs no line end";
    EXPECT_EQ(read_netlist("R1 a 0 0\r\n").messages[0].excerpt, "R1 a 0 0");
    EXPECT_TRUE(read("").parts().empty());
    EXPECT_TRUE(read("\n \n* nothing\n").parts().empty());
}

TEST(Netlist, TheFormatOfAMessage) {
    const ReadResult result = read_netlist("V1 a 0 1\n* r\nR1 a 0 -5\n");
    ASSERT_EQ(result.messages.size(), 1U);
    EXPECT_FALSE(result.circuit);
    EXPECT_EQ(format_message(result.messages[0], "bad.net"),
              "bad.net:3:8: error: resistance must be greater than 0, got -5\n"
              "R1 a 0 -5\n"
              "       ^");
    EXPECT_EQ(result.messages[0].kind, ErrorKind::invalid_value);
    EXPECT_EQ(result.messages[0].names, Lines{"R1"});
}

TEST(Netlist, ColumnsCountCharactersAndTabsDoNotShiftTheMarker) {
    const ReadResult result = read_netlist("R1\ta\t0 5\xc2\xb5x\nR\xc3\xa4 a 0 1\n");
    ASSERT_EQ(result.messages.size(), 2U);
    EXPECT_EQ(result.messages[0].column, 8U);
    EXPECT_EQ(result.messages[0].excerpt, "R1 a 0 5\xc2\xb5x");
    EXPECT_EQ(result.messages[0].marker, "       ^");
    EXPECT_NE(result.messages[1].text.find("contains '\xc3\xa4'"), std::string::npos) << result.messages[1].text;
}

TEST(Netlist, LongLinesAreShownAroundTheMistake) {
    const std::string blanks(3000, ' ');
    const ReadResult result = read_netlist("R1 a" + blanks + "0 bad" + blanks + "x\n");
    ASSERT_EQ(result.messages.size(), 1U);
    const Message& message = result.messages[0];
    EXPECT_EQ(message.column, 3007U);
    EXPECT_LT(message.excerpt.size(), 120U);
    EXPECT_EQ(message.excerpt.substr(message.marker.size() - 1, 3), "bad");
}

TEST(Netlist, ErrorsOfParts) {
    const std::pair<const char*, const char*> cases[] = {
        {"X1 a 0 5", "t:1:1: error: unknown kind of part 'X1'; its name must begin with R C L W D V I E G F or H"},
        {"R1", "t:1:3: error: expected the first node of R1 after 'R1'"},
        {"R1 a", "t:1:5: error: expected the second node of R1 after 'a'"},
        {"R1 a 0", "t:1:7: error: expected the resistance of R1 after '0'"},
        {"R1 a 0 5 6", "t:1:10: error: unexpected '6' after the description of R1"},
        {"R1 a 0 10kx", "t:1:8: error: '10kx' is not a number: 'kx' is not a known unit"},
        {"R1 a 0 5volt5", "t:1:8: error: '5volt5' is not a number"},
        {"R1 a 0 1e999", "t:1:8: error: '1e999' is too large"},
        {"R1 a 0 nan", "t:1:8: error: 'nan' is not a number"},
        {"R1 a 0 inf", "t:1:8: error: 'inf' is not a number"},
        {"R1 a 0 0", "t:1:8: error: resistance must be greater than 0, got 0; use a part W for an ideal wire"},
        {"R1 a 0 = 5", "t:1:8: error: expected the resistance of R1, got '='"},
        {"R1 a, 0 5", "t:1:5: error: expected the second node of R1, got ','"},
        {"C1 a 0 0", "t:1:8: error: capacitance must be greater than 0, got 0"},
        {"C1 a 0 1u 5", "t:1:11: error: expected ic= or the end of the line, got '5'"},
        {"C1 a 0 1u ic 5", "t:1:14: error: expected '=' and the initial value, got '5'"},
        {"L1 a 0 -1m", "t:1:8: error: inductance must be greater than 0, got -0.001"},
        {"W1 a 0 5", "t:1:8: error: unexpected '5' after the description of W1"},
        {"R! a 0 5", "t:1:1: error: the name 'R!' contains '!'; allowed are letters, digits and _ + - . : / $ [ ]"},
        {"D1 a 0 nomodel", "t:1:1: error: D1 uses the model 'nomodel', which does not exist"},
        {"V1 a a 5", "t:1:6: error: both ends of V1 are on node 'a', which leaves no room for its voltage"},
        {"V1 a a sin(0 1 50)", "t:1:6: error: both ends of V1 are on node 'a', which leaves no room for its voltage"},
        {"V1 a 0 sin(1 2)", "t:1:15: error: sin needs offset, amplitude, frequency and at most delay, damping and phase, got 2 numbers"},
        {"V1 a 0 sin(1 2 0)", "t:1:16: error: frequency must be greater than 0, got 0"},
        {"V1 a 0 sin 1 2 50", "t:1:12: error: expected '(', got '1'"},
        {"V1 a 0 sin(1 2 50", "t:1:18: error: expected a number or ')' after '50'"},
        {"V1 a 0 pulse(0 1 0 0 0 1 2 3)", "t:1:28: error: pulse needs low, high and at most delay, rise, fall, width and period, got 8 numbers"},
        {"V1 a 0 pulse(0 1 0 1 1 1 2)", "t:1:26: error: period must not be shorter than rise, width and fall together, 3 s, got 2"},
        {"V1 a 0 pwl(0 1 2)", "t:1:17: error: pwl needs pairs of time and value, got 3 numbers"},
        {"V1 a 0 pwl(0 1 1 2 1 3)", "t:1:20: error: pwl times must increase, got 1 after 1"},
        {"V1 a 0 saw(0 1)", "t:1:8: error: expected a value, dc, ac, sin, pulse, exp or pwl, got 'saw'"},
        {"V1 a 0 5 6", "t:1:10: error: expected ac, sin, pulse, exp or pwl, got '6'"},
        {"V1 a 0 ac", "t:1:10: error: expected the ac magnitude of V1 after 'ac'"},
        {"F1 a 0 V9 2", "t:1:1: error: F1 is controlled by 'V9', which does not exist"},
        {"+ 5", "t:1:1: error: '+' continues a statement, but there is none before it"},
        {"R1 a 0 {", "t:1:8: error: '{' without '}'"},
        {"R1 a 0 }", "t:1:8: error: '}' without '{'"},
        {"R1 a 0 {x}", "t:1:8: error: the parameter 'x' is not defined"},
        {"= 5", "t:1:1: error: expected the name of a part or a directive, got '='"},
    };
    for (const auto& [text, message] : cases) {
        const Lines messages = messages_of(text);
        ASSERT_FALSE(messages.empty()) << text;
        EXPECT_EQ(messages[0], message) << text;
        EXPECT_EQ(messages.size(), 1U) << text;
    }
}

TEST(Netlist, ErrorsOfDirectives) {
    const std::string parts = "V1 a 0 1\nR1 a 0 1\nC1 a 0 1\n";
    const std::pair<const char*, const char*> cases[] = {
        {".foo", "4:1: error: unknown directive '.foo'; known are .op .dc .ac .tran .print .model .param .options .temp .title .place .end"},
        {".op 1", "4:5: error: unexpected '1' after .op"},
        {".dc V1 0 5 0", "4:1: error: the step of a sweep must not be 0"},
        {".dc V1 0 5 -1", "4:1: error: the step -1 leads away from 5 when starting at 0"},
        {".dc V1 5 0 1", "4:1: error: the step 1 leads away from 0 when starting at 5"},
        {".dc V9 0 5 1", "4:1: error: the part 'V9' to be swept does not exist"},
        {".dc C1 0 5 1", "4:1: error: only parts V, I and R can be swept, and 'C1' is a capacitor"},
        {".dc R1 0 5 1", "4:1: error: resistance must be greater than 0, but the sweep of R1 reaches 0"},
        {".dc V1 0 5 1 v1 0 5 1", "4:1: error: the two swept parts must be different"},
        {".dc V1 0 5", "4:11: error: expected the step of the sweep after '5'"},
        {".ac log 5 1 10", "4:5: error: expected dec, oct or lin, got 'log'"},
        {".ac dec 0 1 10", "4:1: error: the number of points must be at least 1, got 0"},
        {".ac dec 1.5 1 10", "4:9: error: expected the number of points, a whole number of at least 1, got '1.5'"},
        {".ac dec 5 0 10", "4:1: error: the first frequency must be greater than 0, got 0"},
        {".ac dec 5 10 1", "4:1: error: the last frequency must not be below the first one, 10 Hz, got 1"},
        {".tran 0 1", "4:1: error: the print step must be greater than 0, got 0"},
        {".tran 2 1", "4:1: error: the stop time must not be shorter than the print step, 2 s, got 1"},
        {".tran 1 5 -1", "4:1: error: the start time must not be negative, got -1"},
        {".tran 1 5 5", "4:1: error: the start time must be before the stop time, 5 s, got 5"},
        {".tran 1 5 0 now", "4:13: error: unexpected 'now' after the description of the analysis"},
        {".print", "4:7: error: expected something to print, such as v(out) or i(R1) after '.print'"},
        {".print a", "4:8: error: expected v(node), v(node,node), i(part) or p(part), got 'a'"},
        {".print v(b)", "4:10: error: v(b) asks for the node 'b', which does not exist"},
        {".print i(R7)", "4:10: error: i(R7) asks for the part 'R7', which does not exist"},
        {".print v(a", "4:11: error: expected ')' after 'a'"},
        {".model m npn(is=1)", "4:10: error: unknown type of model 'npn'; only d (diode) exists"},
        {".model m d(tt=1n)", "4:12: error: unknown model parameter 'tt'; known are is n rs cjo bv ibv"},
        {".model m d(is=0)", "4:15: error: is must be greater than 0, got 0"},
        {".model m d(rs=-1)", "4:15: error: rs must not be negative, got -1"},
        {".model m d(is=1f", "4:17: error: expected a model parameter or ')' after '1f'"},
        {".options speed=9", "4:10: error: unknown option 'speed'; known are reltol abstol vntol gmin itl method negr maxstep"},
        {".options reltol", "4:16: error: expected '=' and a value after 'reltol'"},
        {".options reltol=2", "4:17: error: reltol must be greater than 0 and at most 1, got 2"},
        {".options itl=2.5", "4:14: error: itl must be a whole number from 1 to 1000000, got '2.5'"},
        {".options method=gear", "4:17: error: expected trap or be, got 'gear'"},
        {".options negr=2", "4:15: error: negr must be 0 or 1, got '2'"},
        {".temp", "4:6: error: expected a temperature in degrees Celsius after '.temp'"},
        {".temp -274", "4:7: error: the temperature must be above -273.15 degrees Celsius, got -274"},
        {".title", "4:7: error: expected the text of the title after '.title'"},
        {".param x", "4:9: error: expected '=' after 'x'"},
        {".param", "4:7: error: expected the name of the parameter after '.param'"},
        {".param x={x}", "4:10: error: the parameter 'x' is defined by itself"},
        {".model", "4:7: error: expected the name of the model after '.model'"},
        {".place R1 0 0 1", "4:16: error: expected four whole numbers for the position after '1'"},
        {".place R1 0 0 1 1.5", "4:17: error: expected a whole number from -1000000 to 1000000, got '1.5'"},
        {".place R9 0 0 1 1", "4:8: error: the part 'R9' does not exist"},
    };
    for (const auto& [text, message] : cases) {
        const Lines messages = messages_of(parts + text + "\n");
        ASSERT_FALSE(messages.empty()) << text;
        EXPECT_EQ(messages[0], std::string("t:") + message) << text;
        EXPECT_EQ(messages.size(), 1U) << text;
    }
}

TEST(Netlist, NamesMayBeUsedOnlyOnce) {
    EXPECT_EQ(messages_of("V1 a 0 1\nR2 a 0 1\n\nr2 b 0 1\n"), Lines{"t:4:1: error: part name 'r2' is already used on line 2"});
    EXPECT_EQ(messages_of(".param x=1\n.param X=2\n"), Lines{"t:2:8: error: parameter name 'X' is already used on line 1"});
    EXPECT_EQ(messages_of(".model m d()\n.model M d()\n"), Lines{"t:2:8: error: model name 'M' is already used"});
    EXPECT_EQ(messages_of(".title a\n.title b\n"), Lines{"t:2:1: error: the title is already given on line 1"});
    EXPECT_EQ(messages_of("R1 a 0 1\n.place R1 0 0 0 1\n.place r1 0 0 0 1\n"),
              Lines{"t:3:8: error: the part 'r1' already has a position"});
}

TEST(Netlist, AllErrorsAreReportedInTheOrderOfTheText) {
    const Lines messages = messages_of(
        ".print v(nowhere)\n"
        "R1 a 0 -5\n"
        "F1 a 0 V9 2\n"
        "V1 a 0 {volts}\n"
        ".param volts=5x\n"
        "R1 b 0 1\n");
    ASSERT_EQ(messages.size(), 3U);  // line 1 may be a consequence of the others, line 4 is one
    EXPECT_EQ(messages[0].substr(0, 5), "t:2:8");
    EXPECT_EQ(messages[1].substr(0, 5), "t:3:1");
    EXPECT_EQ(messages[2].substr(0, 6), "t:5:14");
}

TEST(Netlist, AtMostTwentyErrorsAreListed) {
    std::string text;
    for (int i = 0; i < 50; ++i) text += "R" + std::to_string(i) + " a 0 0\n";
    const ReadResult result = read_netlist(text);
    EXPECT_EQ(result.messages.size(), 20U);
    EXPECT_EQ(result.messages.back().line, 20U);
    EXPECT_EQ(result.omitted_errors, 30U);
}

TEST(Netlist, WarnsAboutTraps) {
    EXPECT_EQ(messages_of("R1 a 0 5M\n"),
              Lines{"t:1:8: warning: '5M' means 0.005, because M stands for milli; mega is written meg"});
    EXPECT_EQ(messages_of("R1 a 0 1\n.ac dec 1 1u 1MHz\n"),
              Lines{"t:2:14: warning: '1MHz' means 0.001, because M stands for milli; mega is written meg"});
    EXPECT_EQ(messages_of("V1 a 0 sin(0 1 1MHz)\n").size(), 1U);
    EXPECT_EQ(messages_of("C1 a 0 1F\n"),
              Lines{"t:1:8: warning: '1F' means 1e-15 farad, because F stands for femto; leave the letter out for farad"});
    EXPECT_EQ(messages_of(".param r=2M\nR1 a 0 {r}\n").size(), 1U);
    EXPECT_TRUE(messages_of("R1 a 0 5meg\nC1 a 0 1uF\nV1 b 0 5M\nR2 b 0 5m\n").empty());
}

TEST(Netlist, WarnsAboutPartsWithoutEffect) {
    for (const char* text : {"R1 a A 5", "C1 a a 5", "W1 0 gnd"}) {
        const ReadResult result = read_netlist(text);
        EXPECT_TRUE(result.circuit) << text;
        ASSERT_EQ(result.messages.size(), 1U) << text;
        EXPECT_TRUE(result.messages[0].is_warning) << text;
        EXPECT_NE(result.messages[0].text.find("both ends of"), std::string::npos);
    }
}

TEST(Netlist, WarnsAboutTextAfterTheEnd) {
    EXPECT_EQ(messages_of("R1 a 0 1\n.end\n* fine\n\nR2 a 0 1\nR3 a 0 1\n"), Lines{"t:5:1: warning: everything after .end is ignored"});
    EXPECT_EQ(messages_of("R1 a 0 1\n.end here\n"), Lines{"t:2:6: warning: everything after .end is ignored"});
    EXPECT_EQ(read("R1 a 0 1\n.END\nR2 a 0 1\n").parts().size(), 1U);
}

TEST(Netlist, RefusesBytesThatAreNotText) {
    using namespace std::string_literals;
    EXPECT_EQ(messages_of("R1 a 0 1\0\n"s), Lines{"t:1:9: error: the text contains a NUL byte"});
    EXPECT_EQ(messages_of("* fine\nR1 a 0 \xff\n"), Lines{"t:2:8: error: the text is not valid UTF-8"});
    EXPECT_EQ(messages_of("* \xc0\xaf\n").size(), 1U) << "an overlong encoding, in a comment";
    EXPECT_EQ(messages_of("* \xed\xa0\x80\n").size(), 1U) << "a surrogate";
    EXPECT_EQ(messages_of("* \xe2\x82").size(), 1U) << "cut off";
    EXPECT_TRUE(messages_of("* \xe2\x82\xac \xf0\x9f\x92\xa1\n").empty());
}

TEST(Netlist, Limits) {
    ReadLimits limits;
    limits.bytes = 20;
    EXPECT_EQ(messages_of("R1 a 0 1\nR2 a 0 1\n* 1", limits), Lines{"t: error: the netlist has 21 bytes, the limit is 20"});
    EXPECT_TRUE(messages_of("R1 a 0 1\nR2 a 0 1\n* ", limits).empty());
    limits = {};
    limits.line = 8;
    EXPECT_EQ(messages_of("R1 a 0 1\nR2 a 0 10\nR3 a 0 1\n", limits),
              Lines{"t:2:1: error: the line is longer than 8 bytes, the limit"});
    limits = {};
    limits.parts = 2;
    EXPECT_EQ(messages_of("R1 a 0 1\nR2 a 0 1\nR3 a 0 1\nR4 a 0 1\n", limits), Lines{"t:3:1: error: more than 2 parts, the limit"});
    limits = {};
    limits.nodes = 3;
    EXPECT_TRUE(messages_of("R1 a 0 1\nR2 a b 1\n", limits).empty());
    EXPECT_EQ(messages_of("R1 a 0 1\nR2 a b 1\nR3 b c 1\n", limits), Lines{"t:3:1: error: more than 3 nodes, the limit"});
    EXPECT_EQ(ReadLimits().bytes, 16U * 1024 * 1024);
    EXPECT_EQ(ReadLimits().line, 1024U * 1024);
}

TEST(Netlist, ALongChainOfParameters) {
    std::string text = ".param p0=7\n";
    for (int i = 1; i <= 50000; ++i) text += ".param p" + std::to_string(i) + "={p" + std::to_string(i - 1) + "}\n";
    EXPECT_EQ(read(text + "R1 a 0 {p50000}\n").part("R1").value, 7);
}

TEST(Netlist, WrittenAndReadAgain) {
    const char* const text =
        ".title  A title with = signs\n"
        ".temp -40\n"
        ".options reltol=1e-5 abstol=2p vntol=3u gmin=1e-15 itl=77 method=be negr=1 maxstep=1e-7\n"
        ".model small d(is=2.5n n=1.8 rs=0.6 cjo=4p bv=100 ibv=5u)\n.model plain d()\n"
        "V1 in 0 dc 1 ac 0.5 -30 sin(0.1 0.2 1k 1u 3 45)\n"
        "V2 b 0 pulse(0 5 1u)\nV3 c 0 pulse(0 5 1u 2u 3u 4u 20u)\nV4 d 0 exp(0 1)\nV5 e 0 exp(0 1 1u 2u 3u 4u)\n"
        "V6 f 0 pwl(0 0 1e-6 0.3333333333333333 2e-6 -1 3e-6 1 4e-6 2 5e-6 3 6e-6 4 7e-6 5 8e-6 6 9e-6 7 1e-5 8 2e-5 9 3e-5 10)\n"
        "I1 0 in\nI2 0 in -0.1\n"
        "R1 in b 0.1\nR2 b +5v -7.7\nC1 c d 1e-7 ic=-3\nC2 c d 1\nL1 d e 1 ic=0\nL2 +5v e 1u\nW1 f x\n"
        "D1 x 0\nD2 x 0 small\nE1 y 0 in b 1e6\nG1 y 0 in b -2\nF1 y 0 V1 3\nH1 z y W1 4\n"
        ".op\n.dc V1 0 1 0.1\n.dc V1 0 1 0.1 R1 1 2 0.5\n.ac dec 7 1 1e6\n.ac oct 7 1 1e6\n.ac lin 7 1 1e6\n"
        ".tran 1e-6 1e-4\n.tran 1e-6 1e-4 5e-5 uic\n"
        ".print v(in) v(in,b) i(R1) p(D1) v(c) v(d) v(e) v(f) v(x) v(y) v(z) v(+5v) v(c,0) v(d,e) i(V1) i(V2) i(V3)\n"
        ".place R1 0 0 1 0\n.place V1 -5 3 -5 2\n";
    const Circuit circuit = read(text);
    const std::string written = write_netlist(circuit);
    const ReadResult again = read_netlist(written);
    ASSERT_TRUE(again.circuit) << written;
    EXPECT_TRUE(again.messages.empty());
    EXPECT_EQ(*again.circuit, circuit) << written;
    EXPECT_EQ(write_netlist(*again.circuit), written);
    for (std::size_t start = 0; start < written.size();) {
        const std::size_t end = written.find('\n', start);
        EXPECT_LE(end - start, 101U);
        start = end + 1;
    }
    EXPECT_EQ(read(write_netlist(Circuit())), Circuit());
}

TEST(Netlist, ACircuitBuiltInCodeIsWrittenAndReadAgain) {
    Circuit circuit;
    circuit.set_title("  blanks around  ");
    circuit.add(resistor("R" + std::string(63, 'x'), std::string(64, 'a'), std::string(64, 'b'), 1.0 / 3));
    circuit.add(capacitor("C1", "+", "-", 4.9e-324));
    Source source(-0.0);
    source.ac_phase = 10;
    circuit.add(voltage_source("V1", "ac", "dc", source));
    circuit.add_output(Quantity::voltage(std::string(64, 'a'), std::string(64, 'b')));
    const ReadResult again = read_netlist(write_netlist(circuit));
    ASSERT_TRUE(again.circuit) << write_netlist(circuit);
    EXPECT_EQ(*again.circuit, circuit);
}

}  // namespace
}  // namespace nodewise
