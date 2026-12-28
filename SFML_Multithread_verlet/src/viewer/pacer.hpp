#pragma once

#include <algorithm>

namespace verlet::viewer {

/// Decides how many simulated frames belong to a picture, so that simulated time follows the clock however often the
/// screen is drawn. What a slow machine cannot do in time is given up instead of being saved for later.
///
/// Call frames_due() once per picture and then carried_out() with the number of frames that were really computed.
class Pacer {
public:
    /// At most `most` frames are due per picture at normal speed, and in proportion more at a higher speed.
    explicit Pacer(double frame_seconds, int most = 4) : frame_seconds_(frame_seconds), most_(most) {}

    /// `elapsed` is the real time since the last call; `speed` is 1 for real time.
    int frames_due(double elapsed, double speed) {
        const double intended = std::max(elapsed, 0.0) * speed;
        const double kept = std::min(owed_ + intended, most_ * std::max(speed, 1.0) * frame_seconds_);
        due_ = static_cast<int>(kept / frame_seconds_ + 1e-9);
        window_intended_ += intended;
        window_lost_ += owed_ + intended - kept;
        window_length_ = speed;  // about one second of real time
        owed_ = std::max(0.0, kept - due_ * frame_seconds_);
        return due_;
    }

    void carried_out(int frames) {
        window_lost_ += (due_ - frames) * frame_seconds_;
        if (window_intended_ < window_length_) return;
        achieved_ = 1.0 - window_lost_ / window_intended_;
        window_intended_ = window_lost_ = 0.0;
    }

    /// The part of the intended time that was not given up in the last second: 1 means on time.
    double achieved() const { return achieved_; }
    bool behind() const { return achieved_ < 0.95; }

    void reset() {
        owed_ = window_intended_ = window_lost_ = 0.0;
        due_ = 0;
        achieved_ = 1.0;
    }

private:
    double frame_seconds_;
    int most_;
    int due_ = 0;
    double owed_ = 0.0;
    double window_intended_ = 0.0;
    double window_lost_ = 0.0;
    double window_length_ = 1.0;
    double achieved_ = 1.0;
};

}  // namespace verlet::viewer
