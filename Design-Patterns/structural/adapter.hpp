#pragma once

#include "common/lesson.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

/// Adapter: a new display shows degrees Celsius, but the old sensor speaks another language.
namespace patterns::adapter {

/// Role: target. What the display expects.
class Thermometer {
public:
    virtual ~Thermometer() = default;
    /// Nothing if there is no temperature. Throws std::domain_error for one below absolute zero, which cannot be real.
    virtual std::optional<double> celsius() const = 0;
};

/// Role: adaptee. Has worked for years and is used in other places as well, so it stays as it is.
class OldSensor {
public:
    static constexpr int broken = -9999;

    void receive(int reading) { reading_ = reading; }  ///< what comes through the wire
    int read() const { return reading_; }              ///< tenths of a degree Fahrenheit, or `broken`

private:
    int reading_ = broken;
};

/// Role: adapter, by inheritance (class adapter). Is a thermometer and, unseen from outside, an old sensor.
/// One object less, but it is bound to this class and cannot be used for a sensor that exists already.
class SensorThermometer : public Thermometer, private OldSensor {
public:
    using OldSensor::receive;  // what should stay usable has to be named
    std::optional<double> celsius() const override;
};

/// Role: adapter, by a contained object (object adapter). Asks a sensor that exists already, each time anew, so it
/// follows all changes. Any class derived from OldSensor will do.
class ThermometerFor : public Thermometer {
public:
    explicit ThermometerFor(std::shared_ptr<const OldSensor> sensor) { connect(std::move(sensor)); }
    void connect(std::shared_ptr<const OldSensor> sensor);  ///< throws std::invalid_argument for null
    std::optional<double> celsius() const override;

private:
    std::shared_ptr<const OldSensor> sensor_;
};

/// Role: client. Knows thermometers only: "21.0 C" or "no value".
std::string display(const Thermometer& thermometer);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::adapter
