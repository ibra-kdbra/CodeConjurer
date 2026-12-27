#include "model/sampler.hpp"

#include <algorithm>

#include "model/units.hpp"

namespace model {

std::optional<double> share(std::optional<std::uint64_t> part, std::optional<std::uint64_t> whole) {
    if (!part || !whole || *whole == 0) return std::nullopt;
    return std::clamp(100.0 * static_cast<double>(*part) / static_cast<double>(*whole), 0.0, 100.0);
}

std::optional<double> busy_percent(const proc::ProcessorTimes& before, const proc::ProcessorTimes& now) {
    using Times = proc::ProcessorTimes;
    double busy = 0;
    double idle = 0;
    for (std::size_t state = 0; state < now.ticks.size(); ++state) {
        // Some counters may run backwards for a moment, which means that nothing was added.
        if (now.ticks[state] <= before.ticks[state]) continue;
        const auto passed = static_cast<double>(now.ticks[state] - before.ticks[state]);
        (state == Times::idle || state == Times::iowait ? idle : busy) += passed;
    }
    if (busy + idle <= 0) return std::nullopt;
    return 100.0 * busy / (busy + idle);
}

std::optional<double> Sampler::follow(std::optional<Load>& memory, const proc::ProcessorTimes& now) {
    std::optional<double> percent;
    if (memory) {
        percent = busy_percent(memory->times, now);
        if (!percent) percent = memory->percent;
    }
    memory = Load{now, percent};
    return percent;
}

Snapshot Sampler::next(proc::SystemReading reading) {
    Snapshot snapshot;
    snapshot.host = std::move(reading.host);
    snapshot.kernel = std::move(reading.kernel);
    snapshot.system_name = std::move(reading.system_name);
    snapshot.uptime = reading.uptime;
    snapshot.load = reading.load;
    // In a saved state no time passes. That its processes have used none since the last reading says nothing about them.
    const bool stands_still = reading.uptime && reading.uptime == uptime_;
    uptime_ = reading.uptime;

    if (reading.processors.total) snapshot.cpu_percent = follow(total_, *reading.processors.total);
    // Only cores that exist now are remembered; one that was switched off and on again starts anew.
    std::map<int, std::optional<Load>> cores;
    for (const auto& [number, times] : reading.processors.cores) {
        auto& memory = cores[number];
        const auto known = cores_.find(number);
        if (known != cores_.end()) memory = known->second;
        snapshot.cores[number] = follow(memory, times);
    }
    cores_ = std::move(cores);

    const proc::MemoryNumbers& memory = reading.memory;
    snapshot.memory_total = memory.total;
    snapshot.memory_available = memory.available;
    if (memory.total && memory.available) {
        snapshot.memory_used = *memory.total - std::min(*memory.total, *memory.available);
    }
    snapshot.swap_total = memory.swap_total;
    if (memory.swap_total && memory.swap_free) {
        snapshot.swap_used = *memory.swap_total - std::min(*memory.swap_total, *memory.swap_free);
    }
    snapshot.core_limit = reading.limits.cores;
    snapshot.memory_limit = reading.limits.memory;
    snapshot.memory_limit_used = reading.limits.memory_used;

    std::unordered_map<std::uint64_t, Usage> usage;
    usage.reserve(reading.processes.size());
    snapshot.processes.reserve(reading.processes.size());
    for (proc::ProcessReading& process : reading.processes) {
        snapshot.processes.push_back(describe(process, snapshot, stands_still, usage));
        if (process.stat.state == 'R') ++snapshot.running;
    }
    usage_ = std::move(usage);
    return snapshot;
}

Process Sampler::describe(proc::ProcessReading& reading, const Snapshot& system, bool stands_still,
                          std::unordered_map<std::uint64_t, Usage>& usage) const {
    const proc::ProcessStat& stat = reading.stat;
    const auto ticks_per_second = static_cast<double>(settings_.ticks_per_second);

    Process process;
    process.identity = {reading.number, stat.start_ticks.value_or(0)};
    process.parent = stat.parent;
    process.state = stat.state;
    process.user_number = reading.user;
    if (reading.user) process.user = reading.user_name.empty() ? std::to_string(*reading.user) : reading.user_name;
    process.resident = reading.resident_bytes;
    process.memory_percent = share(reading.resident_bytes, system.memory_total);

    if (stat.start_ticks && system.uptime) {
        // The start is counted in ticks and the up time is read a little earlier, so a new process may seem to start in
        // the future by a fraction of a second. More than that means that the two numbers do not belong together.
        const double age = *system.uptime - static_cast<double>(*stat.start_ticks) / ticks_per_second;
        if (age > -1) process.age_seconds = std::max(age, 0.0);
    }

    std::uint64_t ticks = 0;
    const bool ticks_known =
        stat.user_ticks && stat.system_ticks && !__builtin_add_overflow(*stat.user_ticks, *stat.system_ticks, &ticks);
    if (ticks_known) {
        process.cpu_seconds = static_cast<double>(ticks) / ticks_per_second;
        const auto known = usage_.find(reading.number);
        const bool same = known != usage_.end() && stat.start_ticks && known->second.start == *stat.start_ticks;
        if (same) {
            const Usage& before = known->second;
            const std::chrono::duration<double> passed = reading.time - before.time;
            const bool nothing_happened = passed.count() <= 0 || (stands_still && ticks == before.ticks);
            if (!nothing_happened) {
                const std::uint64_t used = ticks - std::min(ticks, before.ticks);
                process.cpu_percent = 100.0 * static_cast<double>(used) / ticks_per_second / passed.count();
            } else {
                process.cpu_percent = before.percent;
            }
        } else if (process.age_seconds && *process.age_seconds > 0.5) {
            process.cpu_percent = 100.0 * *process.cpu_seconds / *process.age_seconds;
        }
        if (process.cpu_percent && !system.cores.empty()) {
            // Ticks are counted roughly; a process cannot use more than everything there is.
            const auto cores = static_cast<double>(system.cores.size());
            process.cpu_percent = std::min(*process.cpu_percent, 100.0 * cores);
        }
        // Without a start time the next reading could not tell whether it is still the same process.
        if (stat.start_ticks) usage[reading.number] = {*stat.start_ticks, ticks, reading.time, process.cpu_percent};
        if (process.cpu_percent && settings_.relative_to_computer && !system.cores.empty()) {
            process.cpu_percent = *process.cpu_percent / static_cast<double>(system.cores.size());
        }
    }

    process.name = stat.name;
    process.arguments = std::move(reading.arguments);
    // Without its state the process could not be read at all, and nothing is known about its name either.
    process.command = stat.state || !stat.name.empty() || !process.arguments.empty()
                          ? command_text(process.arguments, process.name)
                          : unknown;
    return process;
}

}  // namespace model
