// Connects the mixer with a sound device. Without a device the game goes on in silence.
#pragma once

#include <SDL.h>

#include <memory>

#include "core/sound.hpp"

namespace marble {

class Speaker {
public:
    // `silent`: never opens a device.
    explicit Speaker(bool silent);
    ~Speaker();
    Speaker(const Speaker&) = delete;
    Speaker& operator=(const Speaker&) = delete;

    Mixer& mixer() { return *mixer_; }
    bool open() const { return device_ != 0; }
    // A device was plugged in or pulled out.
    void handle(const SDL_AudioDeviceEvent& event);

private:
    bool tryOpen();

    std::unique_ptr<Mixer> mixer_;
    SDL_AudioDeviceID device_ = 0;
    bool started_ = false;
};

}  // namespace marble
