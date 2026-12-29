#include "trig/export.hpp"

#include <algorithm>
#include <cmath>
#include <functional>

#include "trig/lettering.hpp"
#include "trig/raster.hpp"
#include "trig/text.hpp"

#if defined(TRIG_PNG)
#include <png.h>

#include <csetjmp>
#include <cstdio>
#endif

namespace trig {

namespace {

constexpr int rowsAtOnce = 256;

/// Paints the picture in parts, so that even the largest one needs little memory, and hands on the rows as red, green, blue.
/// Stops when the receiver returns false.
bool paintRows(const Drawing& drawing, const std::function<bool(const std::vector<std::uint8_t>&, int)>& receive) {
    std::vector<std::uint8_t> rows;
    for (int top = 0; top < drawing.height; top += rowsAtOnce) {
        const int count = std::min(rowsAtOnce, drawing.height - top);
        Raster part(drawing.width, count, top);
        part.paint(drawing);
        const std::vector<std::uint8_t>& pixels = part.pixels();
        rows.resize(pixels.size() / 4 * 3);
        for (std::size_t from = 0, to = 0; from < pixels.size(); from += 4, to += 3) {
            rows[to] = pixels[from];
            rows[to + 1] = pixels[from + 1];
            rows[to + 2] = pixels[from + 2];
        }
        if (!receive(rows, count)) return false;
    }
    return true;
}

std::string_view asText(const std::vector<std::uint8_t>& bytes) { return {reinterpret_cast<const char*>(bytes.data()), bytes.size()}; }

void writePpm(const Drawing& drawing, OutputFile& file) {
    file.write("P6\n" + std::to_string(drawing.width) + " " + std::to_string(drawing.height) + "\n255\n");
    paintRows(drawing, [&](const std::vector<std::uint8_t>& rows, int) {
        file.write(asText(rows));
        return file.good();
    });
}

#if defined(TRIG_PNG)

/// libpng reports errors by a jump. The functions that it can jump out of hold no objects that need a destructor.
struct PngWriter {
    png_structp png = nullptr;
    png_infop info = nullptr;
    char message[200] = "out of memory";

    static void onError(png_structp png, png_const_charp text) {
        auto* self = static_cast<PngWriter*>(png_get_error_ptr(png));
        std::snprintf(self->message, sizeof self->message, "%s", text);
        png_longjmp(png, 1);
    }
    static void onWarning(png_structp, png_const_charp) {}
    static void onData(png_structp png, png_bytep data, png_size_t size) {
        static_cast<OutputFile*>(png_get_io_ptr(png))->write({reinterpret_cast<const char*>(data), size});
    }
    static void onFlush(png_structp) {}

    bool begin(OutputFile& file, int width, int height) {
        png = png_create_write_struct(PNG_LIBPNG_VER_STRING, this, onError, onWarning);
        if (!png) return false;
        info = png_create_info_struct(png);
        if (!info) return false;
        if (setjmp(png_jmpbuf(png))) return false;
        png_set_write_fn(png, &file, onData, onFlush);
        png_set_IHDR(png, info, static_cast<png_uint_32>(width), static_cast<png_uint_32>(height), 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
                     PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
        png_set_sRGB(png, info, PNG_sRGB_INTENT_PERCEPTUAL);
        png_write_info(png, info);
        return true;
    }

    bool rows(const std::uint8_t* data, std::size_t length, int count) {
        if (setjmp(png_jmpbuf(png))) return false;
        for (int i = 0; i < count; ++i) png_write_row(png, data + static_cast<std::size_t>(i) * length);
        return true;
    }

    bool end() {
        if (setjmp(png_jmpbuf(png))) return false;
        png_write_end(png, info);
        return true;
    }

    ~PngWriter() {
        if (png) png_destroy_write_struct(&png, info ? &info : nullptr);
    }
};

bool writePng(const Drawing& drawing, OutputFile& file, std::string& error) {
    PngWriter writer;
    const std::size_t length = static_cast<std::size_t>(drawing.width) * 3;
    bool encoded = writer.begin(file, drawing.width, drawing.height);
    if (encoded) {
        paintRows(drawing, [&](const std::vector<std::uint8_t>& rows, int count) {
            encoded = writer.rows(rows.data(), length, count);
            return encoded && file.good();
        });
    }
    if (encoded && file.good()) encoded = writer.end();
    if (!encoded) error = writer.message;
    return encoded;
}

#else

bool writePng(const Drawing&, OutputFile&, std::string& error) {
    error = "this program was built without libpng";
    return false;
}

#endif

/// The parts of an SVG file.
class SvgWriter {
public:
    explicit SvgWriter(const Drawing& drawing) : drawing_(drawing) {}

    std::string run() {
        for (const Item& item : drawing_.items) std::visit([this](const auto& thing) { add(thing); }, item);
        const std::string width = std::to_string(drawing_.width), height = std::to_string(drawing_.height);
        std::string svg = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" + width + "\" height=\"" +
                          height + "\" viewBox=\"0 0 " + width + " " + height + "\">\n<title>Trigonometric functions</title>\n";
        if (!clips_.empty()) {
            svg += "<defs>\n";
            for (std::size_t i = 0; i < clips_.size(); ++i)
                svg += "<clipPath id=\"clip" + std::to_string(i + 1) + "\"><rect" + place(clips_[i]) + "/></clipPath>\n";
            svg += "</defs>\n";
        }
        svg += "<rect width=\"" + width + "\" height=\"" + height + "\"" + paint("fill", drawing_.background) + "/>\n";
        svg += "<g font-family=\"DejaVu Sans, Verdana, Arial, sans-serif\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n";
        return svg + body_ + "</g>\n</svg>\n";
    }

private:
    static std::string number(double value) {
        std::string text = formatFixed(value, 2);
        while (text.back() == '0') text.pop_back();
        if (text.back() == '.') text.pop_back();
        return text;
    }

    static std::string attribute(const char* name, double value) { return std::string(" ") + name + "=\"" + number(value) + "\""; }

    static std::string place(const Rect& r) {
        return attribute("x", r.x) + attribute("y", r.y) + attribute("width", r.width) + attribute("height", r.height);
    }

    static std::string paint(const std::string& name, Colour colour) {
        constexpr char digits[] = "0123456789abcdef";
        std::string text = " " + name + "=\"#";
        for (int channel : {colour.red, colour.green, colour.blue}) {
            text += digits[channel / 16];
            text += digits[channel % 16];
        }
        text += "\"";
        if (colour.alpha < 1) text += attribute((name + "-opacity").c_str(), colour.alpha);
        return text;
    }

    static std::string escaped(const std::string& text) {
        std::string result;
        for (char c : text) {
            if (c == '&')
                result += "&amp;";
            else if (c == '<')
                result += "&lt;";
            else if (c == '>')
                result += "&gt;";
            else
                result += c;
        }
        return result;
    }

    std::string clip(const Rect& r) {
        const Rect whole = drawing_.whole();
        if (r.holds(whole)) return "";
        const auto same = [&](const Rect& other) { return r.x == other.x && r.y == other.y && r.width == other.width && r.height == other.height; };
        auto found = std::find_if(clips_.begin(), clips_.end(), same);
        if (found == clips_.end()) found = clips_.insert(clips_.end(), r);
        return " clip-path=\"url(#clip" + std::to_string(found - clips_.begin() + 1) + ")\"";
    }

    void add(const Box& box) {
        const auto round = [](double value) { return std::nearbyint(value); };
        const double x = round(box.area.x), y = round(box.area.y);
        const Rect area{x, y, round(box.area.right()) - x, round(box.area.bottom()) - y};
        if (!area.empty()) body_ += "<rect" + place(area) + paint("fill", box.colour) + "/>\n";
    }

    void add(const Label& label) {
        if (label.text.empty()) return;
        // The width is fixed, because other programs use other fonts and the room for the text has been measured with ours.
        body_ += "<text" + attribute("x", label.x) + attribute("y", label.y) + attribute("font-size", label.size) +
                 attribute("textLength", textWidth(label.text, label.size)) + " lengthAdjust=\"spacingAndGlyphs\"" + paint("fill", label.colour) + ">" +
                 escaped(label.text) + "</text>\n";
    }

    void add(const Stroke& stroke) {
        if (stroke.clip.empty()) return;
        std::string path;
        std::string discs;
        for (const Line& line : stroke.lines) {
            if (line.size() == 1) {
                discs += "<circle" + attribute("cx", line[0].x) + attribute("cy", line[0].y) + attribute("r", stroke.width / 2) +
                         paint("fill", stroke.colour) + clip(stroke.clip) + "/>\n";
                continue;
            }
            for (std::size_t i = 0; i < line.size(); ++i)
                path += (i == 0 ? "M" : i == 1 ? "L" : " ") + number(line[i].x) + " " + number(line[i].y);
        }
        if (!path.empty()) {
            body_ += "<path d=\"" + path + "\" fill=\"none\"" + paint("stroke", stroke.colour) + attribute("stroke-width", stroke.width);
            if (stroke.dash > 0) body_ += attribute("stroke-dasharray", stroke.dash);
            body_ += clip(stroke.clip) + "/>\n";
        }
        body_ += discs;
    }

    const Drawing& drawing_;
    std::vector<Rect> clips_;
    std::string body_;
};

}  // namespace

bool canWritePng() {
#if defined(TRIG_PNG)
    return true;
#else
    return false;
#endif
}

std::optional<PictureFormat> formatNamed(std::string_view name) {
    std::string small(name);
    for (char& c : small)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (small == "png") return PictureFormat::Png;
    if (small == "svg") return PictureFormat::Svg;
    if (small == "ppm") return PictureFormat::Ppm;
    return std::nullopt;
}

std::string toSvg(const Drawing& drawing) { return SvgWriter(drawing).run(); }

bool writePicture(const Drawing& drawing, PictureFormat format, OutputFile& file, std::string& error) {
    if (format == PictureFormat::Png) return writePng(drawing, file, error);
    if (format == PictureFormat::Svg)
        file.write(toSvg(drawing));
    else
        writePpm(drawing, file);
    return true;
}

}  // namespace trig
