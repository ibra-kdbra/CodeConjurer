#include "sounds.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>

namespace Chess
{

namespace {

constexpr double pi = 3.14159265358979;

class Mixer {
public:
   explicit Mixer(double seconds) : samples_(size_t(std::lround(seconds * sound_rate))) {}

   // A sine that fades away: `decay` is the time to go down to about a third
   void tone(double start, double frequency, double decay, double volume) {
      add(start, decay, volume, [=](double t) { return std::sin(2 * pi * frequency * t); });
   }

   // Something made of wood is put on the board. The overtones are those of a
   // wooden bar, the noise is the contact between the surfaces.
   void knock(double start, double pitch, double volume) {
      tone(start, pitch, 0.030, volume);
      tone(start, pitch * 2.76, 0.014, volume * 0.5);
      tone(start, pitch * 5.40, 0.006, volume * 0.25);
      std::minstd_rand random; // Always the same noise
      double noise = 0;
      add(start, 0.004, volume * 1.2, [&](double) {
         // The mean with the previous values takes away the harshest part
         const double white = 2.0 * (random() - random.min()) / (random.max() - random.min()) - 1;
         return noise += 0.3 * (white - noise);
      });
   }

   // A note, like the one of a small marimba
   void note(double start, double frequency, double decay, double volume) {
      tone(start, frequency, decay, volume);
      tone(start, frequency * 2, decay * 0.5, volume * 0.2);
      tone(start, frequency * 4, decay * 0.2, volume * 0.15);
   }

   // The loudest sample will have this value, from 0 to 1
   std::vector<int16_t> finish(double peak) {
      const size_t fade = std::min(samples_.size(), size_t(sound_rate / 50));
      for (size_t i = 0; i < fade; ++i) samples_[samples_.size() - 1 - i] *= ramp(double(i) / fade);

      double loudest = 1e-9;
      for (const double s: samples_) loudest = std::max(loudest, std::abs(s));
      std::vector<int16_t> res;
      res.reserve(samples_.size());
      for (const double s: samples_) res.push_back(int16_t(std::lround(s / loudest * peak * 32767)));
      return res;
   }

private:
   // From 0 to 1 without corners, which would be heard as a click
   static double ramp(double t) { return t >= 1 ? 1 : 0.5 - 0.5 * std::cos(pi * t); }

   template<class F>
   void add(double start, double decay, double volume, F&& wave) {
      constexpr double attack = 0.0015;
      const size_t first = size_t(std::lround(start * sound_rate));
      for (size_t i = first; i < samples_.size(); ++i) {
         const double t = double(i - first) / sound_rate;
         samples_[i] += volume * ramp(t / attack) * std::exp(-t / decay) * wave(t);
      }
   }

   std::vector<double> samples_;
};

} // namespace

std::vector<int16_t> make_sound(SoundEffect effect) {
   constexpr double C4 = 261.63, G4 = 392.00, C5 = 523.25, E5 = 659.26, G5 = 783.99, C6 = 1046.50;
   switch (effect) {
      case MoveSound: {
         Mixer m{ 0.16 };
         m.knock(0, 310, 1);
         return m.finish(0.45);
      }
      // The two pieces touch before the second one is put down
      case CaptureSound: {
         Mixer m{ 0.22 };
         m.knock(0, 520, 0.7);
         m.knock(0.055, 260, 1);
         return m.finish(0.55);
      }
      // The king, then the rook
      case CastleSound: {
         Mixer m{ 0.32 };
         m.knock(0, 310, 1);
         m.knock(0.14, 270, 0.9);
         return m.finish(0.45);
      }
      case CheckSound: {
         Mixer m{ 0.45 };
         m.note(0, G5, 0.08, 0.9);
         m.note(0.09, C6, 0.11, 1);
         return m.finish(0.4);
      }
      case StartSound: {
         Mixer m{ 0.8 };
         m.note(0, G4, 0.14, 0.9);
         m.note(0.12, C5, 0.14, 0.9);
         m.note(0.24, E5, 0.18, 1);
         return m.finish(0.4);
      }
      case EndSound: {
         Mixer m{ 1.3 };
         m.note(0, E5, 0.18, 0.8);
         m.note(0.16, C5, 0.18, 0.8);
         m.note(0.32, G4, 0.28, 0.8);
         m.note(0.32, C4, 0.32, 1);
         return m.finish(0.45);
      }
      case SoundEffectNum: break;
   }
   return {};
}

} // namespace Chess
