#include "window/speaker.hpp"

#include <iostream>

namespace marble {

Speaker::Speaker(bool silent) : mixer_(std::make_unique<Mixer>()) {
    if (silent) {
        return;
    }
    started_ = SDL_InitSubSystem(SDL_INIT_AUDIO) == 0;
    if (!started_ || !tryOpen()) {
        std::cerr << "MarbleMarcher: no sound: " << SDL_GetError() << "\n";
    }
}

Speaker::~Speaker() {
    if (device_ != 0) SDL_CloseAudioDevice(device_);
    if (started_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

bool Speaker::tryOpen() {
    SDL_AudioSpec wanted{};
    wanted.freq = sampleRate;
    wanted.format = AUDIO_F32SYS;
    wanted.channels = 1;
    wanted.samples = 1024;
    wanted.userdata = mixer_.get();
    wanted.callback = [](void* mixer, Uint8* bytes, int count) {
        static_cast<Mixer*>(mixer)->fill(reinterpret_cast<float*>(bytes), count / static_cast<int>(sizeof(float)));
    };
    device_ = SDL_OpenAudioDevice(nullptr, 0, &wanted, nullptr, 0);  // SDL converts for the device
    if (device_ == 0) {
        return false;
    }
    mixer_->deviceStarts();
    SDL_PauseAudioDevice(device_, 0);
    return true;
}

void Speaker::handle(const SDL_AudioDeviceEvent& event) {
    if (!started_ || event.iscapture != 0) {
        return;
    }
    if (event.type == SDL_AUDIODEVICEREMOVED && event.which == device_) {
        SDL_CloseAudioDevice(device_);
        device_ = 0;
    }
    if (device_ == 0) {
        tryOpen();  // another device, or the new one
    }
}

}  // namespace marble
