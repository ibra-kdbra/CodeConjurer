// Writes all sounds and the music as WAV files, to listen to them without the game.
//   write_sounds FOLDER
#include <iostream>
#include <string>

#include "core/sound.hpp"

int main(int argc, char** argv) {
    using namespace marble;
    if (argc != 2) {
        std::cerr << "usage: write_sounds FOLDER\n";
        return 2;
    }
    static constexpr const char* names[soundCount] = {"hover", "click", "count", "go", "bounce-soft", "bounce-middle",
                                                      "bounce-hard", "goal", "fall", "crushed", "unlock"};
    try {
        const std::string folder = std::string(argv[1]) + "/";
        for (std::size_t i = 0; i < soundCount; ++i) {
            saveWave(makeSound(static_cast<Sound>(i)), folder + names[i] + ".wav");
        }
        for (int i = 0; i < tuneCount; ++i) {
            Mixer mixer;
            mixer.volumes(100, 100);
            mixer.music(i);
            std::vector<float> samples(static_cast<std::size_t>(tune(i).length));
            mixer.fill(samples.data(), static_cast<int>(samples.size()));
            // The first call only delivers the silence in front of the first sound.
            mixer.fill(samples.data(), static_cast<int>(samples.size()));
            saveWave(samples, folder + "music-" + std::to_string(i + 1) + ".wav");
        }
    } catch (const std::exception& problem) {
        std::cerr << "write_sounds: " << problem.what() << "\n";
        return 1;
    }
    return 0;
}
