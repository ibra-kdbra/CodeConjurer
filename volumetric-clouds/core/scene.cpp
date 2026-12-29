#include "scene.hpp"

#include "phase.hpp"
#include "sky.hpp"

namespace nimbus {
namespace {

// The channels of one texture in the settings begin at these positions and follow each other in the same order.
struct Channels {
    Id first;
    Id x;
    Id scale;
    Id roughness;
    Id size;
};
constexpr Channels shapeIds{Id::ShapeRFine, Id::ShapeX, Id::ShapeScale, Id::ShapeRoughness, Id::ShapeSize};
constexpr Channels detailIds{Id::DetailRFine, Id::DetailX, Id::DetailScale, Id::DetailRoughness, Id::DetailSize};

Id after(Id id, std::size_t steps) { return static_cast<Id>(static_cast<std::size_t>(id) + steps); }

NoiseRecipe recipeOf(const Settings& settings, const Channels& ids, std::uint32_t which) {
    NoiseRecipe recipe;
    recipe.size = settings.whole(ids.size);
    recipe.seed = static_cast<std::uint32_t>(settings.whole(Id::Seed)) * 2U + which;
    recipe.roughness = settings[ids.roughness];
    for (std::size_t channel = 0; channel < 4; ++channel)
        for (std::size_t part = 0; part < 3; ++part) recipe.cells[channel][part] = settings.whole(after(ids.first, channel * 4 + part));
    return recipe;
}

Pattern patternOf(const Settings& settings, const Channels& ids, const NoiseTexture& texture, const Vec3& moved) {
    Pattern pattern;
    pattern.scale = settings[ids.scale];
    for (int axis = 0; axis < 3; ++axis)
        pattern.shift[axis] = fraction(settings[after(ids.x, static_cast<std::size_t>(axis))] - moved[axis] * pattern.scale);
    double sum = 0;
    for (std::size_t channel = 0; channel < 4; ++channel) sum += pattern.weights[channel] = settings[after(ids.first, channel * 4 + 3)];
    if (sum <= 0) return pattern;
    for (double& w : pattern.weights) w /= sum;
    // Mixed noise has values in a narrow range that depends on the weights and the cells. The range that nearly all texels
    // have is stretched, so that the coverage works in the same way for every noise.
    std::vector<float> values;
    const std::size_t count = texture.texels().size();
    for (std::size_t i = 0; i < count; i += std::max<std::size_t>(1, count / 5003)) {
        double value = 0;
        for (std::size_t channel = 0; channel < 4; ++channel) value += pattern.weights[channel] * texture.texels()[i][channel];
        values.push_back(static_cast<float>(value / 65535));
    }
    std::sort(values.begin(), values.end());
    pattern.low = values[values.size() / 50];
    pattern.high = std::max(pattern.low + 0.01, static_cast<double>(values[values.size() - 1 - values.size() / 50]));
    return pattern;
}

double valueOf(const Pattern& pattern, const NoiseTexture& texture, const Vec3& place) {
    const std::array<double, 4> texel = texture.at(place * pattern.scale + pattern.shift);
    double value = 0;
    for (std::size_t channel = 0; channel < 4; ++channel) value += pattern.weights[channel] * texel[channel];
    return unit((value - pattern.low) / (pattern.high - pattern.low));
}

// 1 in the middle of the volume, 0 at its faces. The clouds stand on a flat ground, so the border below is thin.
double borderOf(const Scene& scene, const Vec3& inside) {
    const double s = scene.softness;
    return ramp(0, s, std::min(inside.x, 1 - inside.x)) * ramp(0, s, std::min(inside.z, 1 - inside.z)) * ramp(0, s, 1 - inside.y) * ramp(0, 0.4 * s, inside.y);
}

}  // namespace

NoiseRecipe Workshop::shapeRecipe(const Settings& settings) { return recipeOf(settings, shapeIds, 0); }
NoiseRecipe Workshop::detailRecipe(const Settings& settings) { return recipeOf(settings, detailIds, 1); }

std::shared_ptr<const NoiseTexture> Workshop::texture(Kept& kept, NoiseRecipe recipe) {
    recipe.size = std::min(recipe.size, sizeLimit_);
    if (!kept.texture || !(kept.recipe == recipe)) kept = {recipe, std::make_shared<const NoiseTexture>(recipe, threads_)};
    return kept.texture;
}

std::shared_ptr<const HeightField> Workshop::makeField(const Settings& settings, int size, int threads) {
    if (!settings.terrainFile.empty()) return std::make_shared<const HeightField>(HeightField::read(settings.terrainFile));
    return std::make_shared<const HeightField>(HeightField::hills(size, static_cast<std::uint32_t>(settings.whole(Id::Seed)), threads));
}

Scene Workshop::scene(const Settings& settings) {
    if (!field_ || terrainFile_ != settings.terrainFile || (terrainFile_.empty() && seed_ != settings.whole(Id::Seed))) {
        field_ = makeField(settings, std::min(1024, sizeLimit_), threads_);
        terrainFile_ = settings.terrainFile;
        seed_ = settings.whole(Id::Seed);
    }
    return assemble(settings, texture(shape_, shapeRecipe(settings)), texture(detail_, detailRecipe(settings)), field_);
}

Scene Workshop::assemble(const Settings& settings, std::shared_ptr<const NoiseTexture> shape, std::shared_ptr<const NoiseTexture> detail,
                         std::shared_ptr<const HeightField> field) {
    Scene scene;
    scene.ground = std::make_shared<const Ground>(std::move(field), settings[Id::TerrainLevel], settings[Id::TerrainHeight], settings[Id::TerrainExtent]);
    scene.visibility = settings[Id::Visibility];

    scene.eye = {settings[Id::CameraX], settings[Id::CameraY], settings[Id::CameraZ]};
    scene.eye.y = std::max(scene.eye.y, lowestEye(*scene.ground, scene.eye.x, scene.eye.z));
    scene.forward = directionOf(settings[Id::CameraPitch], settings[Id::CameraYaw]);
    const double yaw = radians(settings[Id::CameraYaw]);
    scene.right = {-std::cos(yaw), 0, std::sin(yaw)};
    scene.up = cross(scene.right, scene.forward);
    scene.slope = std::tan(radians(settings[Id::CameraView]) / 2);

    scene.altitude = std::clamp(0.7 + 0.15 * scene.eye.y, Atmosphere::lowest, Atmosphere::highest);
    scene.toSun = directionOf(settings[Id::SunElevation], settings[Id::SunAzimuth]);
    scene.sunColour = Vec3{settings[Id::SunRed], settings[Id::SunGreen], settings[Id::SunBlue]} * (settings[Id::SunStrength] * sunIrradiance);
    scene.sunLight = scene.sunColour * atmosphere().transmittance(scene.altitude, scene.toSun.y);
    scene.sunRadius = radians(settings[Id::SunSize]) / 2;
    scene.starStrength = settings[Id::Stars] * nightAt(settings[Id::SunElevation]);
    scene.seed = static_cast<std::uint32_t>(settings.whole(Id::Seed));
    constexpr int around = 8;
    constexpr int rings = 4;
    for (int ring = 0; ring < rings; ++ring)
        for (int i = 0; i < around; ++i) {
            // Rings of the same area, so that every direction counts the same.
            const double elevation = std::asin((ring + 0.5) / rings) * 180 / pi;
            scene.skyLight += skyAt(scene, directionOf(elevation, settings[Id::SunAzimuth] + (i + 0.5) * 360 / around)) * (1.0 / (around * rings));
        }

    const Vec3 half = Vec3{settings[Id::VolumeWidth], settings[Id::VolumeHeight], settings[Id::VolumeDepth]} * 0.5;
    const Vec3 middle{settings[Id::VolumeX], settings[Id::VolumeY], settings[Id::VolumeZ]};
    scene.volume = {middle - half, middle + half};
    scene.light.toSun = scene.toSun;
    scene.light.sun = scene.sunLight;
    scene.light.sky = scene.skyLight * settings[Id::Ambient];
    scene.light.albedo = settings[Id::Albedo];
    scene.light.absorption = settings[Id::Absorption];
    scene.light.minimum = settings[Id::MinimumLight];
    scene.light.scattering = settings[Id::Scattering];
    scene.light.steps = settings.whole(Id::LightSteps);
    scene.forwardLobe = settings[Id::Forward];
    scene.backwardLobe = settings[Id::Backward];
    scene.backwardShare = settings[Id::BackwardShare];
    scene.thickness = settings[Id::Density] * fullExtinction;
    scene.threshold = 1 - settings[Id::Coverage] - settings[Id::Offset];
    scene.roundness = settings[Id::Roundness];
    scene.erosion = settings[Id::Erosion];
    scene.softness = settings[Id::Softness];
    const Vec3 wind = directionOf(0, settings[Id::WindDirection]) * settings[Id::Time];
    scene.shape = patternOf(settings, shapeIds, *shape, wind * settings[Id::WindSpeed]);
    scene.detail = patternOf(settings, detailIds, *detail, wind * settings[Id::WindDetailSpeed]);
    scene.steps = settings.whole(Id::Steps);

    scene.exposure = std::exp2(settings[Id::Exposure]);
    scene.gamma = settings[Id::Gamma];
    scene.shapeTexture = std::move(shape);
    scene.detailTexture = std::move(detail);
    return scene;
}

double cloudAt(const Scene& scene, const Vec3& place) {
    if (scene.thickness <= 0 || !scene.shape.isUsed()) return 0;
    const Vec3 inside = (place - scene.volume.low) / (scene.volume.high - scene.volume.low);
    const double border = borderOf(scene, inside);
    if (border <= 0) return 0;
    // The border and the round tops raise the threshold, so the clouds end there with their own shape.
    const double taken = scene.threshold + (1 - border) + scene.roundness * inside.y * inside.y;
    if (taken >= 1) return 0;
    // The clouds move with the volume.
    const Vec3 local = place - (scene.volume.low + scene.volume.high) * 0.5;
    double density = std::min(1.0, valueOf(scene.shape, *scene.shapeTexture, local) - taken);
    if (density <= 0) return 0;
    if (scene.erosion > 0 && scene.detail.isUsed() && density < 0.5)
        density -= scene.erosion * (1 - 2 * density) * valueOf(scene.detail, *scene.detailTexture, local);
    return std::max(0.0, density) * border * scene.thickness;
}

Vec3 skyAt(const Scene& scene, const Vec3& direction) {
    Vec3 d = direction;
    if (d.y < 0) {
        const double flat = std::hypot(d.x, d.z);
        d = flat > 1e-9 ? Vec3{d.x / flat, 0, d.z / flat} : Vec3{0, 0, 1};
    }
    return atmosphere().radiance(scene.altitude, d, scene.toSun) * scene.sunColour + Vec3{0.6, 0.8, 1.2} * airglow;
}

namespace {

// Grass in the flat parts below, rock where it is steep, bright stone above.
Vec3 groundColour(const Scene& scene, const Vec3& place, const Vec3& normal) {
    const Ground& ground = *scene.ground;
    const double high = ground.height() > 0 ? (place.y - ground.level()) / ground.height() : 0;
    // The field itself, much smaller, gives irregular patches.
    const double patches = ground.field().at(place.x * 9 / ground.cell(), place.z * 9 / ground.cell()).height;
    const double steep = ramp(0.12, 0.45, 1 - normal.y + 0.1 * (patches - 0.5));
    const Vec3 grass = mix(Vec3{0.055, 0.085, 0.022}, Vec3{0.13, 0.12, 0.045}, unit(high * 1.1 + patches - 0.6));
    const Vec3 rock = mix(Vec3{0.12, 0.095, 0.07}, Vec3{0.24, 0.21, 0.18}, patches);
    return mix(mix(grass, rock, steep), Vec3{0.42, 0.41, 0.4}, ramp(0.72, 0.95, high + 0.2 * (patches - 0.5)));
}

}  // namespace

Behind behind(const Scene& scene, const Ray& ray, double pixel) {
    const double farthest = scene.visibility * farthestGround;
    const auto distance = scene.ground->hit(ray, farthest);
    if (!distance) {
        Vec3 light = skyAt(scene, ray.direction);
        if (ray.direction.y > -0.01) {
            const double above = ramp(-0.01, 0, ray.direction.y);
            light += scene.sunLight * (discRadiance / sunIrradiance * sunDisc(ray.direction, scene.toSun, scene.sunRadius, pixel) * above);
            if (scene.starStrength > 0) light += starLight(ray.direction, scene.seed, pixel) * (scene.starStrength * above);
        }
        return {light, 1e30};
    }
    const Vec3 place = ray.at(*distance);
    const Vec3 normal = scene.ground->normalAt(place.x, place.z);
    const auto extinction = [&](const Vec3& p) { return cloudAt(scene, p); };
    const double facing = std::max(0.0, dot(normal, scene.toSun));
    double shadow = 1;
    if (facing > 0 && scene.toSun.y > 0) {
        // The way to the sun begins where it enters the volume.
        if (const auto span = cut(scene.volume, {place, scene.toSun}))
            shadow = sunShare(scene.light, depthTo(extinction, scene.volume, place + scene.toSun * (span->from + 1e-6), scene.toSun, 2 * scene.light.steps));
    }
    const Vec3 lit = scene.sunLight * (facing * shadow / pi) + scene.skyLight * (0.5 + 0.5 * normal.y);
    // The haze takes the colour of the horizon, so the end of the ground cannot be seen.
    const double part = *distance / scene.visibility;
    const Vec3 horizon = skyAt(scene, {ray.direction.x, std::min(0.0, ray.direction.y), ray.direction.z});
    return {mix(horizon, groundColour(scene, place, normal) * lit, std::exp(-0.5 * part * part) * ramp(0, 0.3, farthestGround - part)), *distance};
}

Ray rayThrough(const Scene& scene, double x, double y, int width, int height) {
    const double across = (2 * x - width) / height * scene.slope;
    const double upwards = (height - 2 * y) / height * scene.slope;
    return {scene.eye, normalize(scene.forward + scene.right * across + scene.up * upwards)};
}

double shiftAt(int x, int y) {
    // The bits of x and x ^ y in turn, the lowest ones first: the ordered pattern in which neighbours differ most.
    const unsigned a = static_cast<unsigned>(x) & 7U;
    const unsigned b = static_cast<unsigned>(x ^ y) & 7U;
    unsigned value = 0;
    for (unsigned bit = 0; bit < 3; ++bit) value = value * 4 + ((b >> bit & 1U) * 2 + (a >> bit & 1U));
    return (value + 0.5) / 64;
}

Vec3 lightOf(const Scene& scene, int x, int y, int width, int height, Passage* clouds) {
    const Ray ray = rayThrough(scene, x + 0.5, y + 0.5, width, height);
    const Behind back = behind(scene, ray, 2 * scene.slope / height);
    Passage passage;
    if (const auto span = before(cut(scene.volume, ray), back.distance)) {
        CloudLight light = scene.light;
        light.phase = cloudPhase(scene.forwardLobe, scene.backwardLobe, scene.backwardShare, dot(ray.direction, scene.toSun));
        const auto extinction = [&](const Vec3& p) { return cloudAt(scene, p); };
        passage = march(extinction, scene.volume, ray, *span, scene.steps, shiftAt(x, y), light);
    }
    if (clouds) *clouds = passage;
    return back.light * passage.transmittance + passage.light;
}

Vec3 developed(const Scene& scene, const Vec3& light) {
    Vec3 result;
    for (int axis = 0; axis < 3; ++axis) result[axis] = std::pow(1 - std::exp(-scene.exposure * std::max(0.0, light[axis])), 1 / scene.gamma);
    return result;
}

}  // namespace nimbus
