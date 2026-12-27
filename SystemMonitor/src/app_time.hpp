#pragma once

#include <chrono>

#include "model/sampler.hpp"
#include "proc/reader.hpp"

namespace app {

inline std::chrono::steady_clock::duration seconds(double count) {
    return std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(count));
}

inline model::Snapshot take_snapshot(proc::Reader& reader, model::Sampler& sampler) {
    model::Snapshot snapshot = sampler.next(reader.read());
    const auto since_epoch = std::chrono::system_clock::now().time_since_epoch();
    snapshot.time = std::chrono::duration<double>(since_epoch).count();
    return snapshot;
}

}  // namespace app
