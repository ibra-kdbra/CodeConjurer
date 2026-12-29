#pragma once

#include <cstddef>
#include <cstdint>

namespace vitefa {

constexpr std::size_t kMaxEnvironmentName = 128;
constexpr std::size_t kMaxSettingName = 255;
constexpr std::size_t kMaxValue = std::size_t{1} << 20;
constexpr std::size_t kMaxSettings = 100000;
constexpr std::size_t kMaxEnvironments = 10000;
constexpr std::size_t kMaxKeys = 100000;
constexpr std::size_t kMaxKeyName = 64;
constexpr std::size_t kMaxServerName = 64;
constexpr std::size_t kMaxAgentName = 255;
constexpr std::size_t kMaxComment = 1024;
constexpr std::size_t kMinSecret = 32;
constexpr std::size_t kMaxSecret = 64;
constexpr int kMaxJsonDepth = 64;
constexpr std::uint16_t kDefaultPort = 20000;

}  // namespace vitefa
