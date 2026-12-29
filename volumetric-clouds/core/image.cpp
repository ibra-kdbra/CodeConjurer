#include "image.hpp"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <system_error>
#ifdef NIMBUS_HAS_ZLIB
#include <zlib.h>
#endif

#include "newfile.hpp"

namespace nimbus {

bool pngIsPossible() {
#ifdef NIMBUS_HAS_ZLIB
    return true;
#else
    return false;
#endif
}

std::string possibleEndings() { return pngIsPossible() ? ".ppm, .png or .pfm" : ".ppm or .pfm (this program was built without zlib, so .png is not possible)"; }

Format formatOf(const std::string& path) {
    const std::size_t dot = path.rfind('.');
    std::string ending = dot == std::string::npos ? "" : path.substr(dot);
    std::transform(ending.begin(), ending.end(), ending.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    if (ending == ".ppm") return Format::Ppm;
    if (ending == ".pfm") return Format::Pfm;
    if (ending == ".png" && pngIsPossible()) return Format::Png;
    throw std::invalid_argument("the name of a picture must end with " + possibleEndings() + ", not '" + path + "'");
}

struct PictureFile::Impl {
    std::string path;
    Format format;
    int width;
    std::unique_ptr<NewFile> file;
#ifdef NIMBUS_HAS_ZLIB
    z_stream packer{};
    bool packs = false;
#endif

    // Does the work and gives its errors the name of the file.
    template <class Work>
    void attempt(const Work& work) const {
        try {
            work();
        } catch (const std::system_error& error) {
            throw std::runtime_error(path + ": " + error.code().message());
        }
    }
    void write(const void* data, std::size_t size) {
        attempt([&] { file->write(data, size); });
    }
    void write(const std::string& bytes) { write(bytes.data(), bytes.size()); }

#ifdef NIMBUS_HAS_ZLIB
    static std::string bigEndian(std::uint32_t v) { return {static_cast<char>(v >> 24), static_cast<char>(v >> 16), static_cast<char>(v >> 8), static_cast<char>(v)}; }
    void chunk(const std::string& name, const std::string& data) {
        const std::string body = name + data;
        write(bigEndian(static_cast<std::uint32_t>(data.size())) + body);
        write(bigEndian(static_cast<std::uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(body.data()), static_cast<uInt>(body.size())))));
    }
    void pack(std::string bytes, int flush) {
        packer.next_in = reinterpret_cast<Bytef*>(bytes.data());
        packer.avail_in = static_cast<uInt>(bytes.size());
        std::string packed(1 << 16, '\0');
        do {
            packer.next_out = reinterpret_cast<Bytef*>(packed.data());
            packer.avail_out = static_cast<uInt>(packed.size());
            deflate(&packer, flush);
            const std::size_t size = packed.size() - packer.avail_out;
            if (size > 0) chunk("IDAT", packed.substr(0, size));
        } while (packer.avail_out == 0);
    }
#endif
};

PictureFile::PictureFile(const std::string& path, Format format, int width, int height) : impl_(std::make_unique<Impl>()) {
    Impl& i = *impl_;
    i.path = path;
    i.format = format;
    i.width = width;
    i.attempt([&] { i.file = std::make_unique<NewFile>(path); });
    const std::string size = std::to_string(width) + " " + std::to_string(height) + "\n";
    if (format == Format::Ppm) {
        i.write("P6\n" + size + "255\n");
    } else if (format == Format::Pfm) {
        // The sign says in which order the four bytes of a number follow.
        i.write("PF\n" + size + (std::endian::native == std::endian::little ? "-1.0\n" : "1.0\n"));
    } else {
#ifdef NIMBUS_HAS_ZLIB
        if (deflateInit(&i.packer, 6) != Z_OK) throw std::runtime_error(path + ": no memory to pack the picture");
        i.packs = true;
        i.write("\x89PNG\r\n\x1A\n");
        i.chunk("IHDR", Impl::bigEndian(static_cast<std::uint32_t>(width)) + Impl::bigEndian(static_cast<std::uint32_t>(height)) + std::string("\x08\x02\0\0\0", 5));
#endif
    }
}

PictureFile::~PictureFile() {
#ifdef NIMBUS_HAS_ZLIB
    if (impl_->packs) deflateEnd(&impl_->packer);
#endif
}

bool PictureFile::fromBelow() const { return impl_->format == Format::Pfm; }

void PictureFile::add(const std::vector<Vec3>& pixels) {
    Impl& i = *impl_;
    if (i.format == Format::Pfm) {
        std::vector<float> numbers;
        numbers.reserve(pixels.size() * 3);
        for (const Vec3& p : pixels)
            for (int axis = 0; axis < 3; ++axis) numbers.push_back(static_cast<float>(p[axis]));
        i.write(numbers.data(), numbers.size() * sizeof(float));
        return;
    }
    std::string bytes;
    bytes.reserve(pixels.size() * 3 + pixels.size() / static_cast<std::size_t>(i.width));
    std::size_t column = 0;
    for (const Vec3& p : pixels) {
        if (i.format == Format::Png && column == 0) bytes += '\0';  // each row begins with the number of its filter
        column = (column + 1) % static_cast<std::size_t>(i.width);
        for (int axis = 0; axis < 3; ++axis) bytes += static_cast<char>(static_cast<unsigned char>(unit(p[axis]) * 255 + 0.5));
    }
#ifdef NIMBUS_HAS_ZLIB
    if (i.format == Format::Png) return i.pack(std::move(bytes), Z_NO_FLUSH);
#endif
    i.write(bytes);
}

void PictureFile::finish() {
    Impl& i = *impl_;
#ifdef NIMBUS_HAS_ZLIB
    if (i.format == Format::Png) {
        i.pack("", Z_FINISH);
        i.chunk("IEND", "");
    }
#endif
    i.attempt([&] { i.file->commit(); });
}

}  // namespace nimbus
