// The clouds of the scene and what the settings do to the picture.
#include <cstdio>

#include "common.hpp"
#include "presets.hpp"

using namespace nimbus;
using namespace nimbus::test;

namespace {

double mean(const std::vector<Vec3>& pixels) {
    double sum = 0;
    for (const Vec3& p : pixels) sum += p.x + p.y + p.z;
    return sum / (3.0 * static_cast<double>(pixels.size()));
}

TEST(Clouds, DensityEndsSoftlyAtTheFacesAndFollowsTheWeights) {
    Workshop workshop(2, 64);
    Settings s = small();
    s.set(Id::Coverage, 1);
    s.set(Id::Roundness, 0);
    Scene scene = workshop.scene(s);
    const Box& box = scene.volume;
    const Vec3 middle = (box.low + box.high) * 0.5;
    double most = 0;
    for (int i = 0; i < 200; ++i) {
        const Vec3 place{mix(box.low.x, box.high.x, fraction(i * 0.618)), middle.y, mix(box.low.z, box.high.z, fraction(i * 0.3819))};
        const double here = cloudAt(scene, place);
        EXPECT_GE(here, 0);
        most = std::max(most, here);
        for (int axis = 0; axis < 3; ++axis) {
            Vec3 face = place;
            face[axis] = box.low[axis];
            EXPECT_EQ(cloudAt(scene, face), 0);
            face[axis] = box.high[axis];
            EXPECT_EQ(cloudAt(scene, face), 0);
        }
    }
    EXPECT_GT(most, 1);

    s = small();
    const double with = covered(workshop.scene(s), 48, 27);
    for (const Id id : {Id::DetailRWeight, Id::DetailGWeight, Id::DetailBWeight, Id::DetailAWeight}) s.set(id, 0);
    EXPECT_GE(covered(workshop.scene(s), 48, 27), with * 0.9);
    for (const Id id : {Id::ShapeRWeight, Id::ShapeGWeight, Id::ShapeBWeight, Id::ShapeAWeight}) s.set(id, 0);
    EXPECT_EQ(covered(workshop.scene(s), 48, 27), 0);
}

TEST(Clouds, CoveredPartGrowsWithTheCoverage) {
    Workshop workshop(2, 64);
    Settings s = small();
    double before = -1;
    double last = 0;
    for (int i = 0; i <= 10; ++i) {
        s.set(Id::Coverage, i / 10.0);
        last = covered(workshop.scene(s), 64, 36);
        if (i == 0) {
            EXPECT_EQ(last, 0);
        }
        EXPECT_GE(last, before - 0.003) << i;
        before = last;
    }
    EXPECT_GT(last, 0.2);
}

TEST(Clouds, EveryPresetShowsCloudsAndSomethingElse) {
    ASSERT_GE(builtInPresets().size(), 6u);
    EXPECT_EQ(builtInPresets()[0].settings, Settings());
    Workshop workshop(4, 128);
    for (const Preset& p : builtInPresets()) {
        Settings s = p.settings;
        s.set(Id::ShapeSize, 64);
        s.set(Id::DetailSize, 32);
        const double part = covered(workshop.scene(s), 64, 36);
        EXPECT_GT(part, 0.02) << p.name;
        EXPECT_LT(part, 0.99) << p.name;
    }
}

TEST(Clouds, MoveWithTheWindOnly) {
    Workshop workshop(4, 64);
    Settings s = small();
    s.set(Id::WindSpeed, 0.1);
    const auto first = draw(workshop, s);
    s.set(Id::Time, 5);
    EXPECT_NE(draw(workshop, s), first);
    s.set(Id::WindSpeed, 0);
    s.set(Id::WindDetailSpeed, 0);
    const auto still = draw(workshop, s);
    s.set(Id::Time, 50);
    EXPECT_EQ(draw(workshop, s), still);
}

TEST(Clouds, StepNumberDoesNotChangeTheBrightness) {
    Workshop workshop(4, 64);
    Settings s;
    s.set(Id::ShapeSize, 64);
    s.set(Id::DetailSize, 32);
    s.set(Id::Steps, 64);
    const double coarse = mean(draw(workshop, s, 64, 36));
    s.set(Id::Steps, 256);
    EXPECT_NEAR(mean(draw(workshop, s, 64, 36)) / coarse, 1, 0.02);
}

TEST(Clouds, ThickCloudHidesTheSun) {
    Workshop workshop(2, 64);
    Settings s = small();
    s.set(Id::Coverage, 1);
    s.set(Id::Density, 10);
    s.set(Id::Roundness, 0);
    s.set(Id::Softness, 0.02);
    s.set(Id::VolumeHeight, 2);
    s.set(Id::VolumeY, 2);
    s.set(Id::CameraPitch, 60);
    s.set(Id::SunElevation, 60);
    s.set(Id::SunAzimuth, 180);
    s.set(Id::SunSize, 10);
    int hidden = 0;
    const Scene scene = workshop.scene(s);
    for (int x = 28; x < 36; ++x) {
        Passage passage;
        const Vec3 light = lightOf(scene, x, 18, 64, 36, &passage);
        if (passage.transmittance == 0) {
            ++hidden;
            EXPECT_EQ(light, passage.light);
        }
    }
    EXPECT_GT(hidden, 3);
}

TEST(Picture, GammaChangesOnlyTheLastStep) {
    Workshop workshop(2, 64);
    Settings s = small();
    const auto first = draw(workshop, s);
    const Vec3 a = developed(workshop.scene(s), all(0.3));
    s.set(Id::Gamma, 3);
    EXPECT_EQ(draw(workshop, s), first);
    EXPECT_GT(developed(workshop.scene(s), all(0.3)).x, a.x);
}

TEST(Settings_, RandomSetsGiveFiniteLightThatIsNotNegative) {
    std::mt19937 random(7);
    Workshop workshop(4, 16);
    for (int i = 0; i < 300; ++i) {
        Settings s = randomSettings(random);
        // The most expensive numbers of samples only now and then, to keep the test short.
        if (i % 25 != 0) {
            s.set(Id::Steps, std::min(s.whole(Id::Steps), 96));
            s.set(Id::LightSteps, std::min(s.whole(Id::LightSteps), 8));
        }
        const Scene scene = workshop.scene(s);
        for (const Vec3& p : renderRows(scene, 32, 18, 0, 18, 4)) {
            const Vec3 shown = developed(scene, p);
            for (int axis = 0; axis < 3; ++axis) ASSERT_TRUE(std::isfinite(p[axis]) && p[axis] >= 0 && shown[axis] >= 0 && shown[axis] <= 1) << i;
        }
    }
}

// A control without any function would not change a picture in any preset.
TEST(Settings_, EverySettingChangesThePicture) {
    Workshop workshop(4, 64);
    const auto base = [](const Preset& p) {
        Settings s = smaller(p.settings);
        s.set(Id::Time, 7);
        s.set(Id::Steps, 40);
        return s;
    };
    std::vector<std::vector<Vec3>> pictures(builtInPresets().size());
    for (const Setting& setting : allSettings()) {
        bool changes = false;
        for (std::size_t i = 0; i < builtInPresets().size() && !changes; ++i) {
            Settings s = base(builtInPresets()[i]);
            if (pictures[i].empty()) pictures[i] = draw(workshop, s);
            const double old = s[setting.id];
            double next = std::min(setting.largest, old + 0.3 * (setting.largest - setting.smallest));
            if (setting.id == Id::Seed) next = old + 1;
            if (setting.whole) next = std::round(std::min(next, old + 9));
            if (next == old) next = setting.smallest;
            s.set(setting.id, next);
            // Gamma and exposure are the last steps.
            if (setting.id == Id::Gamma || setting.id == Id::Exposure) {
                changes = !(developed(workshop.scene(s), all(0.3)) == developed(workshop.scene(base(builtInPresets()[i])), all(0.3)));
            } else {
                changes = draw(workshop, s) != pictures[i];
            }
        }
        EXPECT_TRUE(changes) << setting.key;
    }
}

}  // namespace
