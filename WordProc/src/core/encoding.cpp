#include "encoding.h"

#include <QRegularExpression>
#include <QtGlobal>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStringDecoder>
#else
#include <QTextCodec>
#endif

#include <optional>

namespace wordproc {

namespace {

// The characters 80 to 9F of Windows-1252. The five that are not defined stay control characters.
const ushort windows1252[32] = {
    0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160,
    0x2039, 0x0152, 0x008d, 0x017d, 0x008f, 0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022,
    0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178,
};

QString fromWindows1252(const QByteArray &data)
{
    QString text = QString::fromLatin1(data);
    for (QChar &c : text)
        if (c.unicode() >= 0x80 && c.unicode() < 0xa0)
            c = QChar(windows1252[c.unicode() - 0x80]);
    return text;
}

// Nothing if a byte does not fit or if the encoding is not known.
std::optional<QString> decodeStrictly(const QByteArray &data, const char *encoding, bool *known)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QStringDecoder decoder(encoding, QStringDecoder::Flag::Stateless);
    *known = decoder.isValid();
    if (!*known)
        return std::nullopt;
    const QString text = decoder.decode(data);
    if (decoder.hasError())
        return std::nullopt;
    return text;
#else
    QTextCodec *codec = QTextCodec::codecForName(encoding);
    *known = codec != nullptr;
    if (!codec)
        return std::nullopt;
    QTextCodec::ConverterState state(QTextCodec::IgnoreHeader);
    const QString text = codec->toUnicode(data.constData(), data.size(), &state);
    if (state.invalidChars > 0 || state.remainingChars > 0)
        return std::nullopt;
    return text;
#endif
}

std::optional<QString> decodeUtf8(const QByteArray &data)
{
    bool known;
    return decodeStrictly(data, "UTF-8", &known);
}

// Whether there are more characters of UTF-8 behind ASCII than bytes that fit nowhere. In other
// encodings such sequences are very rare, so this is a text in UTF-8 with some damage.
bool isMostlyUtf8(const QByteArray &data)
{
    qint64 good = 0, bad = 0;
    for (int i = 0; i < data.size(); i++) {
        const uchar c = uchar(data[i]);
        if (c < 0x80)
            continue;
        const int more = c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : 0;
        int found = 0;
        while (found < more && i + 1 + found < data.size() && (uchar(data[i + 1 + found]) & 0xc0) == 0x80)
            found++;
        if (more > 0 && found == more) {
            good++;
            i += more;
        } else {
            bad++;
        }
    }
    return good > bad;
}

bool decodeByMark(const QByteArray &data, DecodedText &result)
{
    static const struct {
        QByteArray mark;
        const char *encoding;
    } marks[] = {
        {QByteArray("\xff\xfe\0\0", 4), "UTF-32LE"}, {QByteArray("\0\0\xfe\xff", 4), "UTF-32BE"},
        {"\xef\xbb\xbf", "UTF-8"},                   {"\xff\xfe", "UTF-16LE"},
        {"\xfe\xff", "UTF-16BE"},
    };

    for (const auto &m : marks) {
        if (!data.startsWith(m.mark))
            continue;
        bool known;
        const QByteArray rest = data.mid(m.mark.size());
        result.byteOrderMark = true;
        result.encoding = QString::fromLatin1(m.encoding);
        const std::optional<QString> text = decodeStrictly(rest, m.encoding, &known);
        if (text) {
            result.text = *text;
        } else {
            // Broken characters become replacement characters; the rest is still readable.
            result.damaged = true;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            result.text = QStringDecoder(m.encoding, QStringDecoder::Flag::Stateless).decode(rest);
#else
            QTextCodec::ConverterState state(QTextCodec::IgnoreHeader);
            result.text = QTextCodec::codecForName(m.encoding)
                              ->toUnicode(rest.constData(), rest.size(), &state);
#endif
        }
        return true;
    }
    return false;
}

} // namespace

DecodedText decodeText(const QByteArray &data)
{
    DecodedText result;

    if (decodeByMark(data, result))
        return result;
    if (const std::optional<QString> text = decodeUtf8(data)) {
        result.text = *text;
        result.encoding = QStringLiteral("UTF-8");
    } else if (isMostlyUtf8(data)) {
        result.text = QString::fromUtf8(data);
        result.encoding = QStringLiteral("UTF-8");
        result.damaged = true;
    } else {
        result.text = fromWindows1252(data);
        result.encoding = QStringLiteral("Windows-1252");
    }
    return result;
}

DecodedText decodeHtml(const QByteArray &data)
{
    static const QRegularExpression declaration(
        QStringLiteral("<meta[^>]*?charset\\s*=\\s*[\"']?\\s*([A-Za-z0-9._:-]+)|"
                       "^\\s*<\\?xml[^>]*?encoding\\s*=\\s*[\"']([A-Za-z0-9._:-]+)"),
        QRegularExpression::CaseInsensitiveOption);
    DecodedText result;

    if (decodeByMark(data, result))
        return result;
    const auto match = declaration.match(QString::fromLatin1(data.left(8192)));
    if (match.hasMatch()) {
        const QString name = match.captured(match.lastCapturedIndex()).toLower();
        const bool latin = name == QLatin1String("iso-8859-1") || name == QLatin1String("latin1") ||
                           name == QLatin1String("us-ascii") || name == QLatin1String("ascii") ||
                           name == QLatin1String("windows-1252") || name == QLatin1String("cp1252");
        // A file that can be searched for this declaration byte by byte is not UTF-16.
        if (latin && !decodeUtf8(data)) {
            // Browsers read all of these as Windows-1252, and so do the authors.
            result.text = fromWindows1252(data);
            result.encoding = QStringLiteral("Windows-1252");
            return result;
        }
        if (!latin && !name.startsWith(QLatin1String("utf"))) {
            bool known;
            const std::optional<QString> text =
                decodeStrictly(data, name.toLatin1().constData(), &known);
            if (text) {
                result.text = *text;
                result.encoding = name;
                return result;
            }
            if (!known)
                result.unknownEncoding = name;
        }
    }
    const QString unknown = result.unknownEncoding;
    result = decodeText(data);
    result.unknownEncoding = unknown;
    return result;
}

QString lineEndText(LineEnd end)
{
    return end == LineEnd::Lf ? QStringLiteral("\n")
         : end == LineEnd::Cr ? QStringLiteral("\r")
                              : QStringLiteral("\r\n");
}

LineEnd unifyLineEnds(QString &text)
{
    const auto pairs = text.count(QLatin1String("\r\n"));
    const auto lf = text.count(QLatin1Char('\n')) - pairs;
    const auto cr = text.count(QLatin1Char('\r')) - pairs;

    if (pairs)
        text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    if (cr)
        text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (pairs > lf && pairs >= cr)
        return LineEnd::CrLf;
    return cr > lf ? LineEnd::Cr : LineEnd::Lf;
}

QString withoutControls(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (int i = 0; i < text.size(); i++) {
        const QChar c = text[i];
        if (c.isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate()) {
            out += c;
            out += text[++i];
        } else if (c.isSurrogate() || c.unicode() >= 0xfffe ||
                   (c.unicode() >= 0xfdd0 && c.unicode() <= 0xfdef)) {
            out += QChar(QChar::ReplacementCharacter);
        } else if (c.unicode() >= 0x20 || c == QLatin1Char('\t') || c == QLatin1Char('\n')) {
            if (c.unicode() < 0x7f || c.unicode() > 0x9f)
                out += c;
        }
    }
    return out;
}

} // namespace wordproc
