#include "common/text.hpp"
#include "structural/adapter.hpp"
#include "structural/lessons.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace {

using namespace patterns::adapter;
using support::contains;
using support::message_of;

// That there is an old sensor inside is nobody's business.
static_assert(!std::is_convertible_v<SensorThermometer*, OldSensor*>);

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "adapter"});
    return support::run({patterns::structural_lessons()}, arguments);
}

/// The display of both adapters; they must agree.
std::string shown(int reading) {
    SensorThermometer one;
    one.receive(reading);
    const auto sensor = std::make_shared<OldSensor>();
    sensor->receive(reading);
    const ThermometerFor two(sensor);
    EXPECT_EQ(display(one), display(two)) << reading;
    return display(one);
}

TEST(AdapterTest, KnownTemperatures) {
    EXPECT_EQ(shown(698), "21.0 C");
    EXPECT_EQ(shown(-400), "-40.0 C");  // the same number in both units
    EXPECT_EQ(shown(320), "0.0 C");
    EXPECT_EQ(shown(2120), "100.0 C");
    EXPECT_EQ(shown(986), "37.0 C");
    EXPECT_EQ(shown(0), "-17.8 C");
}

TEST(AdapterTest, TheNumberForBrokenIsNoTemperature) {
    EXPECT_EQ(shown(OldSensor::broken), "no value");
    EXPECT_FALSE(SensorThermometer().celsius());  // nothing has been received yet
    EXPECT_FALSE(ThermometerFor(std::make_shared<OldSensor>()).celsius());
}

TEST(AdapterTest, RoundingToOnePlace) {
    EXPECT_EQ(shown(319), "-0.1 C");
    EXPECT_EQ(shown(321), "0.1 C");
    // Compared with whole numbers only: tenths of a degree Celsius are (reading - 320) * 5 / 9, never a half.
    for (int reading = -4596; reading <= 5000; ++reading) {
        const int ninths = (reading - 320) * 5;
        const int tenths = (std::abs(ninths) + 4) / 9;
        const std::string sign = ninths < 0 && tenths > 0 ? "-" : "";
        ASSERT_EQ(shown(reading), sign + std::to_string(tenths / 10) + '.' + std::to_string(tenths % 10) + " C")
            << reading;
    }
}

TEST(AdapterTest, NothingIsColderThanAbsoluteZero) {
    EXPECT_EQ(shown(-4596), "-273.1 C");
    for (const int reading : {-4597, -9998, -10000, std::numeric_limits<int>::min()}) {
        SensorThermometer thermometer;
        thermometer.receive(reading);
        EXPECT_THROW(thermometer.celsius(), std::domain_error) << reading;
    }
    EXPECT_NO_THROW(shown(std::numeric_limits<int>::max()));
}

TEST(AdapterTest, TheContainedSensorCanChange) {
    const auto cellar = std::make_shared<OldSensor>();
    const auto roof = std::make_shared<OldSensor>();
    ThermometerFor thermometer(cellar);
    EXPECT_EQ(display(thermometer), "no value");
    cellar->receive(500);
    EXPECT_EQ(display(thermometer), "10.0 C");
    cellar->receive(590);
    EXPECT_EQ(display(thermometer), "15.0 C");
    roof->receive(140);
    thermometer.connect(roof);
    EXPECT_EQ(display(thermometer), "-10.0 C");
    cellar->receive(320);
    EXPECT_EQ(display(thermometer), "-10.0 C");
    EXPECT_THROW(thermometer.connect(nullptr), std::invalid_argument);
    EXPECT_EQ(display(thermometer), "-10.0 C");
    EXPECT_THROW(ThermometerFor(nullptr), std::invalid_argument);
}

TEST(AdapterTest, Options) {
    EXPECT_EQ(run({"--readings", "698,-400,-9999"}).out,
              "reading  by inheritance  by a contained object\n"
              "698      21.0 C          21.0 C\n"
              "-400     -40.0 C         -40.0 C\n"
              "-9999    no value        no value\n"
              "connected to another sensor: 37.0 C\n");
    const auto cold = run({"--readings", "698,-4597"});
    EXPECT_EQ(cold.status, 1);
    EXPECT_EQ(cold.out, "");
    EXPECT_TRUE(contains(cold.err, "the reading -4597 is below absolute zero"));
    for (const char* wrong : {"", "698,", "x", "69.8", "1000001", "698;-400"}) {
        const auto result = run({"--readings", wrong});
        EXPECT_EQ(result.status, 2) << wrong;
        EXPECT_TRUE(contains(result.err, "option --readings")) << result.err;
    }
}

}  // namespace
