#include "kfs/scenario.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <system_error>
#include <utility>

namespace kfs {
namespace {

bool is_blank(char c) { return c == ' ' || c == '\t'; }

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && is_blank(text.front())) text.remove_prefix(1);
    while (!text.empty() && is_blank(text.back())) text.remove_suffix(1);
    return text;
}

/// Text from the file for a message: no control characters, and not too long.
std::string quoted(std::string_view text) {
    std::string result = "'";
    for (const char c : text.substr(0, 40)) result += static_cast<unsigned char>(c) < 32 || c == 127 ? '?' : c;
    return result + (text.size() > 40 ? "...'" : "'");
}

std::string plain(double value) {
    char text[40];
    return {text, std::to_chars(text, text + sizeof text, value).ptr};
}

/// The words after a key or an order, taken one by one.
class Words {
public:
    Words(std::string_view rest, std::string place) : all_(rest), rest_(rest), place_(std::move(place)) {}

    [[noreturn]] void fail(const std::string& reason) const { throw ScenarioError(place_ + ": " + reason); }

    bool empty() const { return trimmed(rest_).empty(); }
    std::string_view whole_text() {
        rest_ = {};
        return trimmed(all_);
    }

    std::string_view word(const char* what) {
        rest_ = trimmed(rest_);
        if (rest_.empty()) fail(std::string("missing value: ") + what);
        std::size_t length = 0;
        while (length < rest_.size() && !is_blank(rest_[length])) ++length;
        const std::string_view result = rest_.substr(0, length);
        rest_.remove_prefix(length);
        return result;
    }

    double number(const char* what, double low, double high) {
        const std::string_view text = word(what);
        double value = 0.0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc() || end != text.data() + text.size() || !std::isfinite(value)) {
            fail(std::string(what) + " must be a finite number, not " + quoted(text));
        }
        if (value < low || value > high) {
            fail(std::string(what) + " must be from " + plain(low) + " to " + plain(high) + ", not " + quoted(text));
        }
        return value;
    }
    double any(const char* what) { return number(what, -max_size, max_size); }
    double not_negative(const char* what) { return number(what, 0.0, max_size); }
    double positive(const char* what) {
        const double value = not_negative(what);
        if (value <= 0.0) fail(std::string(what) + " must be greater than 0");
        if (value < min_positive) fail(std::string(what) + " must be at least " + plain(min_positive));
        return value;
    }
    double rate() {
        const double value = number("rate", 0.0, max_rate_hz);
        if (value <= 0.0) fail("the rate must be greater than 0; leave the section out to switch the sensor off");
        if (value < min_positive) fail("the rate must be at least " + plain(min_positive));
        return value;
    }
    double probability(const char* what) { return number(what, 0.0, 1.0); }

    std::size_t count(const char* what, std::size_t most) {
        const double value = number(what, 0.0, static_cast<double>(most));
        if (value != std::floor(value)) fail(std::string(what) + " must be a whole number");
        return static_cast<std::size_t>(value);
    }

    /// Returns the place of the word in `choices`.
    std::size_t choice(const char* what, std::initializer_list<const char*> choices) {
        const std::string_view text = word(what);
        std::string list;
        std::size_t place = 0;
        for (const char* candidate : choices) {
            if (text == candidate) return place;
            list += (place++ == 0 ? "" : ", ") + std::string(candidate);
        }
        fail(std::string(what) + " must be one of " + list + ", not " + quoted(text));
    }

    void end() {
        if (!empty()) fail("unexpected " + quoted(trimmed(rest_)));
    }

private:
    std::string_view all_;
    std::string_view rest_;
    std::string place_;
};

struct Key {
    std::function<void(Scenario&, Words&)> read;
    bool repeatable = false;
};
using Keys = std::map<std::string, Key, std::less<>>;

GpsSettings& gps(Scenario& s) { return *s.gps; }
GyroSettings& gyro(Scenario& s) { return *s.gyro; }
BeaconSettings& beacons(Scenario& s) { return *s.beacons; }

void limit_beacons(const BeaconSettings& settings, const Words& words) {
    if (settings.fixed.size() + settings.random_count > max_beacons) {
        words.fail("more than " + std::to_string(max_beacons) + " beacons");
    }
}

const std::map<std::string, Keys, std::less<>>& sections() {
    static const std::map<std::string, Keys, std::less<>> table = {
        {"scenario",
         {{"name",
           {[](Scenario& s, Words& w) {
               s.name = std::string(w.whole_text());
               if (s.name.empty() || s.name.size() > 200) w.fail("the name must have 1 to 200 characters");
               for (const char c : s.name) {
                   if (static_cast<unsigned char>(c) < 32 || c == 127) w.fail("the name contains a control character");
               }
           }}},
          {"duration_s", {[](Scenario& s, Words& w) { s.duration_s = w.positive("duration"); }}},
          {"step_s", {[](Scenario& s, Words& w) { s.step_s = w.positive("step"); }}}}},
        {"vehicle",
         {{"start",
           {[](Scenario& s, Words& w) {
               Pose& start = s.vehicle.start;
               start.x = w.any("x");
               start.y = w.any("y");
               start.heading_deg = w.any("heading");
               start.speed = w.any("speed");
           }}},
          {"wheelbase_m", {[](Scenario& s, Words& w) { s.vehicle.wheelbase_m = w.number("wheelbase", 0.1, 100.0); }}},
          {"max_speed", {[](Scenario& s, Words& w) { s.vehicle.max_speed = w.positive("largest speed"); }}},
          {"max_accel", {[](Scenario& s, Words& w) { s.vehicle.max_accel = w.positive("largest acceleration"); }}},
          {"max_steer_deg",
           {[](Scenario& s, Words& w) { s.vehicle.max_steer_deg = w.number("largest steering angle", 1.0, 80.0); }}},
          {"steer_rate_deg_s",
           {[](Scenario& s, Words& w) { s.vehicle.steer_rate_deg_s = w.positive("steering rate"); }}}}},
        {"gps",
         {{"rate_hz", {[](Scenario& s, Words& w) { gps(s).rate_hz = w.rate(); }}},
          {"noise_m", {[](Scenario& s, Words& w) { gps(s).noise_m = w.not_negative("noise"); }}},
          {"fault_probability",
           {[](Scenario& s, Words& w) { gps(s).fault_probability = w.probability("fault probability"); }}},
          {"fault_kind",
           {[](Scenario& s, Words& w) {
               gps(s).fault_kind = static_cast<FaultKind>(w.choice("fault kind", {"jump", "origin", "stuck"}));
           }}},
          {"fault_size_m", {[](Scenario& s, Words& w) { gps(s).fault_size_m = w.not_negative("fault size"); }}},
          {"outage",
           {[](Scenario& s, Words& w) {
                if (gps(s).outages.size() >= max_outages) w.fail("more than " + std::to_string(max_outages) + " outages");
                Circle circle;
                circle.x = w.any("x");
                circle.y = w.any("y");
                circle.radius = w.not_negative("radius");
                gps(s).outages.push_back(circle);
            },
            true}},
          {"outage_kind",
           {[](Scenario& s, Words& w) {
               gps(s).outage_is_silent = w.choice("outage kind", {"silent", "faulty"}) == 0;
           }}}}},
        {"gyro",
         {{"rate_hz", {[](Scenario& s, Words& w) { gyro(s).rate_hz = w.rate(); }}},
          {"noise_deg_s", {[](Scenario& s, Words& w) { gyro(s).noise_deg_s = w.not_negative("noise"); }}},
          {"offset_deg_s", {[](Scenario& s, Words& w) { gyro(s).offset_deg_s = w.any("offset"); }}},
          {"offset_walk_deg_s",
           {[](Scenario& s, Words& w) { gyro(s).offset_walk_deg_s = w.not_negative("offset walk"); }}}}},
        {"beacons",
         {{"rate_hz", {[](Scenario& s, Words& w) { beacons(s).rate_hz = w.rate(); }}},
          {"range_m",
           {[](Scenario& s, Words& w) {
               beacons(s).min_range_m = w.not_negative("smallest range");
               beacons(s).max_range_m = w.not_negative("largest range");
               if (beacons(s).min_range_m > beacons(s).max_range_m) {
                   w.fail("the smallest range is larger than the largest");
               }
           }}},
          {"range_noise_m", {[](Scenario& s, Words& w) { beacons(s).range_noise_m = w.not_negative("range noise"); }}},
          {"bearing_noise_deg",
           {[](Scenario& s, Words& w) { beacons(s).bearing_noise_deg = w.not_negative("bearing noise"); }}},
          {"field_of_view_deg",
           {[](Scenario& s, Words& w) { beacons(s).field_of_view_deg = w.number("field of view", 0.0, 360.0); }}},
          {"miss_probability",
           {[](Scenario& s, Words& w) { beacons(s).miss_probability = w.probability("miss probability"); }}},
          {"false_detections",
           {[](Scenario& s, Words& w) {
               beacons(s).false_detections = w.number("false detections", 0.0, max_false_detections);
           }}},
          {"identity",
           {[](Scenario& s, Words& w) { beacons(s).identity = w.choice("identity", {"no", "yes"}) == 1; }}},
          {"random",
           {[](Scenario& s, Words& w) {
               beacons(s).random_count = w.count("number of beacons", max_beacons);
               beacons(s).random_half_width_m = w.not_negative("half width");
               if (!w.empty()) {
                   beacons(s).random_centre.x = w.any("x of the centre");
                   beacons(s).random_centre.y = w.any("y of the centre");
               }
               limit_beacons(beacons(s), w);
           }}},
          {"at",
           {[](Scenario& s, Words& w) {
                Beacon beacon;
                beacon.x = w.any("x");
                beacon.y = w.any("y");
                beacons(s).fixed.push_back(beacon);
                limit_beacons(beacons(s), w);
            },
            true}}}},
        {"filter",
         {{"gate_probability",
           {[](Scenario& s, Words& w) {
               s.filter.gate_probability = w.probability("gate probability");
               if (s.filter.gate_probability <= 0.0 || s.filter.gate_probability >= 1.0) {
                   w.fail("the gate probability must lie between 0 and 1");
               }
           }}},
          {"speed_noise", {[](Scenario& s, Words& w) { s.filter.speed_noise = w.positive("speed noise"); }}},
          {"turn_noise_deg", {[](Scenario& s, Words& w) { s.filter.turn_noise_deg = w.positive("turn noise"); }}},
          {"free_turn_noise_deg",
           {[](Scenario& s, Words& w) { s.filter.free_turn_noise_deg = w.positive("turn noise without a gyro"); }}},
          {"velocity_noise", {[](Scenario& s, Words& w) { s.filter.velocity_noise = w.positive("velocity noise"); }}},
          {"steady_velocity_noise",
           {[](Scenario& s, Words& w) { s.filter.steady_velocity_noise = w.positive("steady velocity noise"); }}},
          {"offset_sd_deg_s", {[](Scenario& s, Words& w) { s.filter.offset_sd_deg_s = w.positive("offset sd"); }}},
          {"gps_noise_m", {[](Scenario& s, Words& w) { s.filter.gps_noise_m = w.positive("assumed GPS noise"); }}},
          {"gyro_noise_deg_s",
           {[](Scenario& s, Words& w) { s.filter.gyro_noise_deg_s = w.positive("assumed gyro noise"); }}},
          {"range_noise_m",
           {[](Scenario& s, Words& w) { s.filter.range_noise_m = w.positive("assumed range noise"); }}},
          {"bearing_noise_deg",
           {[](Scenario& s, Words& w) { s.filter.bearing_noise_deg = w.positive("assumed bearing noise"); }}},
          {"travel",
           {[](Scenario& s, Words& w) { s.filter.starts_backwards = w.choice("travel", {"forward", "backward"}) == 1; }}},
          {"start_sd",
           {[](Scenario& s, Words& w) {
               FilterSettings::StartDeviation sd;
               sd.position_m = w.positive("position sd");
               sd.heading_deg = w.positive("heading sd");
               sd.speed = w.positive("speed sd");
               s.filter.start_sd = sd;
           }}},
          {"start_pose",
           {[](Scenario& s, Words& w) {
               Pose pose;
               pose.x = w.any("x");
               pose.y = w.any("y");
               pose.heading_deg = w.any("heading");
               pose.speed = w.any("speed");
               s.filter.start_pose = pose;
           }}}}},
        {"course", {}}};
    return table;
}

void read_order(Scenario& scenario, std::string_view line, std::size_t number, const std::string& place) {
    Words words(line, place);
    if (scenario.course.size() >= max_orders) words.fail("more than " + std::to_string(max_orders) + " orders");
    Order order;
    order.line = number;
    const std::string_view kind = words.word("order");
    if (kind == "goto") {
        order.kind = Order::Kind::go_to;
        order.x = words.any("x");
        order.y = words.any("y");
        order.speed = words.any("speed");
    } else if (kind == "hold") {
        order.kind = Order::Kind::hold;
        order.seconds = words.not_negative("seconds");
        order.speed = words.any("speed");
    } else if (kind == "turn") {
        order.kind = Order::Kind::turn;
        order.heading_deg = words.any("heading");
        order.speed = words.any("speed");
    } else if (kind == "stop") {
        order.kind = Order::Kind::stop;
        order.seconds = words.not_negative("seconds");
    } else {
        words.fail("unknown order " + quoted(kind) + ", expected goto, hold, turn or stop");
    }
    words.end();
    const bool must_move = order.kind == Order::Kind::go_to || order.kind == Order::Kind::turn;
    if (must_move && order.speed == 0.0) words.fail("this order needs a speed other than 0");
    scenario.course.push_back(order);
}

}  // namespace

long long Scenario::steps() const { return std::llround(duration_s / step_s); }

void check_scenario(const Scenario& s, const std::string& source) {
    const auto fail = [&](const std::string& reason) { throw ScenarioError(source + ": " + reason); };
    const double steps = s.duration_s / s.step_s;
    if (!(s.duration_s > 0.0) || !(s.step_s > 0.0)) fail("duration and step must be greater than 0");
    if (steps > max_steps) fail("the run has more than " + plain(max_steps) + " steps");
    if (steps < 0.5) fail("the run is shorter than one step");
    double per_second = 0.0;
    if (s.gps) per_second += s.gps->rate_hz;
    if (s.gyro) per_second += s.gyro->rate_hz;
    if (s.beacons) {
        const double beacons = static_cast<double>(s.beacons->fixed.size() + s.beacons->random_count);
        per_second += s.beacons->rate_hz * (beacons + s.beacons->false_detections);
    }
    if (per_second * s.step_s > max_measurements_per_step) {
        fail("more than " + plain(max_measurements_per_step) + " measurements in one step; use a shorter step");
    }
    if (std::abs(s.vehicle.start.speed) > s.vehicle.max_speed) fail("the start speed is above max_speed");
    for (const Order& order : s.course) {
        if (std::abs(order.speed) > s.vehicle.max_speed) {
            throw ScenarioError(source + ":" + std::to_string(order.line) + ": the speed is above max_speed (" +
                                plain(s.vehicle.max_speed) + ")");
        }
    }
    if (s.filter.start_pose && !s.filter.start_sd) fail("start_pose in [filter] needs start_sd");
}

Scenario parse_scenario(std::string_view text, const std::string& source) {
    if (text.size() > max_file_bytes) {
        throw ScenarioError(source + ": the file is larger than " + std::to_string(max_file_bytes) + " bytes");
    }
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);  // byte order mark

    Scenario scenario;
    std::string section;
    const Keys* keys = nullptr;
    std::set<std::string> seen;
    for (std::size_t number = 1; !text.empty(); ++number) {
        const std::size_t length = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, length);
        text.remove_prefix(std::min(length + 1, text.size()));
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        line = trimmed(line.substr(0, line.find('#')));
        if (line.empty()) continue;

        const std::string place = source + ":" + std::to_string(number);
        const Words whole(line, place);
        if (line.front() == '[') {
            if (line.back() != ']') whole.fail("the section name does not end with ']'");
            section = std::string(trimmed(line.substr(1, line.size() - 2)));
            const auto found = sections().find(section);
            if (found == sections().end()) whole.fail("unknown section " + quoted(section));
            keys = &found->second;
            if (section == "gps" && !scenario.gps) scenario.gps.emplace();
            if (section == "gyro" && !scenario.gyro) scenario.gyro.emplace();
            if (section == "beacons" && !scenario.beacons) scenario.beacons.emplace();
            continue;
        }
        if (keys == nullptr) whole.fail("expected a section such as [scenario] first");
        if (section == "course") {
            read_order(scenario, line, number, place);
            continue;
        }
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos) whole.fail("expected 'key = value'");
        const std::string_view key = trimmed(line.substr(0, equals));
        const auto found = keys->find(key);
        if (found == keys->end()) whole.fail("unknown key " + quoted(key) + " in [" + section + "]");
        if (!seen.insert(section + "." + found->first).second && !found->second.repeatable) {
            whole.fail("the key '" + found->first + "' is given twice");
        }
        Words words(line.substr(equals + 1), place);
        found->second.read(scenario, words);
        words.end();
    }
    check_scenario(scenario, source);
    return scenario;
}

}  // namespace kfs
