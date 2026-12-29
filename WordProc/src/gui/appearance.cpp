#include "appearance.h"

#include <QApplication>
#include <QStyle>
#include <QStyleFactory>

namespace wordproc {

namespace {

QPalette paletteOf(bool dark)
{
    const QColor window = dark ? QColor(0x2b, 0x2d, 0x30) : QColor(0xf0, 0xf0, 0xf0);
    const QColor base = dark ? QColor(0x1e, 0x1f, 0x22) : QColor(Qt::white);
    const QColor text = dark ? QColor(0xe6, 0xe6, 0xe6) : QColor(0x1a, 0x1a, 0x1a);
    const QColor weak = dark ? QColor(0x8c, 0x8c, 0x8c) : QColor(0x78, 0x78, 0x78);
    const QColor button = dark ? QColor(0x3a, 0x3d, 0x41) : QColor(0xf0, 0xf0, 0xf0);
    // Makes the shades for borders from the colour of the buttons.
    QPalette palette(button, window);

    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, base);
    palette.setColor(QPalette::AlternateBase, window);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::BrightText, Qt::white);
    palette.setColor(QPalette::ToolTipBase, base);
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::PlaceholderText, weak);
    palette.setColor(QPalette::Highlight, dark ? QColor(0x2f, 0x65, 0xb0) : QColor(0x2a, 0x6c, 0xc4));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::Link, dark ? QColor(0x7d, 0xb1, 0xff) : QColor(0x11, 0x55, 0xcc));
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        palette.setColor(QPalette::Disabled, role, weak);
    return palette;
}

} // namespace

Appearance::Appearance() : m_systemTheme(QApplication::style()->objectName()) {}

QStringList Appearance::themes()
{
    return QStyleFactory::keys();
}

QString Appearance::apply(const QString &theme, Settings::Mode mode)
{
    const bool known = themes().contains(theme, Qt::CaseInsensitive);
    const QString wanted = known ? theme : m_systemTheme;

    // A new style takes over the standard palette only if none has been set.
    QApplication::setPalette(QPalette());
    if (wanted.compare(m_current, Qt::CaseInsensitive) != 0) {
        if (QStyle *style = QStyleFactory::create(wanted))
            QApplication::setStyle(style);
        m_current = wanted;
    }
    if (mode != Settings::Mode::System)
        QApplication::setPalette(paletteOf(mode == Settings::Mode::Dark));
    return known ? theme : QString();
}

bool Appearance::isDark()
{
    return QApplication::palette().color(QPalette::Window).lightness() < 128;
}

} // namespace wordproc
