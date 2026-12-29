#pragma once

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <variant>
#include <vector>

#include "check.hpp"
#include "trig/drawing.hpp"
#include "trig/functions.hpp"
#include "trig/picture.hpp"

/// The same numbers on every system, unlike the distributions of the standard library.
class Dice {
public:
    explicit Dice(std::uint32_t seed) : engine_(seed) {}
    double between(double low, double high) { return low + (high - low) * (static_cast<double>(engine_()) / 4294967295.0); }
    int below(int count) { return static_cast<int>(engine_() % static_cast<std::uint32_t>(count)); }

private:
    std::mt19937 engine_;
};

inline bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

inline trig::FunctionSet setOf(const std::vector<trig::Function>& functions) { return trig::FunctionSet(functions); }

inline trig::Settings settingsFor(const std::vector<trig::Function>& functions) {
    trig::Settings settings;
    settings.functions = setOf(functions);
    return settings;
}

/// The texts of a drawing.
inline std::vector<trig::Label> labelsOf(const std::vector<trig::Item>& items) {
    std::vector<trig::Label> labels;
    for (const auto& item : items)
        if (const auto* label = std::get_if<trig::Label>(&item)) labels.push_back(*label);
    return labels;
}

inline bool hasLabel(const std::vector<trig::Item>& items, const std::string& text) {
    for (const auto& label : labelsOf(items))
        if (label.text == text) return true;
    return false;
}

/// How far two colours are apart, 0 to 255.
inline int difference(trig::Colour a, trig::Colour b) {
    return std::max({std::abs(a.red - b.red), std::abs(a.green - b.green), std::abs(a.blue - b.blue)});
}

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        std::random_device random;
        do path_ = std::filesystem::temp_directory_path() / ("trig-test-" + std::to_string(random()));
        while (!std::filesystem::create_directory(path_));
    }
    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

inline std::string contentOf(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}
