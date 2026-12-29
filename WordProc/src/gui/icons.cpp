#include "icons.h"

#include <QApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>

namespace wordproc {

namespace {

// All pictures are drawn on a square of 24 by 24.
void drawLetter(QPainter &p, const QString &letter, bool bold, bool italic, const QRectF &place)
{
    QFont font = QApplication::font();
    font.setPixelSize(20);
    font.setBold(bold);
    font.setItalic(italic);
    QPainterPath path;
    path.addText(0, 0, font, letter);
    const QRectF box = path.boundingRect();
    if (box.isEmpty())
        return;
    const double scale = qMin(place.width() / box.width(), place.height() / box.height());
    p.save();
    p.translate(place.center());
    p.scale(scale, scale);
    p.translate(-box.center());
    p.fillPath(path, p.pen().color());
    p.restore();
}

void drawLines(QPainter &p, std::initializer_list<QPointF> points)
{
    p.drawPolyline(QPolygonF(QVector<QPointF>(points)));
}

void drawPage(QPainter &p, const QRectF &r)
{
    const double fold = r.width() * 0.35;
    drawLines(p, {{r.right() - fold, r.top()}, {r.left(), r.top()}, {r.left(), r.bottom()},
                  {r.right(), r.bottom()}, {r.right(), r.top() + fold},
                  {r.right() - fold, r.top()}, {r.right() - fold, r.top() + fold},
                  {r.right(), r.top() + fold}});
}

// Four lines of text; the numbers are where each one begins and ends.
void drawText(QPainter &p, std::initializer_list<std::pair<double, double>> lines)
{
    double y = 5;
    for (const auto &line : lines) {
        p.drawLine(QPointF(line.first, y), QPointF(line.second, y));
        y += 4.7;
    }
}

void drawArrow(QPainter &p, QPointF from, QPointF to, double size)
{
    QLineF line(to, from);
    p.drawLine(from, to);
    for (int side : {-1, 1}) {
        QLineF wing = line;
        wing.setLength(size);
        wing.setAngle(line.angle() + side * 40);
        p.drawLine(wing);
    }
}

void drawTurn(QPainter &p, bool back)
{
    p.save();
    if (!back) {
        p.translate(24, 0);
        p.scale(-1, 1);
    }
    QPainterPath path(QPointF(4, 9));
    path.lineTo(14, 9);
    path.arcTo(QRectF(9, 9, 11, 10), 90, -180);
    path.lineTo(8, 19);
    p.drawPath(path);
    drawLines(p, {{8.5, 4.5}, {4, 9}, {8.5, 13.5}});
    p.restore();
}

void draw(QPainter &p, Icon which)
{
    const QColor ink = p.pen().color();

    switch (which) {
    case Icon::New:
        drawPage(p, QRectF(5, 3, 14, 18));
        break;
    case Icon::Open:
        drawLines(p, {{3, 19}, {3, 5}, {9, 5}, {11, 8}, {19, 8}, {19, 11}});
        drawLines(p, {{3, 19}, {6.5, 11}, {22, 11}, {18.5, 19}, {3, 19}});
        break;
    case Icon::Save:
        drawLines(p, {{4, 4}, {17, 4}, {20, 7}, {20, 20}, {4, 20}, {4, 4}});
        p.drawRect(QRectF(8, 4, 8, 5));
        p.drawRect(QRectF(7, 13, 10, 7));
        break;
    case Icon::Print:
        p.drawRect(QRectF(7, 3, 10, 5));
        drawLines(p, {{7, 17}, {3, 17}, {3, 8}, {21, 8}, {21, 17}, {17, 17}});
        p.drawRect(QRectF(7, 13, 10, 8));
        break;
    case Icon::Preview:
        drawPage(p, QRectF(3, 3, 12, 17));
        p.drawEllipse(QRectF(11, 11, 7, 7));
        p.drawLine(QPointF(17.2, 17.2), QPointF(21, 21));
        break;
    case Icon::Undo:
    case Icon::Redo:
        drawTurn(p, which == Icon::Undo);
        break;
    case Icon::Cut:
        p.drawEllipse(QRectF(4, 15, 5.5, 5.5));
        p.drawEllipse(QRectF(14.5, 15, 5.5, 5.5));
        p.drawLine(QPointF(8.3, 15.6), QPointF(17, 3.5));
        p.drawLine(QPointF(15.7, 15.6), QPointF(7, 3.5));
        break;
    case Icon::Copy:
        drawPage(p, QRectF(4, 3, 10, 13));
        drawLines(p, {{16.5, 8}, {20, 8}, {20, 21}, {10, 21}, {10, 18.5}});
        break;
    case Icon::Paste:
        drawLines(p, {{8, 5}, {4, 5}, {4, 21}, {20, 21}, {20, 5}, {16, 5}});
        p.drawRect(QRectF(8, 3, 8, 4));
        p.drawLine(QPointF(8, 12), QPointF(16, 12));
        p.drawLine(QPointF(8, 16), QPointF(16, 16));
        break;
    case Icon::Find:
        p.drawEllipse(QRectF(4, 4, 11, 11));
        p.drawLine(QPointF(13.6, 13.6), QPointF(20, 20));
        break;
    case Icon::Replace:
        drawArrow(p, {4, 8}, {20, 8}, 6);
        drawArrow(p, {20, 16}, {4, 16}, 6);
        break;
    case Icon::Bold:
        drawLetter(p, QStringLiteral("B"), true, false, QRectF(5, 4, 14, 16));
        break;
    case Icon::Italic:
        drawLetter(p, QStringLiteral("I"), false, true, QRectF(5, 4, 14, 16));
        break;
    case Icon::Underline:
        drawLetter(p, QStringLiteral("U"), false, false, QRectF(5, 3, 14, 14));
        p.drawLine(QPointF(5, 21), QPointF(19, 21));
        break;
    case Icon::StrikeOut:
        drawLetter(p, QStringLiteral("S"), false, false, QRectF(5, 4, 14, 16));
        p.drawLine(QPointF(3, 12), QPointF(21, 12));
        break;
    case Icon::TextColour:
        drawLetter(p, QStringLiteral("A"), false, false, QRectF(5, 3, 14, 13));
        p.fillRect(QRectF(3, 18.5, 18, 3.5), ink);
        break;
    case Icon::Highlight:
        drawLines(p, {{9, 16}, {6, 13}, {16, 3}, {20, 7}, {11, 16}, {5, 16}, {8, 13}});
        p.fillRect(QRectF(3, 18.5, 18, 3.5), ink);
        break;
    case Icon::AlignLeft:
        drawText(p, {{3, 21}, {3, 14}, {3, 21}, {3, 14}});
        break;
    case Icon::AlignCentre:
        drawText(p, {{3, 21}, {6.5, 17.5}, {3, 21}, {6.5, 17.5}});
        break;
    case Icon::AlignRight:
        drawText(p, {{3, 21}, {10, 21}, {3, 21}, {10, 21}});
        break;
    case Icon::Justify:
        drawText(p, {{3, 21}, {3, 21}, {3, 21}, {3, 21}});
        break;
    case Icon::Bullets:
    case Icon::Numbers:
        for (int i = 0; i < 3; i++) {
            const double y = 5 + 7 * i;
            p.drawLine(QPointF(10, y), QPointF(21, y));
            if (which == Icon::Bullets)
                p.fillRect(QRectF(3, y - 1.8, 3.6, 3.6), ink);
            else
                drawLetter(p, QString::number(i + 1), false, false, QRectF(2.5, y - 3, 5, 6));
        }
        break;
    case Icon::Indent:
    case Icon::Outdent:
        p.drawLine(QPointF(3, 4), QPointF(21, 4));
        p.drawLine(QPointF(12, 9.3), QPointF(21, 9.3));
        p.drawLine(QPointF(12, 14.6), QPointF(21, 14.6));
        p.drawLine(QPointF(3, 20), QPointF(21, 20));
        if (which == Icon::Indent)
            drawLines(p, {{4, 8.5}, {8, 12}, {4, 15.5}});
        else
            drawLines(p, {{8, 8.5}, {4, 12}, {8, 15.5}});
        break;
    case Icon::Link:
        p.save();
        p.translate(12, 12);
        p.rotate(-45);
        p.drawRoundedRect(QRectF(-10.5, -3.5, 12, 7), 3.5, 3.5);
        p.drawRoundedRect(QRectF(-1.5, -3.5, 12, 7), 3.5, 3.5);
        p.restore();
        break;
    case Icon::Table:
        p.drawRect(QRectF(3, 4, 18, 16));
        p.drawLine(QPointF(3, 9.3), QPointF(21, 9.3));
        p.drawLine(QPointF(3, 14.6), QPointF(21, 14.6));
        p.drawLine(QPointF(12, 4), QPointF(12, 20));
        break;
    case Icon::Picture:
        p.drawRect(QRectF(3, 4, 18, 16));
        drawLines(p, {{3, 17}, {9, 10}, {13, 15}, {16, 12}, {21, 17}});
        p.drawEllipse(QRectF(14, 6.5, 3, 3));
        break;
    case Icon::Previous:
        drawArrow(p, {12, 20}, {12, 4}, 9);
        break;
    case Icon::Next:
        drawArrow(p, {12, 4}, {12, 20}, 9);
        break;
    case Icon::Close:
        p.drawLine(QPointF(5, 5), QPointF(19, 19));
        p.drawLine(QPointF(19, 5), QPointF(5, 19));
        break;
    }
}

class Engine : public QIconEngine
{
public:
    explicit Engine(Icon which) : m_which(which) {}

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        const QPalette palette = QApplication::palette();
        const QColor ink = mode == QIcon::Disabled
                               ? palette.color(QPalette::Disabled, QPalette::ButtonText)
                           : mode == QIcon::Selected ? palette.color(QPalette::HighlightedText)
                                                     : palette.color(QPalette::ButtonText);
        const double size = qMin(rect.width(), rect.height());
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(rect.center() + QPointF(0.5, 0.5));
        painter->scale(size / 24, size / 24);
        painter->translate(-12, -12);
        painter->setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        draw(*painter, m_which);
        painter->restore();
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pixmap(size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        paint(&painter, QRect(QPoint(0, 0), size), mode, state);
        return pixmap;
    }

    QIconEngine *clone() const override { return new Engine(m_which); }

private:
    Icon m_which;
};

} // namespace

QIcon icon(Icon which)
{
    return QIcon(new Engine(which));
}

QIcon programIcon()
{
    QIcon result;
    for (int size : {16, 32, 48, 128}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(size / 24.0, size / 24.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x1f, 0x4e, 0x8c));
        p.drawRoundedRect(QRectF(3, 1, 18, 22), 2, 2);
        p.setPen(QPen(Qt::white, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        drawLines(p, {{6.5, 6}, {9, 13}, {12, 7}, {15, 13}, {17.5, 6}});
        p.drawLine(QPointF(6.5, 16.5), QPointF(17.5, 16.5));
        p.drawLine(QPointF(6.5, 19.7), QPointF(13.5, 19.7));
        result.addPixmap(pixmap);
    }
    return result;
}

} // namespace wordproc
