#include "storage.h"

#include "editing.h"
#include "html.h"
#include "i18n.h"
#include "markdown.h"
#include "odt.h"
#include "pages.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <cerrno>
#include <cstring>

namespace wordproc {

std::function<bool(const char *step)> failWriting;

// --- Reading ---

namespace {

// The characters of a text file that a document can hold; the file is told about the others.
QString cleaned(const DecodedText &decoded, Document &document)
{
    const QString text = withoutControls(decoded.text);
    // What takes the place of a character makes the text no shorter. The other three mean something
    // else in a document: a line break, a new paragraph and a picture.
    if (text.size() != decoded.text.size() || text.contains(QChar(QChar::LineSeparator)) ||
        text.contains(QChar(QChar::ParagraphSeparator)) ||
        text.contains(QChar(QChar::ObjectReplacementCharacter)))
        document.file.lose(QT_TRANSLATE_NOOP("WordProc", "control characters"));
    if (decoded.damaged || text.count(QChar(QChar::ReplacementCharacter)) >
                               decoded.text.count(QChar(QChar::ReplacementCharacter)))
        document.file.lose(
            QT_TRANSLATE_NOOP("WordProc", "characters that are not valid in its encoding"));
    return text;
}

QString readText(const QByteArray &data, Document &document, bool markdown)
{
    DecodedText decoded = decodeText(data);
    document.file.byteOrderMark = decoded.byteOrderMark;
    document.file.lineEnd = unifyLineEnds(decoded.text);
    if (decoded.text.count(QLatin1Char('\n')) > maxParagraphs)
        return i18n("it is too large");
    QString text = cleaned(decoded, document);
    if (markdown) {
        // Generators of web pages keep data here that is neither text nor Markdown.
        static const QRegularExpression frontMatter(
            QStringLiteral("\\A---[ \\t]*\\n(?=#|[^\\s:]+:\\s).*?\\n(---|\\.\\.\\.)[ \\t]*(\\n([ \\t]*\\n)*|\\z)"),
            QRegularExpression::DotMatchesEverythingOption);
        document.file.frontMatter = frontMatter.match(text).captured();
        return readMarkdown(text.mid(document.file.frontMatter.size()), document);
    }
    document.setUndoRedoEnabled(false);
    document.setPlainText(text);
    return QString();
}

} // namespace

Loaded loadData(const QByteArray &data, const QString &path)
{
    Loaded result;
    const Content content = examineContent(data, path);

    if (content.kind == Content::Refused) {
        result.error = i18n("this is %1, which WordProc cannot open").arg(content.description);
        return result;
    }
    result.isUnknownText = content.kind == Content::PlainText;
    auto document = std::make_unique<Document>();
    document->file.path = QFileInfo(path).absoluteFilePath();
    document->file.format = content.format;
    document->file.fingerprint = fingerprint(data);
    document->setResourceDirectory(QFileInfo(path).absolutePath());
    switch (content.format) {
    case Format::Odt:
        result.error = readOdt(data, *document);
        break;
    case Format::Html: {
        const DecodedText decoded = decodeHtml(data);
        if (!decoded.unknownEncoding.isEmpty())
            result.notes << i18n("The encoding \"%1\" is not known; the text was read as %2.")
                                .arg(decoded.unknownEncoding, decoded.encoding);
        if (decoded.damaged)
            document->file.lose(
                QT_TRANSLATE_NOOP("WordProc", "characters that are not valid in its encoding"));
        result.error = readHtml(decoded.text, *document);
        break;
    }
    case Format::Markdown:
        result.error = readText(data, *document, true);
        break;
    case Format::Text:
    case Format::Pdf:
        result.error = readText(data, *document, false);
        break;
    }
    if (!result.error.isEmpty())
        return result;
    document->startEditing();
    result.document = std::move(document);
    return result;
}

Loaded loadFile(const QString &path, const QString &directory)
{
    Loaded result;
    const QFileInfo info(path);
    QFile file(path);

    if (info.isDir())
        result.error = i18n("this is a directory");
    else if (info.exists() && !info.isFile())
        result.error = i18n("this is not a regular file");
    else if (info.size() > maxFileSize)
        result.error = i18n("the file is too large");
    if (!result.error.isEmpty())
        return result;
    if (!file.open(QIODevice::ReadOnly)) {
        result.error = file.errorString();
        return result;
    }
    const QByteArray data = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        result.error = file.errorString();
        return result;
    }
    return loadData(data, directory.isEmpty() ? path : directory + QLatin1Char('/') + info.fileName());
}

// --- Writing ---

// Each cell is one place for one line.
static bool isPlainTable(const QTextTable &table)
{
    if (!table.childFrames().isEmpty())
        return false;
    for (int row = 0; row < table.rows(); row++)
        for (int column = 0; column < table.columns(); column++) {
            const QTextTableCell cell = table.cellAt(row, column);
            if (cell.rowSpan() > 1 || cell.columnSpan() > 1)
                return false;
            int lines = 0;
            for (auto it = cell.begin(); !it.atEnd(); ++it)
                if (!it.currentBlock().text().trimmed().isEmpty())
                    lines++;
            if (lines > 1)
                return false;
        }
    return true;
}

QStringList lossesIn(const Document &document, Format format)
{
    bool letters = false, colours = false, underline = false, script = false, headings = false;
    bool lists = false, tables = false, pictures = false, links = false, bold = false;
    bool alignment = false, title = false, missing = false;
    const bool text = format == Format::Text, markdown = format == Format::Markdown;
    int level = 0; // of the list that this paragraph can belong to

    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QTextBlockFormat b = block.blockFormat();
        const QTextCharFormat base = styleCharFormat(b);
        Qt::Alignment a = b.alignment() & Qt::AlignHorizontal_Mask;
        if (const QTextTable *table = markdown ? QTextCursor(block).currentTable() : nullptr) {
            const int column = table->cellAt(block.position()).column();
            if (markdownAlignment(table, column) == a)
                a = Qt::AlignLeft; // a whole column can have one
        }
        // Other paragraphs of an item are as far to the right as its text.
        const int step = qRound(b.leftMargin() / 40);
        const bool inItem = !block.textList() && step > 0 && step <= level &&
                            qAbs(b.leftMargin() - 40 * step) < 1;
        level = block.textList() ? block.textList()->format().indent() : inItem ? step : 0;
        alignment = alignment || a == Qt::AlignRight || a == Qt::AlignHCenter ||
                    a == Qt::AlignJustify || qAbs(lineSpacing(b) - 1) > 0.001 ||
                    (b.leftMargin() > 0 && !(markdown && inItem) &&
                     !b.hasProperty(QTextFormat::BlockQuoteLevel)) ||
                    b.textIndent() != 0 || (b.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore);
        headings = headings || b.headingLevel() > 0 || b.boolProperty(titleProperty);
        title = title || b.boolProperty(titleProperty);
        lists = lists || block.textList();
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextCharFormat f = it.fragment().charFormat();
            if (f.isImageFormat()) {
                const Document::Picture picture = document.picture(f.toImageFormat().name());
                missing = missing || picture.data.isEmpty();
                pictures = pictures || text || (!picture.data.isEmpty() && !picture.isFile);
                continue;
            }
            const bool link = f.isAnchor() && !f.anchorHref().isEmpty();
            const bool fixed = fontFamilies(f).value(0) == QLatin1String("monospace") ||
                               f.fontFixedPitch();
            letters = letters || qAbs(fontSize(f) - fontSize(base)) > 0.001 ||
                      (fontFamily(f) != defaultFont().family() &&
                       !(fixed && format == Format::Markdown));
            bold = bold || (f.fontWeight() >= QFont::DemiBold) != (base.fontWeight() >= QFont::DemiBold) ||
                   f.fontItalic() || f.fontStrikeOut();
            underline = underline || (f.fontUnderline() && !link);
            colours = colours || f.background().style() != Qt::NoBrush ||
                      (f.foreground().style() != Qt::NoBrush && !link);
            script = script || f.verticalAlignment() == QTextCharFormat::AlignSuperScript ||
                     f.verticalAlignment() == QTextCharFormat::AlignSubScript;
            links = links || link;
        }
    }
    bool cells = false; // what a table of Markdown cannot hold
    for (const QTextFrame *frame : document.rootFrame()->childFrames())
        if (const auto *table = qobject_cast<const QTextTable *>(frame)) {
            tables = true;
            cells = cells || (markdown && !isPlainTable(*table));
        }

    QStringList losses;
    const auto add = [&](bool lost, const char *what) {
        if (lost)
            losses << i18n(what);
    };
    add(!text && !markdown && missing,
        QT_TRANSLATE_NOOP("WordProc", "pictures that are not beside the file"));
    add(!markdown && !document.file.frontMatter.isEmpty(),
        QT_TRANSLATE_NOOP("WordProc", "the data at the start of the file"));
    if (format == Format::Odt || format == Format::Pdf)
        return losses;
    add(text && bold, QT_TRANSLATE_NOOP("WordProc", "bold, italic and struck text"));
    add((text || markdown) && underline, QT_TRANSLATE_NOOP("WordProc", "underlining"));
    add((text || markdown) && letters, QT_TRANSLATE_NOOP("WordProc", "fonts and sizes"));
    add((text || markdown) && colours, QT_TRANSLATE_NOOP("WordProc", "colours"));
    add((text || markdown) && script, QT_TRANSLATE_NOOP("WordProc", "superscript and subscript"));
    add((text || markdown) && alignment,
        QT_TRANSLATE_NOOP("WordProc", "alignment, indentation and line spacing"));
    add(text && headings, QT_TRANSLATE_NOOP("WordProc", "headings"));
    add(markdown && title, QT_TRANSLATE_NOOP("WordProc", "the style Title"));
    add(text && lists, QT_TRANSLATE_NOOP("WordProc", "lists"));
    add(text && tables, QT_TRANSLATE_NOOP("WordProc", "tables"));
    add(text && links, QT_TRANSLATE_NOOP("WordProc", "links"));
    add(cells, QT_TRANSLATE_NOOP("WordProc", "merged cells, paragraphs and tables inside of cells"));
    add((text || markdown) && pictures, QT_TRANSLATE_NOOP("WordProc", "pictures"));
    add(document.pageSetup() != PageSetup::usual(), QT_TRANSLATE_NOOP("WordProc", "the page setup"));
    return losses;
}

QByteArray serialise(const Document &document, Format format)
{
    switch (format) {
    case Format::Odt:
        return writeOdt(document);
    case Format::Html:
        return writeHtml(document);
    case Format::Pdf:
        return writePdf(document);
    case Format::Markdown:
    case Format::Text:
        break;
    }
    QString text = format == Format::Markdown ? document.file.frontMatter + writeMarkdown(document)
                                              : plainText(document);
    if (document.file.lineEnd != LineEnd::Lf)
        text.replace(QLatin1Char('\n'), lineEndText(document.file.lineEnd));
    // Never null, which stands for an error: an empty text is a valid file.
    QByteArray data(document.file.byteOrderMark ? "\xef\xbb\xbf" : "");
    data += text.toUtf8(); // Qt 5 makes it null again if both are empty
    return data.isNull() ? QByteArray("") : data;
}

QString writeFile(const QString &path, const QByteArray &data)
{
    const auto fails = [](const char *step) { return failWriting && failWriting(step); };
    const QString full = QString::fromLocal8Bit(strerror(ENOSPC));
    const QFileInfo info(path);

    if (info.isDir())
        return i18n("this is a directory");
    if (info.exists() && !info.isFile())
        return i18n("this is not a regular file");
    // Replacing needs only rights for the directory. That the file itself is protected still has to
    // count, as it does for every other program.
    if (info.exists() && !info.isWritable())
        return i18n("the file is write-protected");
    QSaveFile file(path); // follows a symbolic link and keeps the rights of the file
    if (fails("open"))
        return full;
    if (!file.open(QIODevice::WriteOnly))
        return file.errorString();
    if (fails("write") || file.write(data) != data.size() || fails("flush") || !file.flush()) {
        const QString reason = file.error() != QFileDevice::NoError ? file.errorString() : full;
        file.cancelWriting();
        file.commit();
        return reason;
    }
#ifdef Q_OS_UNIX
    // Without this a loss of power could leave a new name with no content.
    if (fsync(file.handle()) != 0) {
        const QString reason = QString::fromLocal8Bit(strerror(errno));
        file.cancelWriting();
        file.commit();
        return reason;
    }
    struct stat old;
    if (stat(QFile::encodeName(path).constData(), &old) == 0) {
        // Only root may give files away; for everyone else nothing changes.
        const int ignored = fchown(file.handle(), old.st_uid, old.st_gid);
        Q_UNUSED(ignored)
        fchmod(file.handle(), old.st_mode & 07777);
    }
#endif
    if (fails("replace")) {
        file.cancelWriting();
        file.commit();
        return full;
    }
    if (!file.commit())
        return file.errorString();
#ifdef Q_OS_UNIX
    const int directory =
        open(QFile::encodeName(QFileInfo(path).absolutePath()).constData(), O_RDONLY | O_CLOEXEC);
    if (directory >= 0) {
        fsync(directory);
        close(directory);
    }
#endif
    return QString();
}

QString saveDocument(Document &document)
{
    const QByteArray data = serialise(document, document.file.format);
    if (data.isNull())
        return i18n("the content could not be made");
    const QString error = writeFile(document.file.path, data);
    if (!error.isEmpty())
        return error;
    document.file.fingerprint = fingerprint(data);
    document.setUnchanged();
    return QString();
}

QString exportDocument(const Document &document, const QString &path, Format format)
{
    const QByteArray data = serialise(document, format);
    return data.isNull() ? i18n("the content could not be made") : writeFile(path, data);
}

QByteArray fingerprint(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

QByteArray fileFingerprint(const QString &path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly) || !hash.addData(&file))
        return QByteArray();
    return hash.result();
}

bool wasChangedByOthers(const Document &document)
{
    // A file that has disappeared can be written again without a question.
    if (!QFileInfo(document.file.path).isFile())
        return false;
    const QByteArray now = fileFingerprint(document.file.path);
    return now.isEmpty() || now != document.file.fingerprint; // empty: it cannot be read any more
}

QString pathIdentity(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    if (!canonical.isEmpty())
        return canonical;
    // The file does not exist yet, but its directory may be a link.
    const QString directory = QFileInfo(info.absolutePath()).canonicalFilePath();
    return directory.isEmpty() ? QDir::cleanPath(info.absoluteFilePath())
                               : directory + QLatin1Char('/') + info.fileName();
}

} // namespace wordproc
