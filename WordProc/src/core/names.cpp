#include "names.h"

#include <QDir>

namespace wordproc {

namespace {

QString visible(const QString &text)
{
    QString out = text;
    for (QChar &c : out) {
        const ushort u = c.unicode();
        const bool direction = (u >= 0x200e && u <= 0x200f) || (u >= 0x202a && u <= 0x202e) ||
                               (u >= 0x2066 && u <= 0x2069) || u == 0x061c;
        if (u < 0x20 || (u >= 0x7f && u < 0xa0) || u == 0x2028 || u == 0x2029 || direction)
            c = QChar(QChar::ReplacementCharacter);
    }
    return out;
}

} // namespace

QString shownName(const QString &name, int longest)
{
    const QString text = visible(name);
    if (text.size() <= longest)
        return text;
    // Never one half of a character that needs two units.
    qsizetype front = longest * 2 / 3, back = longest - front - 1;
    if (text[int(front)].isLowSurrogate())
        front--;
    if (text[int(text.size() - back)].isLowSurrogate())
        back--;
    return text.left(int(front)) + QChar(0x2026) + text.right(int(back));
}

QString shownPath(const QString &path)
{
    return visible(QDir::toNativeSeparators(path));
}

QString forMenu(const QString &text)
{
    return QString(text).replace(QLatin1Char('&'), QLatin1String("&&"));
}

QString forTitle(const QString &text)
{
    return QString(text).replace(QLatin1String("[*]"), QLatin1String("[*][*]"));
}

} // namespace wordproc
