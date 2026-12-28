#pragma once

#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kfs/simulation.hpp"
#include "pacer.hpp"
#include "painting.hpp"

namespace kfs::viewer {

/// What the user can do besides choosing a scenario by its number.
enum class Command {
    restart,
    toggle_pause,
    single_step,
    faster,
    slower,
    zoom_in,
    zoom_out,
    next_filter,
    toggle_help,
};

/// Everything that the viewer does, without the window: it turns commands and time into simulation steps, and the state
/// of the simulation into a painting.
class Session {
public:
    static constexpr int fastest = 50;
    static constexpr double zoom_step = 1.25;
    static constexpr double smallest_scale = 0.2;  // pixels per metre
    static constexpr double largest_scale = 100.0;

    Session(const Scenario& scenario, const RunOptions& options);

    void apply(Command command);

    /// Number 0 to 9: the built-in scenarios in the order of the keys 1 ... 9, 0.
    void choose_scenario(std::size_t number);
    void zoom(double steps);  ///< positive: in

    /// `elapsed` seconds have passed on the clock.
    void tick(double elapsed);
    /// One simulation step, whatever the clock says.
    void step();

    void paint(Painting& painting, double width, double height) const;
    std::string title() const;

    const Simulation& simulation() const { return *simulation_; }
    bool paused() const { return paused_; }
    bool help_shown() const { return help_; }
    int speed() const { return speed_; }
    double scale() const { return scale_; }
    /// Why the filter has given up, if it has.
    const std::optional<std::string>& failure() const { return failure_; }

private:
    struct Fix {
        Point place;
        bool used;
    };
    using Trail = std::vector<std::vector<Point>>;  // several pieces, because the estimate may start anew

    void start();
    void remember();
    static void extend(Trail& trail, Point point, bool fresh);

    Point to_pixel(Point world, double width, double height) const;
    void paint_map(Painting& painting, double width, double height) const;
    void paint_vehicle(Painting& painting, Point place, double heading, Colour colour, double width,
                       double height) const;
    void paint_scan(Painting& painting, double width, double height) const;
    void paint_panels(Painting& painting, double width, double height) const;

    Scenario scenario_;
    RunOptions options_;
    std::unique_ptr<Simulation> simulation_;
    Pacer pacer_;
    int speed_ = 1;
    double scale_ = 5.0;
    bool paused_ = false;
    bool help_ = true;
    std::optional<std::string> failure_;

    Trail true_trail_;
    Trail estimated_trail_;
    bool had_estimate_ = false;
    int restarts_seen_ = 0;
    std::deque<Fix> fixes_;
    std::vector<MeasurementRecord> scan_;  // the last one that has seen anything
};

/// The keys, for the help in the window. keyboard.hpp connects them with the commands.
const char* key_help();

}  // namespace kfs::viewer
