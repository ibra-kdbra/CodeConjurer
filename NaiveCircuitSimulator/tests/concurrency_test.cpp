#include <thread>

#include "support.hpp"

namespace nodewise {
namespace {

TEST(Concurrency, ManyThreadsShareOneCircuit) {
    const Circuit circuit = test::read(
        "V1 a 0 dc 3 ac 1 sin(3 1 1k)\nR1 a b 100\nD1 b c\nR2 c 0 1k\nC1 c 0 1u\nG1 0 c a b 1m\n");
    const auto everything = [&] {
        std::vector<double> results;
        const OperatingPoint point = operating_point(circuit);
        for (const PartResult& part : point.parts()) results.push_back(part.current);
        for (const auto& row : dc_sweep(circuit, {{"V1", 0, 5, 0.5}, {}}).rows) results.insert(results.end(), row.begin(), row.end());
        for (const auto& row : ac_sweep(circuit, {AcSweep::Spacing::decade, 3, 1, 1e5}).rows) results.push_back(std::abs(row[2]));
        for (const auto& row : transient(circuit, {10e-6, 1e-3}).rows) results.insert(results.end(), row.begin(), row.end());
        return results;
    };
    const std::vector<double> expected = everything();
    std::vector<std::vector<double>> results(8);
    std::vector<std::thread> threads;
    for (std::vector<double>& result : results) threads.emplace_back([&] { result = everything(); });
    for (std::thread& thread : threads) thread.join();
    for (const std::vector<double>& result : results) EXPECT_EQ(result, expected) << "every run gives the same bits";
}

TEST(Concurrency, ThreadsWithTheirOwnCircuits) {
    std::vector<int> solved(8);
    std::vector<std::thread> threads;
    for (std::size_t i = 0; i < solved.size(); ++i) {
        threads.emplace_back([&, i] {
            for (int round = 1; round <= 50; ++round) {
                const ReadResult read = read_netlist("V1 a 0 " + std::to_string(round) + "\nR1 a 0 " + std::to_string(i + 1) + "\nR2 a 0 0\n");
                if (read.circuit || read.messages.size() != 1) return;
                const Circuit circuit = test::read("V1 a 0 " + std::to_string(round) + "\nR1 a 0 " + std::to_string(i + 1) + "\n");
                if (operating_point(circuit).current("R1") == round / static_cast<double>(i + 1)) ++solved[i];
            }
        });
    }
    for (std::thread& thread : threads) thread.join();
    EXPECT_EQ(solved, std::vector<int>(solved.size(), 50));
}

}  // namespace
}  // namespace nodewise
