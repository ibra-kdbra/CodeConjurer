// Calculates textures and ground in the background, for a window that must not wait.
#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "scene.hpp"

namespace nimbus {

struct Parts {
    std::shared_ptr<const NoiseTexture> shape;
    std::shared_ptr<const NoiseTexture> detail;
    std::shared_ptr<const HeightField> field;
    bool isComplete() const { return shape && detail && field; }
};

class Supply {
public:
    // `news` is called from the thread of this object when there is something new to fetch.
    Supply(int threads, std::function<void()> news);
    ~Supply();
    Supply(const Supply&) = delete;
    Supply& operator=(const Supply&) = delete;

    // Asks for the parts that belong to the settings. Only what has changed is calculated; what is no longer wanted is given up.
    void request(const Settings& settings);
    // The newest parts: the old ones as long as the new ones are not ready. At the start there are small ones first.
    Parts parts() const;
    // Nothing is left to do.
    bool isReady() const;
    // Why the picture of heights could not be used, once. The old ground stays then.
    std::optional<std::string> takeProblem();

    static constexpr int fieldSize = 1024;
    static constexpr int smallSize = 32;  // of the first textures

private:
    struct Wish {
        NoiseRecipe shape;
        NoiseRecipe detail;
        std::uint32_t seed = 0;
        std::string terrainFile;
        bool sameField(const Wish& other) const { return terrainFile == other.terrainFile && (!terrainFile.empty() || seed == other.seed); }
        friend bool operator==(const Wish&, const Wish&) = default;
    };
    void run();
    void makeTexture(NoiseRecipe Wish::*recipe, std::shared_ptr<const NoiseTexture> Parts::*texture, const Wish& wish);
    void makeField(const Wish& wish);

    const int threads_;
    const std::function<void()> news_;

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<Wish> wanted_;
    std::optional<Wish> working_;
    Parts parts_;
    std::optional<std::string> problem_;
    bool ends_ = false;
    std::atomic<bool> cancel_{false};

    // Only for the thread
    std::optional<NoiseRecipe> hasShape_;
    std::optional<NoiseRecipe> hasDetail_;
    std::optional<Wish> hasField_;

    std::thread thread_;
};

}  // namespace nimbus
