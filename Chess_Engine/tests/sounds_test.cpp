#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include <gtest/gtest.h>

#include "sounds.hpp"

using namespace Chess;

struct Expected {
   SoundEffect effect;
   double seconds;
};

static const std::vector<Expected> effects {
   { MoveSound, 0.16 }, { CaptureSound, 0.22 }, { CastleSound, 0.32 },
   { CheckSound, 0.45 }, { StartSound, 0.8 }, { EndSound, 1.3 },
};

static int loudest(const std::vector<int16_t>& samples, size_t first, size_t last) {
   int res = 0;
   for (size_t i = first; i < last; ++i) res = std::max(res, std::abs(int(samples[i])));
   return res;
}

TEST(Sounds, Length) {
   ASSERT_EQ(effects.size(), size_t(SoundEffectNum));
   for (const auto& [effect, seconds]: effects) {
      EXPECT_NEAR(double(make_sound(effect).size()) / sound_rate, seconds, 0.001) << effect;
   }
   EXPECT_TRUE(make_sound(SoundEffectNum).empty());
}

TEST(Sounds, ModerateVolume) {
   for (const auto& [effect, seconds]: effects) {
      const std::vector<int16_t> samples = make_sound(effect);
      const int peak = loudest(samples, 0, samples.size());
      EXPECT_GT(peak, 0.3 * INT16_MAX) << effect;
      EXPECT_LT(peak, 0.6 * INT16_MAX) << effect;
      // The loudest value is only touched: a clipped wave stays there
      EXPECT_LE(std::count_if(samples.begin(), samples.end(), [&](int s) { return std::abs(s) == peak; }), 2) << effect;
   }
}

TEST(Sounds, StartsAndEndsWithSilence) {
   for (const auto& [effect, seconds]: effects) {
      const std::vector<int16_t> samples = make_sound(effect);
      const size_t size = samples.size(), millisecond = sound_rate / 1000;
      const int peak = loudest(samples, 0, size);
      EXPECT_EQ(samples.front(), 0) << effect;
      EXPECT_LT(loudest(samples, 0, millisecond / 10), peak / 100) << effect;
      EXPECT_LT(loudest(samples, size - 2 * millisecond, size), peak / 100) << effect;
      EXPECT_LE(std::abs(int(samples.back())), 1) << effect;
   }
}

// A jump from a sample to the next one is heard as a click
TEST(Sounds, NoClicks) {
   for (const auto& [effect, seconds]: effects) {
      const std::vector<int16_t> samples = make_sound(effect);
      double sum = 0;
      for (size_t i = 1; i < samples.size(); ++i) {
         ASSERT_LT(std::abs(samples[i] - samples[i - 1]), 0.15 * INT16_MAX) << effect << " at " << i;
         sum += samples[i];
      }
      // The wave goes as much above zero as below
      EXPECT_LT(std::abs(sum / double(samples.size())), 0.002 * INT16_MAX) << effect;
   }
}

TEST(Sounds, AlwaysTheSameAndAllDifferent) {
   for (const auto& [effect, seconds]: effects) {
      const std::vector<int16_t> samples = make_sound(effect);
      for (const auto& other: effects) {
         EXPECT_EQ(samples == make_sound(other.effect), effect == other.effect) << effect << " and " << other.effect;
      }
   }
}
