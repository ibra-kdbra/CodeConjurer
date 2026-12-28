#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace verlet::viewer {

struct Rgb {
    std::uint8_t r, g, b;
};

/// `at` between 0 and 1 along a row of colours.
template <std::size_t N>
Rgb blend(const std::array<Rgb, N>& colours, double at) {
    const double place = std::fmin(std::fmax(at, 0.0), 1.0) * static_cast<double>(N - 1);
    const std::size_t left = place >= static_cast<double>(N - 1) ? N - 2 : static_cast<std::size_t>(place);
    const double part = place - static_cast<double>(left);
    const auto mix = [part](std::uint8_t a, std::uint8_t b) {
        return static_cast<std::uint8_t>(std::lround(a + (b - a) * part));
    };
    const Rgb a = colours[left];
    const Rgb b = colours[left + 1];
    return {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b)};
}

/// Blue, white, orange and back. Red-green colour blindness leaves blue against orange intact, and neighbouring
/// colours also differ in brightness.
inline Rgb colour_by_order(std::uint64_t number, std::uint64_t period) {
    static constexpr std::array<Rgb, 7> ring{{{38, 70, 160},
                                              {70, 150, 220},
                                              {200, 225, 240},
                                              {250, 200, 90},
                                              {225, 125, 25},
                                              {120, 65, 50},
                                              {38, 70, 160}}};
    return blend(ring, static_cast<double>(number % period) / static_cast<double>(period));
}

/// Dark blue for 0 up to light yellow for `fastest` and above; the brightness alone tells the speed.
inline Rgb colour_by_speed(double speed, double fastest) {
    static constexpr std::array<Rgb, 5> ramp{
        {{35, 55, 120}, {80, 95, 130}, {140, 135, 125}, {205, 180, 95}, {255, 240, 140}}};
    return blend(ramp, fastest > 0 ? speed / fastest : 0.0);
}

}  // namespace verlet::viewer
