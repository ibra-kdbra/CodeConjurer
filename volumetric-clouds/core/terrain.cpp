#include "terrain.hpp"

#include <sys/stat.h>

#include <cerrno>
#include <cstring>
#include <fstream>
#include <stdexcept>

#include "parallel.hpp"
#include "random.hpp"

namespace nimbus {
namespace {

// Gradient noise on a lattice of `cells` x `cells` points that repeats: 0 at the points, about -0.7 to 0.7 between them.
double gradientNoise(double x, double y, int cells, std::uint32_t seed) {
    const int column = static_cast<int>(std::floor(x));
    const int row = static_cast<int>(std::floor(y));
    const double u = x - column;
    const double v = y - row;
    const auto corner = [&](int dx, int dy) {
        const auto cell = scramble(seed, static_cast<std::uint32_t>((column + dx) % cells), static_cast<std::uint32_t>((row + dy) % cells));
        const double angle = fractionOf(cell) * 2 * pi;
        return std::cos(angle) * (u - dx) + std::sin(angle) * (v - dy);
    };
    const auto soft = [](double t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    return mix(mix(corner(0, 0), corner(1, 0), soft(u)), mix(corner(0, 1), corner(1, 1), soft(u)), soft(v));
}

}  // namespace

HeightField::HeightField(int width, int depth, std::vector<float> heights, Edge edge)
    : width_(width), depth_(depth), heights_(std::move(heights)), edge_(edge) {
    if (width < 1 || depth < 1 || heights_.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(depth))
        throw std::invalid_argument("the heights do not fit the size of the field");
    // The slope of the smooth surface is a mean of differences of neighbours.
    double x = 0;
    double z = 0;
    for (int row = 0; row < depth; ++row)
        for (int column = 0; column < width; ++column) {
            const double here = heights_[index(column, row)];
            x = std::max(x, std::abs(heights_[index(column + 1, row)] - here));
            z = std::max(z, std::abs(heights_[index(column, row + 1)] - here));
        }
    steepest_ = std::hypot(x, z);
}

std::size_t HeightField::index(int column, int row) const {
    const auto inside = [&](int i, int count) {
        if (edge_ == Edge::Repeat) {
            i %= count;
            return i < 0 ? i + count : i;
        }
        i %= 2 * count;
        if (i < 0) i += 2 * count;
        return i < count ? i : 2 * count - 1 - i;
    };
    return static_cast<std::size_t>(inside(row, depth_)) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(inside(column, width_));
}

HeightField::Sample HeightField::at(double column, double row) const {
    // The nearest grid point and its two neighbours count, with weights that go to 0 at a distance of 1.5.
    const double i = std::floor(column);
    const double j = std::floor(row);
    const double u = column - i;
    const double v = row - j;
    const double weightX[3] = {0.5 * (1 - u) * (1 - u), 0.5 + u * (1 - u), 0.5 * u * u};
    const double weightZ[3] = {0.5 * (1 - v) * (1 - v), 0.5 + v * (1 - v), 0.5 * v * v};
    const double slopeX[3] = {u - 1, 1 - 2 * u, u};
    const double slopeZ[3] = {v - 1, 1 - 2 * v, v};
    Sample sample{0, 0, 0};
    for (int b = 0; b < 3; ++b)
        for (int a = 0; a < 3; ++a) {
            const double h = heights_[index(static_cast<int>(i) + a - 1, static_cast<int>(j) + b - 1)];
            sample.height += weightX[a] * weightZ[b] * h;
            sample.alongX += slopeX[a] * weightZ[b] * h;
            sample.alongZ += weightX[a] * slopeZ[b] * h;
        }
    return sample;
}

HeightField HeightField::hills(int size, std::uint32_t seed, int threads) {
    const auto n = static_cast<std::size_t>(size);
    std::vector<float> heights(n * n);
    parallel(size, threads, [&](int row) {
        for (int column = 0; column < size; ++column) {
            double sum = 0;
            double weight = 1;
            double damping = 1;
            // Every octave has lattice cells of half the size, as long as the grid can show them.
            for (int cells = 5, octave = 0; cells * 3 <= size && octave < 9; cells *= 2, ++octave) {
                const double x = (column + 0.5) / size * cells;
                const double z = (row + 0.5) / size * cells;
                const double noise = gradientNoise(x, z, cells, scramble(seed, 0x4E11U, static_cast<std::uint32_t>(octave)));
                sum += weight * damping * noise;
                // Small stones on the heights, smooth valleys.
                damping = std::clamp(0.35 + sum, 0.05, 1.0);
                weight *= 0.5;
            }
            heights[static_cast<std::size_t>(row) * n + static_cast<std::size_t>(column)] = static_cast<float>(unit(0.42 + 0.62 * sum));
        }
    });
    return {size, size, std::move(heights), Edge::Repeat};
}

HeightField HeightField::halved() const {
    const int width = (width_ + 1) / 2;
    const int depth = (depth_ + 1) / 2;
    std::vector<float> small;
    small.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(depth));
    for (int row = 0; row < depth; ++row)
        for (int column = 0; column < width; ++column) {
            const auto height = [&](int right, int down) { return heights_[index(2 * column + right, 2 * row + down)]; };
            small.push_back((height(0, 0) + height(1, 0) + height(0, 1) + height(1, 1)) / 4);
        }
    return {width, depth, std::move(small), edge_};
}

HeightField HeightField::read(const std::string& path) {
    const auto fail = [&](const std::string& what) -> std::runtime_error { return std::runtime_error(path + ": " + what); };
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0) throw fail(std::strerror(errno));
    if (S_ISDIR(info.st_mode)) throw fail("is a folder");
    std::ifstream in(path, std::ios::binary);
    if (!in) throw fail(std::strerror(errno));
    char magic[2]{};
    in.read(magic, 2);
    if (!in || magic[0] != 'P' || magic[1] != '5') throw fail("is not a PGM picture (it does not begin with P5)");
    const auto number = [&](const char* what, int most) {
        int c = in.get();
        while (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '#') {
            if (c == '#')
                while (c != '\n' && c != EOF) c = in.get();
            else
                c = in.get();
        }
        int value = 0;
        bool any = false;
        for (; c >= '0' && c <= '9'; c = in.get()) {
            any = true;
            value = value * 10 + (c - '0');
            if (value > most) throw fail(std::string(what) + " is larger than " + std::to_string(most));
        }
        if (!any || value == 0 || !(c == ' ' || c == '\t' || c == '\r' || c == '\n')) throw fail(std::string(what) + " is wrong in the header");
        return value;
    };
    const int width = number("the width", largest);
    const int depth = number("the height", largest);
    const int white = number("the largest value", 65535);
    const std::size_t bytes = white > 255 ? 2 : 1;
    const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(depth);
    // Row by row, so that a short file with large numbers in its header does not take much memory.
    std::vector<float> heights;
    std::string row(static_cast<std::size_t>(width) * bytes, '\0');
    while (heights.size() < count) {
        in.read(row.data(), static_cast<std::streamsize>(row.size()));
        if (static_cast<std::size_t>(in.gcount()) != row.size()) throw fail("ends too early, it should have " + std::to_string(depth) + " rows of " + std::to_string(width) + " points");
        for (std::size_t i = 0; i < row.size(); i += bytes) {
            int value = static_cast<unsigned char>(row[i]);
            if (bytes == 2) value = value * 256 + static_cast<unsigned char>(row[i + 1]);
            if (value > white) throw fail("has a point that is brighter than the largest value of the header");
            heights.push_back(static_cast<float>(static_cast<double>(value) / white));
        }
    }
    if (in.get() != EOF) throw fail("is longer than the size in its header");
    return {width, depth, std::move(heights), Edge::Mirror};
}

Ground::Ground(std::shared_ptr<const HeightField> field, double level, double height, double extent)
    : field_(std::move(field)), level_(level), height_(height), cell_(extent / std::max(field_->width(), field_->depth())), steepest_(field_->steepest() * height / cell_) {}

double Ground::heightAt(double x, double z) const {
    return level_ + height_ * field_->at(x / cell_ + 0.5 * field_->width(), z / cell_ + 0.5 * field_->depth()).height;
}

Vec3 Ground::normalAt(double x, double z) const {
    const HeightField::Sample s = field_->at(x / cell_ + 0.5 * field_->width(), z / cell_ + 0.5 * field_->depth());
    return normalize({-s.alongX * height_ / cell_, 1, -s.alongZ * height_ / cell_});
}

// Steps that cannot jump over a hill: the ground rises at most with `steepest`. Near the ground they would become endless;
// so they have a smallest length that grows with the distance, like the size of a pixel.
std::optional<double> Ground::hit(const Ray& ray, double farthest) const {
    const Vec3& d = ray.direction;
    const double closing = std::max(1e-6, steepest_ * std::hypot(d.x, d.z) - d.y);
    double t = 0;
    double above = ray.from.y - heightAt(ray.from.x, ray.from.z);
    if (above <= 0) return 0;
    for (int i = 0; t < farthest; ++i) {
        if (i == mostSteps) return t;  // it has crept so close to the ground that nobody sees the difference
        if (d.y >= 0 && ray.from.y + d.y * t > level_ + height_) return std::nullopt;  // higher than every hill
        const double before = t;
        const double aboveBefore = above;
        t += std::max(above / closing, 0.0005 + 0.0015 * t);
        const Vec3 place = ray.at(t);
        above = place.y - heightAt(place.x, place.z);
        if (above > 0) continue;
        // Between the last two points the ground is nearly a straight line.
        const double at = before + (t - before) * aboveBefore / (aboveBefore - above);
        return at < farthest ? std::optional(at) : std::nullopt;
    }
    return std::nullopt;
}

}  // namespace nimbus
