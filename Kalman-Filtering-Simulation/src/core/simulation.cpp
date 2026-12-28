#include "kfs/simulation.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "driver.hpp"
#include "kfs/angle.hpp"
#include "sensors.hpp"

namespace kfs {
namespace {

// The vehicle moves and steers in smaller steps than the simulation reports, so its path hardly depends on the step.
constexpr double longest_move = 0.02;  // s

}  // namespace

FilterConfig filter_config(const Scenario& s, const RunOptions& options) {
    FilterConfig c;
    const GpsSettings gps = s.gps.value_or(GpsSettings{});
    const BeaconSettings scanner = s.beacons.value_or(BeaconSettings{});
    c.gps_noise = s.filter.gps_noise_m.value_or(gps.noise_m);
    c.range_noise = s.filter.range_noise_m.value_or(scanner.range_noise_m);
    c.bearing_noise = to_radians(s.filter.bearing_noise_deg.value_or(scanner.bearing_noise_deg));
    if (s.gyro) {
        c.gyro_rate = s.gyro->rate_hz;
        c.gyro_noise = to_radians(s.filter.gyro_noise_deg_s.value_or(s.gyro->noise_deg_s));
        c.offset_walk = to_radians(s.gyro->offset_walk_deg_s);
    }
    c.offset_sd = to_radians(s.filter.offset_sd_deg_s);
    c.speed_noise = s.filter.speed_noise;
    c.turn_noise = to_radians(s.filter.turn_noise_deg);
    c.free_turn_noise = to_radians(s.filter.free_turn_noise_deg);
    c.velocity_noise = s.filter.velocity_noise;
    c.steady_velocity_noise = s.filter.steady_velocity_noise;
    c.max_speed = s.vehicle.max_speed;
    c.gate_probability = s.filter.gate_probability;
    c.gate = options.gate;
    c.scan_range = scanner.max_range_m;
    c.scan_has_identity = scanner.identity;
    c.starts_backwards = s.filter.starts_backwards;
    if (s.filter.start_sd) {
        FilterConfig::Start start;
        start.position_sd = s.filter.start_sd->position_m;
        start.heading_sd = to_radians(s.filter.start_sd->heading_deg);
        start.speed_sd = s.filter.start_sd->speed;
        const Pose pose = s.filter.start_pose.value_or(s.vehicle.start);
        start.position = {pose.x, pose.y};
        start.heading = to_radians(pose.heading_deg);
        start.speed = pose.speed;
        if (!s.filter.start_pose) {
            Random random(options.seed, Stream::start_error);
            start.position.x() += start.position_sd * random.normal();
            start.position.y() += start.position_sd * random.normal();
            start.heading += start.heading_sd * random.normal();
            start.speed += start.speed_sd * random.normal();
        }
        start.heading = wrap_angle(start.heading);
        c.start = start;
    }
    return c;
}

struct Simulation::State {
    State(const Scenario& s, const RunOptions& o)
        : scenario(s), options(o), driver(s), sensors(s, o.seed), steps(s.steps()) {
        moves_per_step = std::max(1LL, std::llround(std::ceil(s.step_s / longest_move - 1e-9)));
        FilterConfig config = filter_config(s, o);
        for (const Beacon& beacon : sensors.beacons()) config.beacons.emplace_back(beacon.x, beacon.y);
        filter = make_filter(o.filter, config);
        VehicleState& truth = record.truth;
        truth.x = s.vehicle.start.x;
        truth.y = s.vehicle.start.y;
        truth.heading = wrap_angle(to_radians(s.vehicle.start.heading_deg));
        truth.speed = s.vehicle.start.speed;
        record.gyro_offset = sensors.gyro_offset();
        record.estimate = filter->estimate();
    }

    /// From the number of the move, not by adding up, so it stays exact.
    double time_of(long long step, long long move) const {
        return static_cast<double>(step * moves_per_step + move) * scenario.step_s / static_cast<double>(moves_per_step);
    }

    Truth truth_for_filter() const {
        const VehicleState& t = record.truth;
        return {t.x, t.y, t.heading, t.speed, sensors.gyro_offset()};
    }

    void deliver(double time, const Sample& sample);

    Scenario scenario;
    RunOptions options;
    Driver driver;
    Sensors sensors;
    std::unique_ptr<Filter> filter;
    long long steps = 0;
    long long steps_done = 0;
    long long moves_per_step = 1;
    StepRecord record;
    std::vector<MeasurementRecord> measurements;
    Statistics statistics;
    std::vector<std::string> warnings;
};

void Simulation::State::deliver(double time, const Sample& sample) {
    MeasurementRecord m;
    m.time = time;
    if (const auto* gyro = std::get_if<GyroSample>(&sample)) {
        m.sensor = Sensor::gyro;
        m.first = gyro->rate;
        m.judgement = filter->gyro(time, gyro->rate);
        statistics.gyro.add(m.judgement, false);
        measurements.push_back(m);
    } else if (const auto* fix = std::get_if<GpsSample>(&sample)) {
        m.sensor = Sensor::gps;
        m.first = fix->x;
        m.second = fix->y;
        m.faulty = fix->faulty;
        m.judgement = filter->gps(time, {fix->x, fix->y});
        statistics.gps.add(m.judgement, m.faulty);
        measurements.push_back(m);
    } else if (const auto* scan = std::get_if<ScanSample>(&sample)) {
        const std::vector<Judgement> judgements = filter->scan(time, scan->detections);
        m.sensor = Sensor::scanner;
        for (std::size_t i = 0; i < judgements.size(); ++i) {
            m.first = scan->detections[i].range;
            m.second = scan->detections[i].bearing;
            m.true_beacon = scan->true_beacons[i];
            m.faulty = m.true_beacon == 0;
            m.judgement = judgements[i];
            statistics.scanner.add(m.judgement, m.faulty);
            if (m.judgement.verdict == Verdict::used && m.judgement.beacon != m.true_beacon) ++statistics.wrong_beacons;
            measurements.push_back(m);
        }
    }
}

Simulation::Simulation(const Scenario& scenario, const RunOptions& options)
    : state_(std::make_unique<State>(scenario, options)) {
    if (options.filter == FilterKind::linear && (scenario.gyro || scenario.beacons)) {
        const char* what = !scenario.beacons ? "the gyro" : !scenario.gyro ? "the beacons" : "the gyro and the beacons";
        state_->warnings.push_back(std::string("the linear filter uses GPS only and ignores ") + what);
    }
    if (!scenario.gps && (options.filter == FilterKind::linear || !scenario.beacons) && !scenario.filter.start_sd) {
        state_->warnings.push_back("without GPS, beacons or a known start this filter will never have an estimate");
    }
}

Simulation::~Simulation() = default;
Simulation::Simulation(Simulation&&) noexcept = default;
Simulation& Simulation::operator=(Simulation&&) noexcept = default;

bool Simulation::finished() const { return state_->steps_done >= state_->steps; }

void Simulation::step() {
    State& s = *state_;
    if (finished()) return;
    s.measurements.clear();
    // A sample at the end of a step belongs to it even if rounding puts its time a hair later.
    const double tolerance = 1e-9 * s.scenario.step_s;
    for (long long move = 0; move < s.moves_per_step; ++move) {
        const double begin = s.time_of(s.steps_done, move);
        const double end = s.time_of(s.steps_done, move + 1);
        VehicleState before = s.record.truth;
        const double acceleration = s.driver.steer(before, end - begin);
        if (const std::optional<std::size_t> order = s.driver.given_up()) {
            s.warnings.push_back("order " + std::to_string(*order + 1) + " of the course (line " +
                                 std::to_string(s.scenario.course[*order].line) +
                                 ") cannot be reached, the vehicle drives in circles around it; going on with the next");
        }
        const auto truth_at = [&](double time) {
            const double seconds = std::clamp(time - begin, 0.0, end - begin);
            return moved(before, s.scenario.vehicle.wheelbase_m, acceleration, seconds);
        };
        while (s.sensors.next_time() <= end + tolerance) {
            const double time = s.sensors.next_time();
            if (const std::optional<Sample> sample = s.sensors.take(truth_at(time))) s.deliver(time, *sample);
        }
        s.record.truth = truth_at(end);
    }
    ++s.steps_done;
    s.record.time = s.time_of(s.steps_done, 0);
    s.filter->advance(s.record.time);
    s.record.gyro_offset = s.sensors.gyro_offset();
    s.record.estimate = s.filter->estimate();
    s.record.nees.reset();
    ++s.statistics.steps;
    s.statistics.restarts = s.filter->restarts();
    if (!s.record.estimate) return;
    s.record.nees = s.filter->nees(s.truth_for_filter());
    s.statistics.worst_conditioning = std::min(s.statistics.worst_conditioning, s.filter->conditioning());
    if (!s.statistics.first_estimate_time) s.statistics.first_estimate_time = s.record.time;
    if (s.record.time >= s.options.statistics_from) {
        s.statistics.add(*s.record.estimate, s.truth_for_filter(), *s.record.nees);
    }
}

const StepRecord& Simulation::now() const { return state_->record; }
const std::vector<MeasurementRecord>& Simulation::measurements() const { return state_->measurements; }
const Statistics& Simulation::statistics() const { return state_->statistics; }
const std::vector<std::string>& Simulation::warnings() const { return state_->warnings; }
const Scenario& Simulation::scenario() const { return state_->scenario; }
const RunOptions& Simulation::options() const { return state_->options; }
const std::vector<Beacon>& Simulation::beacons() const { return state_->sensors.beacons(); }
int Simulation::components() const { return state_->filter->components(); }
long long Simulation::steps_done() const { return state_->steps_done; }

void Simulation::displace(double dx, double dy) {
    state_->record.truth.x += dx;
    state_->record.truth.y += dy;
}

}  // namespace kfs
