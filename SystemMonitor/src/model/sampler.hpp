// Computes a snapshot from two readings of the system.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <unordered_map>

#include "model/snapshot.hpp"
#include "proc/reader.hpp"

namespace model {

// Share of the time between two readings in which a processor was busy, in percent. No value if no time has passed.
std::optional<double> busy_percent(const proc::ProcessorTimes& before, const proc::ProcessorTimes& now);

struct SamplerSettings {
    std::uint64_t ticks_per_second = 100;
    // Processor use of a process relative to the whole computer instead of one core.
    bool relative_to_computer = false;
};

class Sampler {
public:
    explicit Sampler(SamplerSettings settings) : settings_(settings) {}

    // Values that need two readings are missing in the first snapshot.
    Snapshot next(proc::SystemReading reading);

private:
    struct Usage {
        std::uint64_t start = 0;
        std::uint64_t ticks = 0;
        proc::TimePoint time;
        std::optional<double> percent;
    };
    struct Load {
        proc::ProcessorTimes times;
        std::optional<double> percent;
    };
    static std::optional<double> follow(std::optional<Load>& memory, const proc::ProcessorTimes& now);
    Process describe(proc::ProcessReading& reading, const Snapshot& system, bool stands_still,
                     std::unordered_map<std::uint64_t, Usage>& usage) const;

    SamplerSettings settings_;
    std::optional<double> uptime_;
    std::optional<Load> total_;
    std::map<int, std::optional<Load>> cores_;
    std::unordered_map<std::uint64_t, Usage> usage_;
};

}  // namespace model
