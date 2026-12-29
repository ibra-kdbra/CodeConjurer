// The connection between the pages, which know nothing about Qt, and Qt.
#pragma once

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QString>

#include "pages/page.hpp"
#include "pages/sketch.hpp"
#include "pages/theme.hpp"

namespace algo {

inline QColor colourOf(Colour colour) { return QColor(static_cast<QRgb>(colour | 0xFF000000u)); }
inline QString toQt(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<int>(text.size())); }
// For places that would take a text with < or & for HTML.
inline QString asRichText(const QString& text) { return "<span>" + text.toHtmlEscaped() + "</span>"; }
inline std::string fromQt(const QString& text) { return text.toUtf8().toStdString(); }

QPalette paletteOf(const Theme& theme);

QFont drawingFont(double size, bool bold);
// Width of a text in the drawing.
double measureText(const std::string& text);

// Paints the part of a sketch that lies in `visible`. `scale` is the size of one unit in pixels;
// texts that would be too small to read are left out.
void paintSketch(QPainter& painter, const Sketch& sketch, const Rect& visible, double scale);
// The whole sketch with two pixels for each unit, or fewer if the image would get too large.
QImage imageOf(const Sketch& sketch);

// Small letters for capital ones in all scripts, character by character, so that two different
// words stay different; and one form for characters that Unicode can write in several ways.
std::u32string foldWord(const std::u32string& word);

QIcon programIcon();

} // namespace algo
