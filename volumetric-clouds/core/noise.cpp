#include "noise.hpp"

#include <stdexcept>
#include <string>

#include "parallel.hpp"
#include "random.hpp"

namespace nimbus {
namespace {

int wrapped(int i, int count) { return i < 0 ? i + count : i >= count ? i - count : i; }

}  // namespace

CellPoints::CellPoints(int cells, std::uint32_t seed) : cells_(cells) {
    if (cells < 1 || cells > most) throw std::invalid_argument("the number of cells must be 1 to 64, not " + std::to_string(cells));
    const auto n = static_cast<std::uint32_t>(cells);
    points_.reserve(static_cast<std::size_t>(n) * n * n);
    inCells_.reserve(points_.capacity() * 3);
    for (std::uint32_t k = 0; k < n; ++k)
        for (std::uint32_t j = 0; j < n; ++j)
            for (std::uint32_t i = 0; i < n; ++i) {
                const std::uint32_t cell = scramble(seed, i, j, k);
                const double inside[3] = {fractionOf(scramble(cell, 1)), fractionOf(scramble(cell, 2)), fractionOf(scramble(cell, 3))};
                for (const double v : inside) inCells_.push_back(static_cast<float>(v));
                points_.push_back({(i + inside[0]) / n, (j + inside[1]) / n, (k + inside[2]) / n});
            }
}

CellPoints::CellPoints(int cells, std::vector<Vec3> points) : cells_(cells), points_(std::move(points)) {
    if (cells < 1 || cells > most || points_.size() != static_cast<std::size_t>(cells) * static_cast<std::size_t>(cells) * static_cast<std::size_t>(cells))
        throw std::invalid_argument("one point for each cell is needed");
    for (std::size_t p = 0; p < points_.size(); ++p) {
        const std::size_t n = static_cast<std::size_t>(cells);
        const std::size_t index[3] = {p % n, p / n % n, p / n / n};
        for (int axis = 0; axis < 3; ++axis) inCells_.push_back(static_cast<float>(points_[p][axis] * cells - static_cast<double>(index[axis])));
    }
}

double CellPoints::nearest(const Vec3& place) const {
    int cell[3];
    float inside[3];
    for (int axis = 0; axis < 3; ++axis) {
        const double scaled = fraction(place[axis]) * cells_;
        cell[axis] = std::min(static_cast<int>(scaled), cells_ - 1);
        inside[axis] = static_cast<float>(scaled - cell[axis]);
    }
    float best = 1e9F;  // the square of the distance, in cells
    const auto look = [&](int dx, int dy, int dz) {
        // No point of that cell can be nearer than the cell itself.
        const auto gap = [](int d, float in) { return d == 0 ? 0.0F : d < 0 ? in - static_cast<float>(d + 1) : static_cast<float>(d) - in; };
        const float gx = gap(dx, inside[0]);
        const float gy = gap(dy, inside[1]);
        const float gz = gap(dz, inside[2]);
        if (gx * gx + gy * gy + gz * gz >= best) return;
        const auto index = [&](int axis, int d) {
            int i = cell[axis] + d;
            while (i < 0) i += cells_;
            while (i >= cells_) i -= cells_;
            return static_cast<std::size_t>(i);
        };
        const auto n = static_cast<std::size_t>(cells_);
        const float* point = &inCells_[((index(2, dz) * n + index(1, dy)) * n + index(0, dx)) * 3];
        const float x = static_cast<float>(dx) + point[0] - inside[0];
        const float y = static_cast<float>(dy) + point[1] - inside[1];
        const float z = static_cast<float>(dz) + point[2] - inside[2];
        best = std::min(best, x * x + y * y + z * z);
    };
    look(0, 0, 0);
    // The own point is less than two cells away, so nothing outside of two rings can be nearer. The second ring is only
    // needed if the best point is farther away than the border of the first one.
    for (int ring = 1; ring <= 2; ++ring) {
        float border = 2;
        for (const float in : inside) border = std::min({border, in + static_cast<float>(ring - 1), static_cast<float>(ring) - in});
        if (best <= border * border) break;
        for (int dz = -ring; dz <= ring; ++dz)
            for (int dy = -ring; dy <= ring; ++dy)
                for (int dx = -ring; dx <= ring; ++dx)
                    if (std::max({std::abs(dx), std::abs(dy), std::abs(dz)}) == ring) look(dx, dy, dz);
    }
    return std::sqrt(static_cast<double>(best)) / cells_;
}

NoiseTexture::NoiseTexture(const NoiseRecipe& recipe, int threads, const std::atomic<bool>* cancel) : size_(recipe.size) {
    if (size_ < 8 || size_ > 256) throw std::invalid_argument("the size of a texture must be 8 to 256, not " + std::to_string(size_));
    const auto n = static_cast<std::size_t>(size_);
    std::vector<CellPoints> layers;
    for (std::uint32_t channel = 0; channel < 4; ++channel)
        for (std::uint32_t part = 0; part < 3; ++part) layers.emplace_back(recipe.cells[channel][part], scramble(recipe.seed, channel, part));
    const double roughness = unit(recipe.roughness);
    const double coarse = 1 / (1 + roughness + roughness * roughness);
    const double weights[3] = {coarse * roughness * roughness, coarse * roughness, coarse};
    texels_.resize(n * n * n);
    parallel(size_, threads, [&](int z) {
        if (cancel && *cancel) return;
        Texel* texel = &texels_[static_cast<std::size_t>(z) * n * n];
        for (int y = 0; y < size_; ++y)
            for (int x = 0; x < size_; ++x, ++texel) {
                const Vec3 place{(x + 0.5) / size_, (y + 0.5) / size_, (z + 0.5) / size_};
                for (std::size_t channel = 0; channel < 4; ++channel) {
                    double value = 0;
                    for (std::size_t part = 0; part < 3; ++part) {
                        const CellPoints& layer = layers[channel * 3 + part];
                        value += weights[part] * (1 - std::min(1.0, layer.nearest(place) * layer.cells()));
                    }
                    (*texel)[channel] = static_cast<std::uint16_t>(value * 65535 + 0.5);
                }
            }
    });
}

NoiseTexture NoiseTexture::halved() const {
    const auto n = static_cast<std::size_t>(size_ / 2);
    const auto wide = static_cast<std::size_t>(size_);
    std::vector<Texel> small(n * n * n);
    for (std::size_t i = 0; i < small.size(); ++i) {
        const std::size_t first = (i / n / n * wide * wide + i / n % n * wide + i % n) * 2;
        for (std::size_t channel = 0; channel < 4; ++channel) {
            unsigned sum = 4;
            for (const std::size_t corner : {std::size_t{0}, wide * wide})
                for (const std::size_t row : {std::size_t{0}, wide})
                    for (const std::size_t next : {std::size_t{0}, std::size_t{1}}) sum += texels_[first + corner + row + next][channel];
            small[i][channel] = static_cast<std::uint16_t>(sum / 8);
        }
    }
    return {static_cast<int>(n), std::move(small)};
}

std::array<double, 4> NoiseTexture::at(const Vec3& place) const {
    std::size_t low[3];
    std::size_t high[3];
    double t[3];
    for (int axis = 0; axis < 3; ++axis) {
        const double scaled = fraction(place[axis]) * size_ - 0.5;
        const int cell = static_cast<int>(std::floor(scaled));
        t[axis] = scaled - cell;
        low[axis] = static_cast<std::size_t>(wrapped(cell, size_));
        high[axis] = static_cast<std::size_t>(wrapped(cell + 1, size_));
    }
    const auto n = static_cast<std::size_t>(size_);
    std::array<double, 4> sum{};
    for (int corner = 0; corner < 8; ++corner) {
        const bool x = corner & 1;
        const bool y = corner & 2;
        const bool z = corner & 4;
        const double weight = (x ? t[0] : 1 - t[0]) * (y ? t[1] : 1 - t[1]) * (z ? t[2] : 1 - t[2]);
        const Texel& texel = texels_[((z ? high[2] : low[2]) * n + (y ? high[1] : low[1])) * n + (x ? high[0] : low[0])];
        for (std::size_t channel = 0; channel < 4; ++channel) sum[channel] += weight * texel[channel];
    }
    for (double& v : sum) v /= 65535;
    return sum;
}

}  // namespace nimbus
