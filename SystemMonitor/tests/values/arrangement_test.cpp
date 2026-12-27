#include "model/arrangement.hpp"

#include <gtest/gtest.h>

namespace {

using namespace model;

Process make(std::uint64_t number, const std::string& user, std::uint32_t user_number, std::optional<double> cpu,
             std::optional<std::uint64_t> memory, const std::string& command) {
    Process process;
    process.identity = {number, 1};
    process.user = user;
    process.user_number = user_number;
    process.cpu_percent = cpu;
    process.resident = memory;
    process.cpu_seconds = static_cast<double>(number % 3);
    process.age_seconds = static_cast<double>(1000 - number);
    process.command = command;
    return process;
}

Snapshot sample() {
    Snapshot snapshot;
    snapshot.processes = {
        make(4, "root", 0, 5.0, 100, "Beta"),
        make(3, "anna", 1000, std::nullopt, 300, "alpha GRÖSSE"),
        make(9, "anna", 1000, 50.0, std::nullopt, "gamma"),
        make(1, "root", 0, 5.0, 200, "delta"),
    };
    return snapshot;
}

std::vector<std::uint64_t> numbers(const Snapshot& snapshot, const std::string& order, const Selection& selection = {}) {
    std::vector<std::uint64_t> result;
    for (const std::size_t position : arrange(snapshot, *parse_order(order), selection)) {
        result.push_back(snapshot.processes[position].identity.number);
    }
    return result;
}

using List = std::vector<std::uint64_t>;

TEST(Arrangement, EveryColumnInBothDirections) {
    const Snapshot snapshot = sample();
    EXPECT_EQ(numbers(snapshot, "cpu"), (List{9, 1, 4, 3}));
    EXPECT_EQ(numbers(snapshot, "-cpu"), (List{1, 4, 9, 3})) << "a missing value is last in both directions";
    EXPECT_EQ(numbers(snapshot, "mem"), (List{3, 1, 4, 9}));
    EXPECT_EQ(numbers(snapshot, "-mem"), (List{4, 1, 3, 9}));
    EXPECT_EQ(numbers(snapshot, "time"), (List{1, 4, 3, 9}));
    EXPECT_EQ(numbers(snapshot, "age"), (List{1, 3, 4, 9}));
    EXPECT_EQ(numbers(snapshot, "pid"), (List{1, 3, 4, 9}));
    EXPECT_EQ(numbers(snapshot, "-pid"), (List{9, 4, 3, 1}));
    EXPECT_EQ(numbers(snapshot, "user"), (List{3, 9, 1, 4}));
    EXPECT_EQ(numbers(snapshot, "command"), (List{3, 4, 1, 9}));
}

TEST(Arrangement, SelectsByUserAndText) {
    const Snapshot snapshot = sample();
    EXPECT_EQ(numbers(snapshot, "pid", {1000, ""}), (List{3, 9}));
    EXPECT_EQ(numbers(snapshot, "pid", {std::nullopt, "grösse"}), (List{3}));
    EXPECT_EQ(numbers(snapshot, "pid", {0, "BETA"}), (List{4}));
    EXPECT_EQ(numbers(snapshot, "pid", {std::nullopt, "nothing"}), List{});
}

TEST(Arrangement, UnknownColumns) {
    for (const char* wrong : {"", "-", "--mem", "memory", "CPU"}) EXPECT_FALSE(parse_order(wrong)) << wrong;
    EXPECT_EQ(name_of(Column::memory), "mem");
}

TEST(Arrangement, NoProcessAndOneProcess) {
    EXPECT_TRUE(arrange(Snapshot(), {}, {}).empty());
    Snapshot one;
    one.processes = {make(7, "x", 1, 1.0, 1, "x")};
    EXPECT_EQ(numbers(one, "mem"), List{7});
}

}  // namespace
