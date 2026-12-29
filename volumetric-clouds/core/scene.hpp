// Everything a renderer needs, calculated once from the settings. The processor and the shaders use the same numbers.
#pragma once

#include <atomic>
#include <memory>

#include "march.hpp"
#include "noise.hpp"
#include "settings.hpp"
#include "terrain.hpp"

namespace nimbus {

// How a texture is used.
struct Pattern {
    Vec3 shift;
    double scale = 1;
    std::array<double, 4> weights{};  // of the channels, their sum is 1 or all are 0
    double low = 0;                   // this value of the weighted sum becomes 0
    double high = 1;                  // and this one 1
    bool isUsed() const { return weights[0] + weights[1] + weights[2] + weights[3] > 0; }
};

struct Scene {
    // Camera
    Vec3 eye;
    Vec3 right;
    Vec3 up;
    Vec3 forward;
    double slope = 0;  // of the ray through the middle of the upper edge

    // Sky
    double altitude = 0;  // kilometres
    Vec3 toSun;
    Vec3 sunColour;      // above the atmosphere, with its strength
    Vec3 sunLight;       // at the place of the clouds
    Vec3 skyLight;       // mean over the upper half of the sky
    double sunRadius = 0;  // radians
    double starStrength = 0;
    std::uint32_t seed = 0;

    // Clouds
    Box volume;
    CloudLight light;  // `phase` is set for each ray
    double forwardLobe = 0;
    double backwardLobe = 0;
    double backwardShare = 0;
    double thickness = 0;  // extinction where the density is 1
    double threshold = 0;  // is taken from the value of the shape texture
    double roundness = 0;
    double erosion = 0;
    double softness = 0;
    Pattern shape;
    Pattern detail;
    int steps = 0;

    // Ground
    std::shared_ptr<const Ground> ground;
    double visibility = 0;

    // Picture
    double exposure = 1;
    double gamma = 2.2;

    std::shared_ptr<const NoiseTexture> shapeTexture;
    std::shared_ptr<const NoiseTexture> detailTexture;
};

inline constexpr double fullExtinction = 60;       // per unit, for density 1
inline constexpr double airglow = 0.0012;          // light of the sky at night
inline constexpr double sunIrradiance = 20;        // of the sun with strength 1
inline constexpr double discRadiance = 30;         // of the sun disc
inline constexpr double farthestGround = 3;        // times the visibility

// The parts of a scene that take long to calculate. They are kept as long as they fit to the settings.
class Workshop {
public:
    // A limit for the sizes of the textures and of the field of hills makes tests and previews faster.
    explicit Workshop(int threads, int sizeLimit = 1024) : threads_(threads), sizeLimit_(sizeLimit) {}

    // Reading a picture of heights can fail with std::runtime_error; then nothing has changed.
    Scene scene(const Settings& settings);

    // The same in parts, for a window that cannot wait.
    static NoiseRecipe shapeRecipe(const Settings& settings);
    static NoiseRecipe detailRecipe(const Settings& settings);
    // Uses these parts, whether they fit to the settings or not.
    static Scene assemble(const Settings& settings, std::shared_ptr<const NoiseTexture> shape, std::shared_ptr<const NoiseTexture> detail,
                          std::shared_ptr<const HeightField> field);
    // The camera always stays above the ground.
    static double lowestEye(const Ground& ground, double x, double z) { return ground.heightAt(x, z) + 0.03; }
    static std::shared_ptr<const HeightField> makeField(const Settings& settings, int size, int threads);

private:
    int threads_;
    int sizeLimit_;
    struct Kept {
        NoiseRecipe recipe;
        std::shared_ptr<const NoiseTexture> texture;
    };
    std::shared_ptr<const NoiseTexture> texture(Kept& kept, NoiseRecipe recipe);

    Kept shape_;
    Kept detail_;
    int seed_ = -1;
    std::string terrainFile_;
    std::shared_ptr<const HeightField> field_;
};

// The extinction of the clouds at a place inside the volume.
double cloudAt(const Scene& scene, const Vec3& place);

// Colour of the sky without sun and stars; below the horizon that of the horizon.
Vec3 skyAt(const Scene& scene, const Vec3& direction);

// Everything behind the clouds: the ground, or the sky with sun and stars.
struct Behind {
    Vec3 light;
    double distance;  // to the ground, or 1e30
};
Behind behind(const Scene& scene, const Ray& ray, double pixel);

Ray rayThrough(const Scene& scene, double x, double y, int width, int height);  // x to the right, y down, in pixels
// The pattern that hides the steps: 64 different values in each square of 8 x 8 pixels.
double shiftAt(int x, int y);
// The linear light of a pixel. `clouds` receives what the clouds do there, if it is not null.
Vec3 lightOf(const Scene& scene, int x, int y, int width, int height, Passage* clouds = nullptr);

// The last steps from light to the numbers of a picture (0 to 1): exposure, soft shoulder for bright parts, gamma.
Vec3 developed(const Scene& scene, const Vec3& light);

}  // namespace nimbus
