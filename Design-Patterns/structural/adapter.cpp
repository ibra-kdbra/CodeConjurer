#include "adapter.hpp"

#include "common/text.hpp"
#include "common/trace.hpp"

#include <ostream>
#include <stdexcept>

namespace patterns::adapter {

namespace {

/// The translation, which both adapters need: other units, and an empty value instead of a special number.
std::optional<double> translated(int reading) {
    if (reading == OldSensor::broken) return std::nullopt;
    constexpr int coldest = -4596;  // absolute zero is -459.67 degrees Fahrenheit
    if (reading < coldest) {
        throw std::domain_error("the reading " + std::to_string(reading) + " is below absolute zero");
    }
    trace::say("the adapter translates ", reading, " tenths of a degree Fahrenheit");
    return (reading - 320) / 18.0;
}

}  // namespace

std::optional<double> SensorThermometer::celsius() const { return translated(read()); }

void ThermometerFor::connect(std::shared_ptr<const OldSensor> sensor) {
    if (sensor == nullptr) throw std::invalid_argument("there is no sensor to connect");
    sensor_ = std::move(sensor);
}

std::optional<double> ThermometerFor::celsius() const { return translated(sensor_->read()); }

std::string display(const Thermometer& thermometer) {
    const std::optional<double> temperature = thermometer.celsius();
    return temperature ? text::one_decimal(*temperature) + " C" : "no value";
}

std::vector<Option> options() {
    return {
        Option::text("readings", "LIST", "what the sensor sends: tenths of a degree Fahrenheit, -9999 if it is broken")
            .with_default("698,-400,-9999")};
}

void run(const Options& options, Console& console) {
    std::vector<int> readings;
    for (const std::string& part : text::split(options.text("readings"), ',')) {
        readings.push_back(static_cast<int>(checked_number("readings", part, {-1'000'000, 1'000'000})));
    }

    SensorThermometer by_inheritance;
    const auto sensor = std::make_shared<OldSensor>();
    ThermometerFor by_object(sensor);
    std::string lines;
    const auto add_line = [&lines](const std::string& a, const std::string& b, const std::string& c) {
        lines += text::padded(a, 9) + text::padded(b, 16) + c + '\n';
    };
    add_line("reading", "by inheritance", "by a contained object");
    for (const int reading : readings) {
        by_inheritance.receive(reading);
        sensor->receive(reading);
        add_line(std::to_string(reading), display(by_inheritance), display(by_object));
    }

    const auto other = std::make_shared<OldSensor>();
    other->receive(986);
    by_object.connect(other);
    lines += "connected to another sensor: " + display(by_object) + '\n';
    console.out << lines;
}

}  // namespace patterns::adapter
