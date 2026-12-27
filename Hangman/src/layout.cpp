#include "layout.h"

#include "letters.h"

#include <algorithm>
#include <cmath>

namespace hangman {
namespace {

constexpr float kLinePitch = 1.9f;
constexpr double kLongestEnlarged = 4096; // pixels of a side that is longer than the one of the window

// The largest size for which fits(size) holds. The answer does not have to be exact, so a few halvings are enough.
template <typename Fits> float largestSize(float largest, Fits fits) {
    if (fits(largest)) {
        return largest;
    }
    float good = 0;
    float bad = largest;
    for (int i = 0; i < 14; ++i) {
        const float middle = (good + bad) / 2;
        (fits(middle) ? good : bad) = middle;
    }
    return good;
}

// Start and end of each line of cells. Blanks at the end of a line belong to no line.
std::vector<std::pair<std::size_t, std::size_t>> breakCells(const std::vector<Cell>& cells, std::size_t perLine) {
    std::vector<std::pair<std::size_t, std::size_t>> lines;
    std::size_t start = 0;
    while (start < cells.size()) {
        std::size_t end = cells.size();
        if (end - start > perLine) {
            end = 0;
            for (std::size_t i = start; i <= start + perLine; ++i) {
                if (cells[i].shown == U" ") {
                    end = i;
                }
            }
            if (end <= start) {
                return {}; // a part of the word is longer than the line
            }
        }
        lines.emplace_back(start, end);
        start = end;
        while (start < cells.size() && cells[start].shown == U" ") {
            ++start;
        }
    }
    return lines;
}

void arrangeWord(Layout& layout, const std::vector<Cell>& cells, float largest) {
    const Box& area = layout.word;
    const auto perLine = [&](float size) {
        return static_cast<std::size_t>(std::max(1.0f, std::floor(area.width / (size * kCellWidth))));
    };
    layout.wordSize = largestSize(largest, [&](float size) {
        const auto lines = breakCells(cells, perLine(size));
        return !lines.empty() && static_cast<float>(lines.size()) * size * kCellHeight <= area.height;
    });
    const float cellWidth = layout.wordSize * kCellWidth;
    const float cellHeight = layout.wordSize * kCellHeight;
    const auto lines = breakCells(cells, perLine(layout.wordSize));
    layout.cells.assign(cells.size(), Box{area.centre().x, area.centre().y, 0, 0});
    float y = area.centre().y - static_cast<float>(lines.size()) * cellHeight / 2;
    for (const auto& [start, end] : lines) {
        float x = area.centre().x - static_cast<float>(end - start) * cellWidth / 2;
        for (std::size_t i = start; i < end; ++i, x += cellWidth) {
            layout.cells[i] = {x, y, cellWidth, cellHeight};
        }
        y += cellHeight;
    }
}

// The width of the longest word for letters of size 1.
float widestWord(std::u32string_view text) {
    float widest = 0;
    while (!text.empty()) {
        const std::u32string_view word = text.substr(0, text.find(U' '));
        widest = std::max(widest, textWidth(word, 1));
        text.remove_prefix(std::min(text.size(), word.size() + 1));
    }
    return widest;
}

std::vector<Box> arrangeKeys(const Box& area, std::size_t count) {
    std::size_t bestColumns = 1;
    float bestSide = 0;
    for (std::size_t columns = 1; columns <= count; ++columns) {
        const std::size_t rows = (count + columns - 1) / columns;
        const float side = std::min(area.width / static_cast<float>(columns), area.height / static_cast<float>(rows));
        if (side > bestSide) {
            bestSide = side;
            bestColumns = columns;
        }
    }
    std::vector<Box> keys;
    const std::size_t rows = (count + bestColumns - 1) / bestColumns;
    const float left = area.centre().x - bestSide * static_cast<float>(bestColumns) / 2;
    const float top = area.centre().y - bestSide * static_cast<float>(rows) / 2;
    const float gap = bestSide * 0.1f;
    for (std::size_t i = 0; i < count; ++i) {
        keys.push_back({left + bestSide * static_cast<float>(i % bestColumns) + gap / 2,
                        top + bestSide * static_cast<float>(i / bestColumns) + gap / 2, bestSide - gap, bestSide - gap});
    }
    return keys;
}

} // namespace

std::vector<std::u32string> wrapText(std::u32string_view text, float width, float size) {
    std::vector<std::u32string> lines;
    std::u32string line;
    float lineWidth = 0;
    const float blank = textWidth(U" ", size);
    const auto finishLine = [&] {
        lines.push_back(std::move(line));
        line.clear();
        lineWidth = 0;
    };
    while (!text.empty()) {
        if (text.front() == U' ') {
            text.remove_prefix(1);
            continue;
        }
        const std::u32string_view word = text.substr(0, text.find(U' '));
        text.remove_prefix(word.size());
        const float wordWidth = textWidth(word, size);
        if (!line.empty() && lineWidth + blank + wordWidth <= width) {
            line += U' ';
            lineWidth += blank;
        } else if (!line.empty()) {
            finishLine();
        }
        if (wordWidth <= width) {
            line += word;
            lineWidth += wordWidth;
            continue;
        }
        for (char32_t c : word) {
            const float letter = glyphFor(c).advance * size;
            if (!line.empty() && lineWidth + letter > width) {
                finishLine();
            }
            line += c;
            lineWidth += letter;
        }
    }
    if (!line.empty()) {
        finishLine();
    }
    return lines;
}

TextBlock fitText(std::u32string_view text, const Box& box, float largest, Align align, bool mayWrap) {
    TextBlock block;
    block.box = box;
    const auto linesFor = [&](float size) {
        return mayWrap ? wrapText(text, box.width, size) : std::vector<std::u32string>{std::u32string(text)};
    };
    const auto heightOf = [](std::size_t lines, float size) {
        return ((static_cast<float>(lines) - 1) * kLinePitch + kAbove + kBelow) * size;
    };
    const auto fits = [&](float size) {
        const auto lines = linesFor(size);
        return heightOf(std::max<std::size_t>(lines.size(), 1), size) <= box.height &&
               std::all_of(lines.begin(), lines.end(),
                           [&](const std::u32string& line) { return textWidth(line, size) <= box.width * 1.0001f; });
    };
    block.size = largestSize(largest, fits);
    if (mayWrap) {
        // Smaller letters are better than a word that is broken in the middle, but only down to a point.
        const float widest = widestWord(text);
        const float unbroken = largestSize(block.size, [&](float size) { return widest * size <= box.width && fits(size); });
        if (unbroken >= block.size * 0.6f) {
            block.size = unbroken;
        }
    }
    const auto lines = linesFor(block.size);
    float y = box.centre().y - heightOf(std::max<std::size_t>(lines.size(), 1), block.size) / 2 + kAbove * block.size;
    for (const std::u32string& line : lines) {
        const float free = box.width - textWidth(line, block.size);
        const float x = box.x + (align == Align::Left ? 0 : align == Align::Centre ? free / 2 : free);
        block.lines.push_back({line, {x, y}});
        y += kLinePitch * block.size;
    }
    return block;
}

std::pair<int, int> pictureSize(int windowWidth, int windowHeight) {
    const int width = std::max(windowWidth, 1);
    const int height = std::max(windowHeight, 1);
    const double enlarge =
        std::max({1.0, static_cast<double>(kSmallestWidth) / width, static_cast<double>(kSmallestHeight) / height});
    const auto side = [enlarge](int length) {
        return static_cast<int>(std::lround(std::min(length * enlarge, std::max<double>(length, kLongestEnlarged))));
    };
    return {side(width), side(height)};
}

Layout arrange(const ScreenText& text, int width, int height) {
    const auto w = static_cast<float>(width);
    const auto h = static_cast<float>(height);
    const float unit = std::min(w / kSmallestWidth, h / kSmallestHeight);
    const float margin = 10 * unit;
    const float inner = w - 2 * margin;

    Layout layout;
    layout.window = {0, 0, w, h};
    float y = margin;
    const float rowHeight = 21 * unit;
    const float countersWidth = (inner - margin) * 0.62f;
    layout.counters =
        fitText(text.counters, {margin, y, countersWidth, rowHeight}, 9.5f * unit, Align::Left, false);
    layout.source = fitText(text.source, {margin + countersWidth + margin, y, inner - margin - countersWidth, rowHeight},
                            9.5f * unit, Align::Right, false);
    y += rowHeight + margin / 2;

    layout.word = {margin, y, inner, h * 0.22f};
    arrangeWord(layout, text.cells, 60 * unit);
    y += layout.word.height + margin / 4;
    layout.count = fitText(text.count, {margin, y, inner, rowHeight}, 9.5f * unit, Align::Centre, false);
    y += rowHeight + margin / 2;

    const float buttonHeight = 28 * unit;
    const float buttonsTop = h - margin - buttonHeight;
    if (!text.buttons.empty()) {
        const auto count = static_cast<float>(text.buttons.size());
        const float buttonWidth = (inner - (count - 1) * margin) / count;
        const float padding = 5 * unit;
        float size = 9 * unit;
        for (const std::u32string& label : text.buttons) {
            const Box place{0, 0, buttonWidth - 2 * padding, buttonHeight};
            size = std::min(size, fitText(label, place, size, Align::Centre, false).size);
        }
        float x = margin;
        for (const std::u32string& label : text.buttons) {
            layout.buttons.push_back(fitText(label, {x, buttonsTop, buttonWidth, buttonHeight}, size, Align::Centre, false));
            x += buttonWidth + margin;
        }
    }

    const float middle = buttonsTop - margin - y;
    const float leftWidth = (inner - margin) * 0.64f;
    layout.picture = {margin + leftWidth + margin, y, inner - margin - leftWidth, middle};
    const float hintHeight = middle * 0.4f;
    layout.hint = fitText(text.hint, {margin, y, leftWidth, hintHeight}, 13 * unit, Align::Left, true);
    y += hintHeight + margin / 4;
    layout.message = fitText(text.message, {margin, y, leftWidth, rowHeight}, 9.5f * unit, Align::Left, false);
    y += rowHeight + margin / 4;
    layout.keyArea = {margin, y, leftWidth, buttonsTop - margin - y};

    if (text.panel.empty()) {
        layout.keys = arrangeKeys(layout.keyArea, text.keys.size());
        return layout;
    }
    float weights = 0;
    for (const PanelRow& row : text.panel) {
        weights += row.weight;
    }
    const Box panel = layout.keyArea.shrunk(6 * unit);
    float rowTop = panel.y;
    for (const PanelRow& row : text.panel) {
        const Box place{panel.x, rowTop, panel.width, panel.height * row.weight / weights};
        // The line for the whole word has a frame, and its text must not touch it.
        const float padding = 8 * unit;
        const Box inside{place.x + padding, place.y, place.width - 2 * padding, place.height};
        layout.panel.push_back(fitText(row.text, inside, 22 * unit, Align::Centre, false));
        layout.panel.back().box = place;
        rowTop += place.height;
    }
    return layout;
}

HelpLayout arrangeHelp(std::u32string_view title, const std::vector<HelpRow>& rows, int width, int height) {
    const auto w = static_cast<float>(width);
    const auto h = static_cast<float>(height);
    const float unit = std::min(w / kSmallestWidth, h / kSmallestHeight);
    const float margin = 20 * unit;
    const float rowHeight = (h - 2 * margin) / (static_cast<float>(rows.size()) + 2);
    const float keyWidth = (w - 2 * margin) * 0.26f;
    const float textWidthLeft = w - 3 * margin - keyWidth;

    HelpLayout layout;
    layout.title = fitText(title, {margin, margin, w - 2 * margin, rowHeight * 1.6f}, 16 * unit, Align::Left, false);
    float size = 11 * unit;
    for (const auto& [key, meaning] : rows) {
        size = std::min(size, fitText(key, {0, 0, keyWidth, rowHeight}, size, Align::Left, false).size);
        size = std::min(size, fitText(meaning, {0, 0, textWidthLeft, rowHeight}, size, Align::Left, false).size);
    }
    float y = margin + rowHeight * 2;
    for (const auto& [key, meaning] : rows) {
        layout.rows.emplace_back(
            fitText(key, {margin, y, keyWidth, rowHeight}, size, Align::Left, false),
            fitText(meaning, {2 * margin + keyWidth, y, textWidthLeft, rowHeight}, size, Align::Left, false));
        y += rowHeight;
    }
    return layout;
}

} // namespace hangman
