#include "window/style.hpp"

#include <QFontMetricsF>
#include <QPixmap>
#include <algorithm>
#include <cmath>

namespace algo {

QPalette paletteOf(const Theme& theme) {
    const QColor window = colourOf(theme.window);
    QPalette palette(colourOf(theme.button), window);
    const auto set = [&](QPalette::ColorRole role, Colour colour) { palette.setColor(role, colourOf(colour)); };
    set(QPalette::Window, theme.window);
    set(QPalette::WindowText, theme.windowText);
    set(QPalette::Base, theme.field);
    set(QPalette::AlternateBase, theme.window);
    set(QPalette::Text, theme.fieldText);
    set(QPalette::PlaceholderText, theme.hint);
    set(QPalette::Button, theme.button);
    set(QPalette::ButtonText, theme.buttonText);
    set(QPalette::BrightText, theme.warning);
    set(QPalette::Highlight, theme.selection);
    set(QPalette::HighlightedText, theme.selectionText);
    set(QPalette::ToolTipBase, theme.field);
    set(QPalette::ToolTipText, theme.fieldText);
    set(QPalette::Link, theme.selection);
    set(QPalette::LinkVisited, theme.selection);
    for (const QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        palette.setColor(QPalette::Disabled, role, colourOf(theme.disabledText));
    return palette;
}

QFont drawingFont(double size, bool bold) {
    QFont font;
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(size))));
    font.setBold(bold);
    // Without hinting a text has the same shape at every zoom, so it always fits into its node.
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

double measureText(const std::string& text) {
    return QFontMetricsF(drawingFont(kFontSize, false)).horizontalAdvance(toQt(text));
}

void paintSketch(QPainter& painter, const Sketch& sketch, const Rect& visible, double scale) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    for (const SketchItem& item : sketch.items) {
        const Rect& a = item.area;
        if (std::max(a.left, a.right) < visible.left || std::min(a.left, a.right) > visible.right ||
            std::max(a.top, a.bottom) < visible.top || std::min(a.top, a.bottom) > visible.bottom)
            continue;
        const QRectF area(QPointF(a.left, a.top), QPointF(a.right, a.bottom));
        if (item.kind == SketchItem::Kind::Text) {
            if (item.fontSize * scale < 3) continue;
            painter.setFont(drawingFont(item.fontSize, item.bold));
            painter.setPen(colourOf(item.fill));
            painter.drawText(area, Qt::AlignCenter | Qt::TextDontClip, toQt(item.text));
            continue;
        }
        QPen pen(Qt::NoPen);
        if (item.strokeWidth > 0) {
            // A line has at least one pixel, or a tree with thousands of nodes would fade away.
            pen = QPen(colourOf(item.stroke), std::max(item.strokeWidth, 1 / scale));
            if (item.dash == Dash::Dashed) pen.setDashPattern({3, 2});
            if (item.dash == Dash::Dotted) pen.setDashPattern({1, 1});
            if (item.dash != Dash::Solid) pen.setCapStyle(Qt::FlatCap);
        }
        painter.setPen(pen);
        painter.setBrush(item.filled ? QBrush(colourOf(item.fill)) : QBrush(Qt::NoBrush));
        switch (item.kind) {
        case SketchItem::Kind::Box: painter.drawRoundedRect(area, item.radius, item.radius); break;
        case SketchItem::Kind::Ellipse: painter.drawEllipse(area); break;
        case SketchItem::Kind::Line: painter.drawLine(area.topLeft(), area.bottomRight()); break;
        case SketchItem::Kind::Triangle: {
            QPolygonF corners;
            for (const Point& corner : item.corners) corners << QPointF(corner.x, corner.y);
            painter.drawPolygon(corners);
            break;
        }
        case SketchItem::Kind::Text: break;
        }
    }
}

QImage imageOf(const Sketch& sketch) {
    constexpr double most = 12000;
    const double width = sketch.bounds.right - sketch.bounds.left;
    const double height = sketch.bounds.bottom - sketch.bounds.top;
    const double scale = std::min({2.0, most / width, most / height});
    QImage image(std::max(1, static_cast<int>(std::ceil(width * scale))), std::max(1, static_cast<int>(std::ceil(height * scale))),
                 QImage::Format_RGB32);
    if (image.isNull()) return image;
    image.fill(colourOf(sketch.background));
    QPainter painter(&image);
    painter.scale(scale, scale);
    painter.translate(-sketch.bounds.left, -sketch.bounds.top);
    paintSketch(painter, sketch, sketch.bounds, scale);
    return image;
}

std::u32string foldWord(const std::u32string& word) {
    const QString composed =
        QString::fromUcs4(word.data(), static_cast<int>(word.size())).normalized(QString::NormalizationForm_C);
    std::u32string folded;
    for (const uint character : composed.toUcs4()) folded += static_cast<char32_t>(QChar::toCaseFolded(character));
    const QString result =
        QString::fromUcs4(folded.data(), static_cast<int>(folded.size())).normalized(QString::NormalizationForm_C);
    folded.clear();
    for (const uint character : result.toUcs4()) folded += static_cast<char32_t>(character);
    return folded;
}

QIcon programIcon() {
    // A small tree.
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(0x1D, 0x3F, 0x66), 4));
    painter.drawLine(32, 16, 15, 46);
    painter.drawLine(32, 16, 49, 46);
    painter.setPen(QPen(QColor(0x1D, 0x3F, 0x66), 3));
    painter.setBrush(QColor(0xFF, 0xC9, 0x4D));
    painter.drawEllipse(QPointF(32, 16), 12, 12);
    painter.setBrush(QColor(0xCF, 0xE2, 0xF7));
    painter.drawEllipse(QPointF(15, 47), 12, 12);
    painter.drawEllipse(QPointF(49, 47), 12, 12);
    return QIcon(pixmap);
}

} // namespace algo
