// Running code that may hang, crash or fill the memory without suffering from it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace abidump {

struct WorkLimits {
    std::uint64_t task_milliseconds = 500;           ///< processor time for one task
    std::uint64_t total_milliseconds = 10000;        ///< processor time for all tasks, plus a little for each of them
    std::uint64_t memory = std::uint64_t{64} << 20;  ///< bytes that the worker may use in addition to what it starts with
    std::uint64_t total_output = std::uint64_t{64} << 20;
    std::size_t failures = 20;  ///< after so many tasks that had to be stopped, the rest is not tried any more
};

/// Calls `task(0)` ... `task(count - 1)` in a second process and returns the results in this order. A task that
/// crashed or crossed a limit has no result. Returns nothing at all if no second process can be started.
std::optional<std::vector<std::optional<std::string>>> run_isolated(std::size_t count,
                                                                    const std::function<std::string(std::size_t)>& task,
                                                                    const WorkLimits& limits);

}  // namespace abidump
