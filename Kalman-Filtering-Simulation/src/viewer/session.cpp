#include "session.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

#include "kfs/angle.hpp"
#include "output.hpp"

namespace kfs::viewer {
namespace {

using apps::left;
using apps::right;
using apps::rounded_text;

// Okabe and Ito's colours, which stay different with every common kind of colour blindness. Marks differ in shape, too.
constexpr Colour background{16, 22, 34};
constexpr Colour grid_colour{38, 48, 66};
constexpr Colour truth_colour{235, 235, 235};
constexpr Colour estimate_colour{86, 180, 233};
constexpr Colour good_colour{0, 190, 140};
constexpr Colour bad_colour{230, 159, 0};
constexpr Colour beacon_colour{240, 228, 66};
constexpr Colour panel_colour{8, 12, 20, 225};
constexpr Colour text_colour{225, 230, 238};

constexpr double text_unit = 2.0;  // pixels
constexpr double margin = 10.0;
constexpr double trail_spacing = 0.5;  // m
constexpr std::size_t most_trail_points = 20'000;
constexpr std::size_t most_fixes = 2'000;
constexpr double scan_visible = 0.5;  // s

Colour faded(Colour colour, std::uint8_t alpha) {
    colour.a = alpha;
    return colour;
}

/// Cuts a text that would not fit.
std::string shortened(const std::string& text, std::size_t length) {
    std::string result;
    std::size_t visible = 0;
    for (const char c : text) {
        const bool new_character = visible_length(std::string_view(&c, 1)) > 0;
        if (new_character && ++visible > length) return result.substr(0, result.size() - 1) + "...";
        result += c;
    }
    return result;
}

/// Texts on dark plates, so that they can be read above any map. No plate covers another one: in a small window the
/// later ones find no place and are left out.
class Panels {
public:
    Panels(Painting& painting, double width, double height) : painting_(painting), width_(width), height_(height) {}

    /// Uses the first of the corners where the text fits. Returns that corner, or nothing if there is none.
    std::optional<Point> add(const std::string& text, std::initializer_list<Point> corners, Colour colour) {
        std::size_t widest = 0;
        std::size_t lines = 0;
        for (std::size_t begin = 0; begin <= text.size(); ++lines) {
            const std::size_t end = std::min(text.find('\n', begin), text.size());
            widest = std::max(widest, visible_length(std::string_view(text).substr(begin, end - begin)));
            begin = end + 1;
        }
        const double width = static_cast<double>(widest) * glyph_advance * text_unit + 2 * margin;
        const double height = static_cast<double>(lines) * line_advance * text_unit + 2 * margin - 2 * text_unit;
        for (const Point corner : corners) {
            const Plate plate{corner, {corner.x + width, corner.y + height}};
            const bool outside = corner.x < 0 || corner.y < 0 || plate.end.x > width_ || plate.end.y > height_;
            // The first text is always shown, as much of it as the window holds.
            if (!plates_.empty() && (outside || std::any_of(plates_.begin(), plates_.end(), [&](const Plate& other) {
                    return corner.x < other.end.x && other.begin.x < plate.end.x && corner.y < other.end.y &&
                           other.begin.y < plate.end.y;
                }))) {
                continue;
            }
            plates_.push_back(plate);
            painting_.rectangle(corner, width, height, panel_colour);
            painting_.text(text, {corner.x + margin, corner.y + margin}, text_unit, colour);
            return corner;
        }
        return std::nullopt;
    }

private:
    struct Plate {
        Point begin;
        Point end;
    };
    Painting& painting_;
    double width_;
    double height_;
    std::vector<Plate> plates_;
};

double panel_width(std::size_t characters) {
    return static_cast<double>(characters) * glyph_advance * text_unit + 2 * margin;
}

/// 1, 2 or 5 times a power of ten metres, at least 70 pixels wide.
double grid_spacing(double scale) {
    const double wanted = 70.0 / scale;
    const double power = std::pow(10.0, std::floor(std::log10(wanted)));
    for (const double factor : {1.0, 2.0, 5.0}) {
        if (factor * power >= wanted) return factor * power;
    }
    return 10.0 * power;
}

std::string rate_text(const char* name, std::optional<double> rate) {
    return std::string(name) + ' ' + (rate ? apps::number_text(*rate) + " Hz" : std::string("off"));
}

std::optional<double> degrees(std::optional<double> radians) {
    return radians ? std::optional<double>(to_degrees(*radians)) : std::nullopt;
}

}  // namespace

const char* key_help() {
    return "1 ... 9, 0   scenario 1 ... 10\n"
           "R            start again\n"
           "SPACE        pause and go on\n"
           "N            one step while paused\n"
           "] / [        faster / slower\n"
           "+ / -        zoom, also mouse wheel\n"
           "F            next filter\n"
           "H            show or hide this help\n"
           "ESC          quit";
}

Session::Session(const Scenario& scenario, const RunOptions& options) : scenario_(scenario), options_(options) {
    start();
}

void Session::start() {
    simulation_ = std::make_unique<Simulation>(scenario_, options_);
    pacer_.reset();
    failure_.reset();
    true_trail_.clear();
    estimated_trail_.clear();
    fixes_.clear();
    scan_.clear();
    had_estimate_ = false;
    restarts_seen_ = 0;
    remember();
}

void Session::apply(Command command) {
    switch (command) {
        case Command::restart: start(); break;
        case Command::toggle_pause:
            paused_ = !paused_;
            pacer_.reset();
            break;
        case Command::single_step:
            if (paused_) step();
            break;
        case Command::faster: speed_ = std::min(speed_ + 1, fastest); break;
        case Command::slower: speed_ = std::max(speed_ - 1, 1); break;
        case Command::zoom_in: zoom(1.0); break;
        case Command::zoom_out: zoom(-1.0); break;
        case Command::next_filter:
            options_.filter = options_.filter == FilterKind::linear     ? FilterKind::extended
                              : options_.filter == FilterKind::extended ? FilterKind::unscented
                                                                        : FilterKind::linear;
            start();
            break;
        case Command::toggle_help: help_ = !help_; break;
    }
}

void Session::choose_scenario(std::size_t number) {
    const BuiltinScenario& builtin = builtin_scenarios().at(number);
    scenario_ = parse_scenario(builtin.text, builtin.name);
    start();
}

void Session::zoom(double steps) {
    scale_ = std::clamp(scale_ * std::pow(zoom_step, steps), smallest_scale, largest_scale);
}

void Session::tick(double elapsed) {
    if (paused_) return;
    for (int left_over = pacer_.steps_due(elapsed, speed_, scenario_.step_s); left_over > 0; --left_over) step();
}

void Session::step() {
    if (failure_ || simulation_->finished()) return;
    try {
        simulation_->step();
    } catch (const FilterError& error) {
        failure_ = error.what();
        return;
    }
    remember();
}

/// Adds a point if it lies apart from the last one. A full trail loses every second point, so its memory is limited
/// but its whole length stays visible.
void Session::extend(Trail& trail, Point point, bool fresh) {
    if (trail.empty() || fresh) trail.emplace_back();
    std::vector<Point>& piece = trail.back();
    if (!piece.empty() && std::hypot(point.x - piece.back().x, point.y - piece.back().y) < trail_spacing) return;
    if (piece.size() == most_trail_points) {
        for (std::size_t i = 0; 2 * i < piece.size(); ++i) piece[i] = piece[2 * i];
        piece.resize(piece.size() / 2);
    }
    piece.push_back(point);
}

void Session::remember() {
    const StepRecord& now = simulation_->now();
    extend(true_trail_, {now.truth.x, now.truth.y}, false);
    if (now.estimate) {
        const int restarts = simulation_->statistics().restarts;
        extend(estimated_trail_, {now.estimate->x, now.estimate->y}, !had_estimate_ || restarts != restarts_seen_);
        restarts_seen_ = restarts;
    }
    had_estimate_ = now.estimate.has_value();

    std::vector<MeasurementRecord> scan;
    for (const MeasurementRecord& m : simulation_->measurements()) {
        if (m.sensor == Sensor::gps) {
            fixes_.push_back({{m.first, m.second}, m.judgement.verdict != Verdict::rejected});
            if (fixes_.size() > most_fixes) fixes_.pop_front();
        } else if (m.sensor == Sensor::scanner) {
            if (!scan.empty() && scan.front().time != m.time) scan.clear();
            scan.push_back(m);
        }
    }
    if (!scan.empty()) scan_ = scan;
}

std::string Session::title() const {
    std::string title = "kfview: " + scenario_.name + ", " + name_of(options_.filter);
    if (failure_) return title + ", the filter has failed";
    if (simulation_->finished()) return title + ", finished";
    return title + (paused_ ? ", paused" : "");
}

/// The map follows the vehicle. y points up in the world and down on the screen.
Point Session::to_pixel(Point world, double width, double height) const {
    const VehicleState& vehicle = simulation_->now().truth;
    // Far away things stay at a finite place, which graphics cards need.
    const auto limited = [](double pixel) { return std::clamp(pixel, -1e5, 1e5); };
    return {limited(0.5 * width + (world.x - vehicle.x) * scale_),
            limited(0.5 * height - (world.y - vehicle.y) * scale_)};
}

void Session::paint(Painting& painting, double width, double height) const {
    painting.rectangle({0, 0}, width, height, background);
    paint_map(painting, width, height);
    paint_scan(painting, width, height);
    const StepRecord& now = simulation_->now();
    paint_vehicle(painting, {now.truth.x, now.truth.y}, now.truth.heading, truth_colour, width, height);
    if (now.estimate) {
        const Estimate& e = *now.estimate;
        const Point place{e.x, e.y};
        if (e.heading) {
            paint_vehicle(painting, place, *e.heading, estimate_colour, width, height);
        } else {
            painting.disc(to_pixel(place, width, height), 4, estimate_colour);
        }
        // Axes of the ellipse: the eigenvectors of the 2 x 2 covariance, in closed form.
        const Eigen::Matrix2d& p = e.position_covariance;
        const double middle = 0.5 * (p(0, 0) + p(1, 1));
        const double apart = std::hypot(0.5 * (p(0, 0) - p(1, 1)), p(0, 1));
        const double limit = chi_square_limit_2(0.95);
        painting.ellipse(to_pixel(place, width, height), std::min(std::sqrt(limit * (middle + apart)) * scale_, 1e5),
                         std::min(std::sqrt(limit * std::max(middle - apart, 0.0)) * scale_, 1e5),
                         -0.5 * std::atan2(2.0 * p(0, 1), p(0, 0) - p(1, 1)), 2, estimate_colour);
    }
    paint_panels(painting, width, height);
}

void Session::paint_map(Painting& painting, double width, double height) const {
    const VehicleState& vehicle = simulation_->now().truth;
    const double spacing = grid_spacing(scale_);
    const double half_width = 0.5 * width / scale_;
    const double half_height = 0.5 * height / scale_;
    for (double k = std::ceil((vehicle.x - half_width) / spacing); k * spacing <= vehicle.x + half_width; ++k) {
        const double x = to_pixel({k * spacing, 0}, width, height).x;
        painting.line({x, 0}, {x, height}, 1, grid_colour);
    }
    for (double k = std::ceil((vehicle.y - half_height) / spacing); k * spacing <= vehicle.y + half_height; ++k) {
        const double y = to_pixel({0, k * spacing}, width, height).y;
        painting.line({0, y}, {width, y}, 1, grid_colour);
    }

    const auto visible = [&](Point pixel, double size) {
        return pixel.x > -size && pixel.x < width + size && pixel.y > -size && pixel.y < height + size;
    };
    if (scenario_.gps) {
        for (const Circle& outage : scenario_.gps->outages) {
            const Point centre = to_pixel({outage.x, outage.y}, width, height);
            const double radius = std::min(outage.radius * scale_, 1e5);
            if (!visible(centre, radius)) continue;
            painting.ellipse(centre, radius, radius, 0, 2, bad_colour, true);
            painting.text("no GPS", {centre.x - 3 * glyph_advance * text_unit, centre.y - 6}, text_unit, bad_colour);
        }
    }
    for (const Beacon& beacon : simulation_->beacons()) {
        const Point p = to_pixel({beacon.x, beacon.y}, width, height);
        if (visible(p, 8)) painting.triangle({p.x, p.y - 7}, {p.x - 6, p.y + 5}, {p.x + 6, p.y + 5}, beacon_colour);
    }
    for (const auto& [trail, colour] : {std::pair(&true_trail_, truth_colour), std::pair(&estimated_trail_, estimate_colour)}) {
        for (const std::vector<Point>& piece : *trail) {
            for (std::size_t i = 1; i < piece.size(); ++i) {
                const Point a = to_pixel(piece[i - 1], width, height);
                const Point b = to_pixel(piece[i], width, height);
                if (visible(a, 50) || visible(b, 50)) painting.line(a, b, 1.5, faded(colour, 170));
            }
        }
    }
    for (const Fix& fix : fixes_) {
        const Point p = to_pixel(fix.place, width, height);
        if (!visible(p, 12)) continue;
        if (fix.used) {
            painting.plus(p, 4, 2, good_colour);
        } else {
            painting.cross(p, 6, 2.5, bad_colour);
        }
    }
}

void Session::paint_scan(Painting& painting, double width, double height) const {
    const StepRecord& now = simulation_->now();
    if (!now.estimate || !now.estimate->heading) return;
    const Estimate& e = *now.estimate;
    const Point from = to_pixel({e.x, e.y}, width, height);
    for (const MeasurementRecord& m : scan_) {
        if (now.time - m.time > scan_visible) continue;
        if (m.judgement.verdict == Verdict::used) {
            const Beacon& beacon = simulation_->beacons()[m.judgement.beacon - 1];
            painting.line(from, to_pixel({beacon.x, beacon.y}, width, height), 1, faded(good_colour, 150));
        } else if (m.judgement.verdict != Verdict::ignored) {
            // Where the scanner has seen something that the filter could not use.
            const double direction = *e.heading + m.second;
            const Point seen =
                to_pixel({e.x + m.first * std::cos(direction), e.y + m.first * std::sin(direction)}, width, height);
            painting.dashed_line(from, seen, 1, faded(bad_colour, 150));
            painting.ellipse(seen, 7, 7, 0, 2, bad_colour);
        }
    }
}

void Session::paint_vehicle(Painting& painting, Point place, double heading, Colour colour, double width,
                            double height) const {
    // A car seen from above with its rear axle at `place`, but never too small to see.
    const double size = std::max(scenario_.vehicle.wheelbase_m, 14.0 / scale_);
    const auto at = [&](double along, double across) {
        const double c = std::cos(heading);
        const double s = std::sin(heading);
        return to_pixel({place.x + size * (along * c - across * s), place.y + size * (along * s + across * c)}, width,
                        height);
    };
    painting.path({at(-0.25, -0.35), at(1.0, -0.35), at(1.3, 0), at(1.0, 0.35), at(-0.25, 0.35), at(-0.25, -0.35)}, 2,
                  colour);
    painting.line(at(0, -0.35), at(0, 0.35), 2, colour);
}

void Session::paint_panels(Painting& painting, double width, double height) const {
    const StepRecord& now = simulation_->now();
    const Statistics& s = simulation_->statistics();
    const std::size_t columns = static_cast<std::size_t>(std::clamp((width - 6 * margin) / (12 * text_unit), 20.0, 46.0));
    std::string head = shortened(scenario_.name, columns) + "\ntime " + rounded_text(now.time, 1) + " of " +
                       rounded_text(scenario_.step_s * static_cast<double>(scenario_.steps()), 1) + " s   speed " +
                       std::to_string(speed_) + "x\nfilter " + name_of(options_.filter) + "   seed " +
                       std::to_string(options_.seed) + '\n' +
                       rate_text("GPS", scenario_.gps ? std::optional(scenario_.gps->rate_hz) : std::nullopt) + "   " +
                       rate_text("gyro", scenario_.gyro ? std::optional(scenario_.gyro->rate_hz) : std::nullopt) +
                       "\n" +
                       rate_text("beacons", scenario_.beacons ? std::optional(scenario_.beacons->rate_hz) : std::nullopt);
    if (scenario_.beacons && !scenario_.beacons->identity) head += ", not identified";

    const std::optional<Estimate>& e = now.estimate;
    const auto row = [](const char* name, std::optional<double> truth, std::optional<double> estimate,
                        std::optional<double> error, int digits) {
        return "\n" + left(name, 9) + right(rounded_text(truth, digits), 9) + right(rounded_text(estimate, digits), 9) +
               right(rounded_text(error, digits), 8);
    };
    const auto value = [&](auto member) { return e ? std::optional<double>((*e).*member) : std::nullopt; };
    std::string table = "             true estimate     rms";
    table += row("x, m", now.truth.x, value(&Estimate::x), s.square_x.root(), 2);
    table += row("y, m", now.truth.y, value(&Estimate::y), s.square_y.root(), 2);
    table += row("head, deg", to_degrees(now.truth.heading), e ? degrees(e->heading) : std::nullopt,
                 degrees(s.square_heading.root()), 2);
    table += row("v, m/s", now.truth.speed, value(&Estimate::speed), s.square_speed.root(), 2);
    if (scenario_.gyro) {
        table += row("gyro off.", to_degrees(now.gyro_offset), e ? degrees(e->gyro_offset) : std::nullopt, std::nullopt, 2);
    }
    table += "\nNEES " + rounded_text(now.nees, 1) + ", average " + rounded_text(s.nees.value(), 1) + ", expected " +
             std::to_string(simulation_->components());

    std::string notice;
    if (failure_) {
        notice = "the filter has failed";
    } else if (simulation_->finished()) {
        notice = "finished   R: start again";
    } else if (paused_) {
        notice = "paused   SPACE: go on";
    } else if (!e) {
        notice = "no estimate yet";
    }
    const std::string scale_text = "grid " + apps::number_text(grid_spacing(scale_)) + " m";
    const std::string help = help_ ? key_help() + std::string(7, '\n') + std::string(40, ' ') : "H: help";
    const double help_height = help_ ? (9 + 7) * line_advance * text_unit + 2 * margin : 36.0;

    // The most important one first.
    Panels panels(painting, width, height);
    const Point corner = *panels.add(help, {{margin, height - help_height - margin}}, text_colour);
    panels.add(head, {{margin, margin}}, text_colour);
    // Beside the first panel, or below it in a narrow window.
    const double table_left = width - panel_width(35) - margin;
    panels.add(table, {{table_left, margin}, {table_left, 135.0}}, text_colour);
    if (!notice.empty()) {
        const double left_end = help_ ? panel_width(40) + 2 * margin : 0.0;
        const double middle = 0.5 * (left_end + width - panel_width(notice.size()));
        panels.add(notice, {{middle, 0.72 * height}, {margin, 135.0}}, bad_colour);
    }
    panels.add(scale_text, {{width - panel_width(scale_text.size()) - margin, height - 46}}, text_colour);
    if (!help_) return;
    // The meaning of the marks, drawn the way they appear on the map.
    double y = corner.y + margin + 10 * line_advance * text_unit;
    const double x = corner.x + margin + 10;
    const auto entry = [&](const char* meaning) {
        painting.text(meaning, {x + 24, y}, text_unit, text_colour);
        y += line_advance * text_unit;
    };
    painting.line({x - 8, y + 6}, {x + 8, y + 6}, 2.5, truth_colour);
    entry("true vehicle and its way");
    painting.line({x - 8, y + 6}, {x + 8, y + 6}, 2.5, estimate_colour);
    entry("estimate, ellipse holds 95 %");
    painting.plus({x, y + 6}, 4, 2, good_colour);
    entry("GPS fix, used");
    painting.cross({x, y + 6}, 6, 2.5, bad_colour);
    entry("GPS fix, refused");
    painting.triangle({x, y - 1}, {x - 6, y + 11}, {x + 6, y + 11}, beacon_colour);
    entry("beacon");
    painting.ellipse({x, y + 6}, 7, 7, 0, 2, bad_colour);
    entry("beacon echo, not used");
}

}  // namespace kfs::viewer
