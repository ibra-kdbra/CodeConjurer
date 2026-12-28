#include "common/errors.hpp"
#include "common/text.hpp"
#include "structural/facade.hpp"
#include "structural/lessons.hpp"
#include "structural/report_parts.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <random>

namespace {

using namespace patterns::facade;
using patterns::InputError;
using support::contains;
using support::message_of;

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "facade"});
    return support::run({patterns::structural_lessons()}, arguments);
}

TEST(FacadeTest, SceneOfTheReadme) {
    EXPECT_EQ(report("north,3;south,4;north,5", Style::text),
              "north  2 values  3.0 to 5.0  mean 4.0\n"
              "south  1 value   4.0 to 4.0  mean 4.0\n");
    EXPECT_EQ(report("north,3;south,4;north,5", Style::markdown),
              "| place | values | smallest | largest | mean |\n"
              "| --- | ---: | ---: | ---: | ---: |\n"
              "| north | 2 | 3.0 | 5.0 | 4.0 |\n"
              "| south | 1 | 4.0 | 4.0 | 4.0 |\n");
}

TEST(FacadeTest, LinesAndBlanks) {
    const std::string expected = report("north,3;south,4;north,5", Style::text);
    EXPECT_EQ(report("north,3\nsouth,4\nnorth,5\n", Style::text), expected);
    EXPECT_EQ(report("north,3\r\nsouth,4\r\nnorth,5\r\n", Style::text), expected);
    EXPECT_EQ(report(";; north , 3 ;\n\tsouth,\t4;north,5; ;", Style::text), expected);
    for (const char* nothing : {"", ";", "\n\n", " ; "}) EXPECT_EQ(report(nothing, Style::text), "no values\n");
    EXPECT_EQ(report("", Style::markdown),
              "| place | values | smallest | largest | mean |\n"
              "| --- | ---: | ---: | ---: | ---: |\n");
}

TEST(FacadeTest, EveryMistakeHasTheNumberOfItsLine) {
    const auto mistake = [](const std::string& data) {
        return message_of<InputError>([&data] { report(data, Style::text); });
    };
    EXPECT_EQ(mistake("a,1;b"), "line 2: a comma between place and value is missing in \"b\"");
    EXPECT_EQ(mistake("a,1;;b,2,"), "line 3: there is more than one comma in \"b,2,\"");  // blank lines count
    EXPECT_EQ(mistake("a,3,5"), "line 1: there is more than one comma in \"a,3,5\"");
    EXPECT_EQ(mistake("a,1\n,2"), "line 2: the place has no name");
    EXPECT_EQ(mistake("a,"), "line 1: \"\" is not a number");
    for (const std::string wrong : {"x", "1 2", "0x10", "--1", "1.5m", "nan", "inf", "-inf", "1e999"}) {
        EXPECT_EQ(mistake("a,1;b," + wrong), "line 2: \"" + wrong + "\" is not a number");
    }
    EXPECT_EQ(mistake("a,1.1e15"), "line 1: the value \"1.1e15\" is not between -1e15 and 1e15");
    EXPECT_EQ(mistake("a,-1e300"), "line 1: the value \"-1e300\" is not between -1e15 and 1e15");
    EXPECT_EQ(mistake(std::string(61, 'x') + ",1"), "line 1: the name of the place has more than 60 characters");
    EXPECT_TRUE(contains(mistake("a\tb,1"), "line 1: the name of the place cannot be printed"));
    EXPECT_TRUE(contains(mistake("a\x7f,1"), "line 1: the name of the place cannot be printed"));
    EXPECT_TRUE(contains(mistake("a\xff,1"), "line 1: the name of the place cannot be printed"));
    EXPECT_TRUE(contains(mistake("a\xc2\x9b,1"), "line 1: the name of the place cannot be printed"));
}

TEST(FacadeTest, ColumnsStayStraight) {
    EXPECT_EQ(report("K\xc3\xb6ln,-10;a,2.25;a,1000", Style::text),
              "K\xc3\xb6ln  1 value   -10.0 to -10.0  mean -10.0\n"
              "a     2 values  2.3 to 1000.0   mean 501.1\n");
    EXPECT_NO_THROW(report(std::string(60, 'x') + ",1", Style::text));
}

TEST(FacadeTest, MarkdownKeepsTheNames) {
    EXPECT_TRUE(contains(report("a|b*c*\\,1", Style::markdown), "| a\\|b\\*c\\*\\\\ | 1 | 1.0 |"));
}

double mean_of(const std::string& data) { return summarize(check_lines(read_lines(data))).at(0).mean; }

TEST(FacadeTest, MeansOfVeryDifferentValues) {
    EXPECT_DOUBLE_EQ(mean_of("a,1e15;a,0.3;a,-1e15"), 0.1);
    EXPECT_DOUBLE_EQ(mean_of("a,0.3;a,1e15;a,-1e15"), 0.1);
    EXPECT_DOUBLE_EQ(mean_of("a,1e15;a,1e15"), 1e15);
    std::string data;
    for (int i = 0; i < 10'000; ++i) data += "a,0.1;";
    EXPECT_EQ(mean_of(data), 0.1);
    EXPECT_EQ(report("a,-0.04;a,0.01", Style::text), "a  2 values  0.0 to 0.0  mean 0.0\n");  // no -0.0
}

TEST(FacadeTest, RandomDataComparedWithASimpleCalculation) {
    std::mt19937 random(5);
    for (int round = 0; round < 200; ++round) {
        std::string data;
        std::map<std::string, std::vector<int>> expected;  // whole numbers, so that nothing is rounded
        std::vector<std::string> order;
        for (std::size_t lines = random() % 30; lines > 0; --lines) {
            const std::string place(1 + random() % 2, static_cast<char>('a' + random() % 3));
            const int value = static_cast<int>(random() % 2001) - 1000;
            data += place + ',' + std::to_string(value) + (random() % 2 == 0 ? ";" : "\n");
            if (expected[place].empty()) order.push_back(place);
            expected[place].push_back(value);
        }
        const std::vector<Summary> summaries = summarize(check_lines(read_lines(data)));
        ASSERT_EQ(summaries.size(), order.size());
        for (std::size_t i = 0; i < order.size(); ++i) {
            const std::vector<int>& values = expected[order[i]];
            int sum = 0;
            for (const int value : values) sum += value;
            EXPECT_EQ(summaries[i].place, order[i]);
            EXPECT_EQ(summaries[i].values, values.size());
            EXPECT_EQ(summaries[i].smallest, *std::min_element(values.begin(), values.end()));
            EXPECT_EQ(summaries[i].largest, *std::max_element(values.begin(), values.end()));
            EXPECT_DOUBLE_EQ(summaries[i].mean, static_cast<double>(sum) / static_cast<double>(values.size()));
        }
    }
}

TEST(FacadeTest, ThePartsCanBeUsedAlone) {
    const std::vector<Line> lines = read_lines("\nnorth , x");
    ASSERT_EQ(lines.size(), 1U);
    EXPECT_EQ(lines[0].number, 2U);
    EXPECT_EQ(lines[0].place, "north");
    EXPECT_EQ(lines[0].value, "x");  // the reader does not judge
    EXPECT_THROW(check_lines(lines), InputError);
    EXPECT_EQ(as_text(summarize({{"somewhere", 1}, {"somewhere", 2}})), "somewhere  2 values  1.0 to 2.0  mean 1.5\n");
}

TEST(FacadeTest, Options) {
    EXPECT_EQ(run({"--data", "a,1", "--style", "markdown"}).out, report("a,1", Style::markdown));
    EXPECT_EQ(run({}).out, report("north,3;south,4;north,5", Style::text));
    auto result = run({"--data", "a,1;b"});
    EXPECT_EQ(result.status, 1);
    EXPECT_EQ(result.out, "");
    result = run({"--style", "html"});
    EXPECT_EQ(result.status, 1);
    EXPECT_TRUE(contains(result.err, "known are text, markdown"));
}

}  // namespace
