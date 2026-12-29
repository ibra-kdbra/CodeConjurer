#include "format.h"

#include "i18n.h"
#include "zip.h"

#include <QFileInfo>

namespace wordproc {

namespace {

struct Info {
    Format format;
    const char *key;
    const char *name;
    const char *extensions; // separated by spaces
};

const QList<Info> &infos()
{
    static const QList<Info> list = {
        {Format::Odt, "odt", QT_TRANSLATE_NOOP("WordProc", "OpenDocument text"), "odt"},
        {Format::Html, "html", QT_TRANSLATE_NOOP("WordProc", "Web page"), "html htm"},
        {Format::Markdown, "md", QT_TRANSLATE_NOOP("WordProc", "Markdown"), "md markdown"},
        {Format::Text, "txt", QT_TRANSLATE_NOOP("WordProc", "Plain text"), "txt asc ascii"},
        {Format::Pdf, "pdf", QT_TRANSLATE_NOOP("WordProc", "PDF"), "pdf"},
    };
    return list;
}

const Info &info(Format format)
{
    return infos().at(static_cast<int>(format));
}

Content refused(const char *description)
{
    return {Content::Refused, Format::Text, i18n(description)};
}

struct Signature {
    QByteArray start;
    const char *description;
};

const QList<Signature> &signatures()
{
    static const QList<Signature> list = {
        {QByteArray::fromHex("d0cf11e0a1b11ae1"),
         QT_TRANSLATE_NOOP("WordProc", "an old Microsoft Office document (.doc, .xls or .ppt)")},
        {"%PDF-", QT_TRANSLATE_NOOP("WordProc", "a PDF document")},
        {"{\\rtf", QT_TRANSLATE_NOOP("WordProc", "an RTF document")},
        {"%!PS", QT_TRANSLATE_NOOP("WordProc", "a PostScript document")},
        {QByteArray::fromHex("89504e470d0a1a0a"), QT_TRANSLATE_NOOP("WordProc", "a picture")},
        {QByteArray::fromHex("ffd8ff"), QT_TRANSLATE_NOOP("WordProc", "a picture")},
        {"GIF87a", QT_TRANSLATE_NOOP("WordProc", "a picture")},
        {"GIF89a", QT_TRANSLATE_NOOP("WordProc", "a picture")},
        {QByteArray::fromHex("49492a00"), QT_TRANSLATE_NOOP("WordProc", "a picture")},
        {QByteArray::fromHex("4d4d002a"), QT_TRANSLATE_NOOP("WordProc", "a picture")},
        {QByteArray::fromHex("7f454c46"), QT_TRANSLATE_NOOP("WordProc", "a program")},
        {QByteArray::fromHex("1f8b08"), QT_TRANSLATE_NOOP("WordProc", "a compressed file")},
        {QByteArray::fromHex("377abcaf271c"), QT_TRANSLATE_NOOP("WordProc", "a compressed file")},
        {QByteArray::fromHex("fd377a585a00"), QT_TRANSLATE_NOOP("WordProc", "a compressed file")},
        {"Rar!\x1a\x07", QT_TRANSLATE_NOOP("WordProc", "a compressed file")},
        {"BZh", QT_TRANSLATE_NOOP("WordProc", "a compressed file")},
    };
    return list;
}

Content examineZip(const QByteArray &data)
{
    ZipReader zip(data);
    const QByteArray type = zip.read(QStringLiteral("mimetype"), 200);

    if (type.startsWith("application/vnd.oasis.opendocument.text"))
        return {Content::Known, Format::Odt, QString()};
    if (type.startsWith("application/vnd.oasis.opendocument."))
        return refused(QT_TRANSLATE_NOOP("WordProc", "an OpenDocument file, but not a text"));
    if (zip.contains(QStringLiteral("word/document.xml")))
        return refused(QT_TRANSLATE_NOOP("WordProc", "a Microsoft Word document (.docx)"));
    if (type.startsWith("application/epub"))
        return refused(QT_TRANSLATE_NOOP("WordProc", "an electronic book (EPUB)"));
    // Without the entry for the type it can still be an OpenDocument file.
    if (type.isEmpty() && zip.contains(QStringLiteral("content.xml")))
        return {Content::Known, Format::Odt, QString()};
    if (!zip.isValid())
        return refused(QT_TRANSLATE_NOOP("WordProc", "a damaged document or ZIP archive"));
    return refused(QT_TRANSLATE_NOOP("WordProc", "a ZIP archive"));
}

bool isUtf16Or32(const QByteArray &data)
{
    return data.startsWith("\xff\xfe") || data.startsWith("\xfe\xff") ||
           data.startsWith(QByteArray("\0\0\xfe\xff", 4));
}

// Text has hardly any control characters, and no NUL.
bool looksBinary(const QByteArray &data)
{
    const int n = int(qMin<qsizetype>(data.size(), 65536));
    int strange = 0;

    for (int i = 0; i < n; i++) {
        const uchar c = uchar(data[i]);
        if (c == 0)
            return true;
        strange += (c < 0x20 && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != 0x1b) ||
                   c == 0x7f;
    }
    return strange * 20 > n;
}

bool looksLikeHtml(const QByteArray &data)
{
    QByteArray start = data.left(2000);
    if (start.startsWith("\xef\xbb\xbf"))
        start.remove(0, 3);
    start = start.trimmed().toLower();
    while (start.startsWith("<!--")) {
        const auto end = start.indexOf("-->");
        if (end < 0)
            return false;
        start = start.mid(end + 3).trimmed();
    }
    return start.startsWith("<!doctype html") || start.startsWith("<html");
}

} // namespace

QList<Format> allFormats()
{
    QList<Format> list;
    for (const Info &i : infos())
        list << i.format;
    return list;
}

bool isReadable(Format format)
{
    return format != Format::Pdf;
}

QString formatKey(Format format)
{
    return QString::fromLatin1(info(format).key);
}

std::optional<Format> formatFromKey(const QString &key)
{
    for (const Info &i : infos())
        if (key.compare(QLatin1String(i.key), Qt::CaseInsensitive) == 0)
            return i.format;
    return std::nullopt;
}

QString formatName(Format format)
{
    return i18n(info(format).name);
}

QStringList formatExtensions(Format format)
{
    return QString::fromLatin1(info(format).extensions).split(QLatin1Char(' '));
}

QString formatFilter(Format format)
{
    QStringList patterns;
    for (const QString &extension : formatExtensions(format))
        patterns << QStringLiteral("*.") + extension;
    return QStringLiteral("%1 (%2)").arg(formatName(format), patterns.join(QLatin1Char(' ')));
}

std::optional<Format> formatFromFileName(const QString &path)
{
    const QFileInfo file(path);
    const QString extension = file.suffix().toLower();

    if (file.completeBaseName().isEmpty())
        return std::nullopt; // ".html" is a hidden file without an extension
    for (const Info &i : infos())
        if (formatExtensions(i.format).contains(extension))
            return i.format;
    return std::nullopt;
}

QString withExtension(const QString &path, Format format)
{
    return formatFromFileName(path) == format ? path
                                              : path + QLatin1Char('.') + formatKey(format);
}

QString exportName(const QString &path, Format format)
{
    QString base = path;
    if (formatFromFileName(path))
        base.chop(QFileInfo(path).suffix().size() + 1);
    return base + QLatin1Char('.') + formatKey(format);
}

Content examineContent(const QByteArray &data, const QString &path)
{
    const std::optional<Format> named = formatFromFileName(path);

    if (data.startsWith("PK\x03\x04") || data.startsWith("PK\x05\x06"))
        return examineZip(data);
    for (const Signature &s : signatures())
        if (data.startsWith(s.start))
            return refused(s.description);
    if (data.startsWith("MZ") && data.size() > 64 && data.left(1024).contains('\0'))
        return refused(QT_TRANSLATE_NOOP("WordProc", "a program"));
    if (!isUtf16Or32(data) && looksBinary(data))
        return refused(QT_TRANSLATE_NOOP("WordProc", "a binary file"));
    if (named == Format::Odt) {
        if (looksLikeHtml(data))
            return {Content::Known, Format::Html, QString()};
        return refused(data.isEmpty() ? QT_TRANSLATE_NOOP("WordProc", "an empty file")
                                      : QT_TRANSLATE_NOOP("WordProc", "not an OpenDocument file"));
    }
    if (named && isReadable(*named))
        return {Content::Known, *named, QString()};
    if (looksLikeHtml(data))
        return {Content::Known, Format::Html, QString()};
    return {Content::PlainText, Format::Text, QString()};
}

} // namespace wordproc
