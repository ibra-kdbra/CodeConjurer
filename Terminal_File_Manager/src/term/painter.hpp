// Turns pictures into the bytes that make a terminal show them. Only what has changed is written.
#pragma once

#include <optional>
#include <string>

#include "term/canvas.hpp"

namespace term {

enum class ColorDepth { none, basic, extended };  // 0, 8 and 256 colours

class Painter {
public:
    explicit Painter(ColorDepth depth) : depth_(depth) {}

    // The control sequences that lead from the picture before to this one.
    std::string show(const Canvas& canvas);
    // The terminal may show anything now; the next picture is written completely.
    void forget() { shown_.reset(); }

private:
    std::string style_sequence(const Style& style) const;

    ColorDepth depth_;
    std::optional<Canvas> shown_;
};

}  // namespace term
