#include "html.h"

#include "editing.h"
#include "i18n.h"

#include <QGuiApplication>
#include <QPalette>
#include <QRegularExpression>
#include <QSet>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QUrl>

#include <algorithm>
#include <functional>

namespace wordproc {

namespace {

// Follows the elements of a page without building anything. How Qt nests them decides how long it
// needs: for each element it looks at all those around it, and frames, tables and lists are laid out
// again for each level.
class Nesting
{
public:
    explicit Nesting(const QString &html);
    int frames = 0;   // the deepest nesting of what is laid out by itself
    int elements = 0; // of all elements
    int tags = 0;     // how many there are
    qint64 steps = 0; // the sum of what stands around each of them
    qint64 listSteps = 0; // the sum of the items in front of each item

private:
    void open(const QString &name);
    void close(const QString &name);

    QStringList m_open;
    QList<int> m_items = {0}; // of the lists that are open, and of what stands outside of them
    int m_frames = 0, m_tables = 0;
};

bool isFrame(const QString &name)
{
    static const QSet<QString> names = {
        QStringLiteral("table"), QStringLiteral("ul"), QStringLiteral("ol"), QStringLiteral("dl"),
        QStringLiteral("div"), QStringLiteral("blockquote"), QStringLiteral("center")};
    return names.contains(name);
}

Nesting::Nesting(const QString &html)
{
    static const QRegularExpression tag(
        QStringLiteral("<!--.*?-->|<(script|style)\\b.*?</\\1\\s*>|<(/?)([a-z][a-z0-9:-]*)([^<>]*)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QSet<QString> empty = {
        QStringLiteral("br"), QStringLiteral("hr"), QStringLiteral("img"), QStringLiteral("meta"),
        QStringLiteral("link"), QStringLiteral("base")};

    for (auto it = tag.globalMatch(html); it.hasNext();) {
        const auto match = it.next();
        const QString name = match.captured(3).toLower();
        if (name.isEmpty())
            continue;
        tags++;
        steps += m_open.size();
        if (!match.captured(2).isEmpty())
            close(name);
        else if (!empty.contains(name) && !match.captured(4).endsWith(QLatin1Char('/')))
            open(name);
        if (elements > maxHtmlElements || steps > maxHtmlSteps)
            return;
    }
}

void Nesting::open(const QString &name)
{
    // These are closed by the next one of their kind in the same table or list.
    static const QSet<QString> closing = {
        QStringLiteral("p"), QStringLiteral("li"), QStringLiteral("td"), QStringLiteral("th"),
        QStringLiteral("tr"), QStringLiteral("dt"), QStringLiteral("dd"), QStringLiteral("option")};
    if (closing.contains(name))
        for (int i = int(m_open.size()) - 1; i >= 0 && !isFrame(m_open[i]); i--)
            if (m_open[i] == name) {
                m_open.erase(m_open.begin() + i, m_open.end());
                break;
            }
    if (name == QLatin1String("ul") || name == QLatin1String("ol"))
        m_items << 0;
    else if (name == QLatin1String("li"))
        listSteps += m_items.last()++;
    m_open << name;
    m_frames += isFrame(name);
    m_tables += name == QLatin1String("table");
    elements = qMax(elements, int(m_open.size()));
    // Every level of a table makes the layout several times as expensive.
    frames = qMax(frames, m_frames + 9 * qMax(0, m_tables - 1));
}

void Nesting::close(const QString &name)
{
    const int at = int(m_open.lastIndexOf(name));
    if (at < 0)
        return;
    while (m_open.size() > at) {
        const QString last = m_open.takeLast();
        m_frames -= isFrame(last);
        m_tables -= last == QLatin1String("table");
        if (last == QLatin1String("ul") || last == QLatin1String("ol"))
            m_items.removeLast();
    }
}

// The steps that <font size>, <big> and <small> stand for, as browsers show them.
double sizeForStep(int step)
{
    static const double sizes[] = {8, 10, 12, 14, 18, 24, 36};
    return sizes[qBound(0, step + 2, 6)];
}

void normaliseLetters(QTextCharFormat &f, const QTextBlockFormat &block)
{
    const QTextCharFormat base = styleCharFormat(block);

    if (f.hasProperty(QTextFormat::FontPixelSize)) {
        const double size = f.property(QTextFormat::FontPixelSize).toDouble() / pixelsPerPoint;
        f.clearProperty(QTextFormat::FontPixelSize);
        if (size > 0)
            f.setFontPointSize(size);
    }
    if (f.hasProperty(QTextFormat::FontSizeAdjustment)) {
        const int step = f.intProperty(QTextFormat::FontSizeAdjustment);
        f.clearProperty(QTextFormat::FontSizeAdjustment);
        if (!f.hasProperty(QTextFormat::FontPointSize)) {
            if (block.headingLevel() > 0 && step == 4 - block.headingLevel())
                f.setFontPointSize(fontSize(base));
            else if (step != 0)
                f.setFontPointSize(sizeForStep(step));
        }
    }
    const double size = f.fontPointSize();
    if (f.hasProperty(QTextFormat::FontPointSize)) {
        if (!(size > 0))
            f.clearProperty(QTextFormat::FontPointSize);
        else
            f.setFontPointSize(qMin(qRound(size * 100) / 100.0, 5000.0));
        if (qAbs(fontSize(f) - defaultFont().pointSizeF()) < 0.01)
            f.clearProperty(QTextFormat::FontPointSize);
    }
    if (f.hasProperty(QTextFormat::FontWeight)) {
        if (f.fontWeight() >= QFont::DemiBold)
            f.setFontWeight(QFont::Bold);
        else
            f.clearProperty(QTextFormat::FontWeight);
    }
    // The first name is the one that counts; the sheet of our own pages names the usual font.
    QStringList names;
    for (QString name : fontFamilies(f))
        for (const QString &part : name.split(QLatin1Char(','))) {
            const QString clean = QString(part).remove(QLatin1Char('\'')).remove(QLatin1Char('"')).trimmed();
            if (!clean.isEmpty())
                names << clean;
        }
    if (!names.isEmpty() && names.first() == defaultFont().family())
        names.clear();
    setFontFamilies(f, names);

    // Of a link that is also a place, Qt only makes the first character a link.
    if (!f.isAnchor() && !f.anchorHref().isEmpty())
        f.setAnchor(true);
    if (f.isAnchor()) {
        if (!f.anchorHref().isEmpty() && isSafeLink(f.anchorHref())) {
            if (f.foreground().style() == Qt::NoBrush ||
                f.foreground().color() == QGuiApplication::palette().color(QPalette::Link))
                f.setForeground(linkColor());
            if (!f.hasProperty(QTextFormat::TextUnderlineStyle) || f.fontUnderline())
                f.setFontUnderline(true);
            else
                f.clearProperty(QTextFormat::TextUnderlineStyle);
        } else {
            // A place that links lead to, or a script.
            if (f.foreground().color() == QGuiApplication::palette().color(QPalette::Link))
                f.clearForeground();
            f.clearProperty(QTextFormat::IsAnchor);
            f.clearProperty(QTextFormat::AnchorHref);
            f.clearProperty(QTextFormat::AnchorName);
            if (!f.fontUnderline() || f.hasProperty(QTextFormat::AnchorHref))
                f.clearProperty(QTextFormat::TextUnderlineStyle);
        }
    }
    if (f.fontUnderline()) // one way to say it, so that equal text has equal formats
        f.setFontUnderline(true);
    f.clearProperty(QTextFormat::AnchorName);
    if (!f.isAnchor() || f.toolTip().isEmpty())
        f.clearProperty(QTextFormat::TextToolTip); // the title of a link
}

} // namespace

void normalise(QTextDocument &document)
{
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        QTextBlockFormat format = block.blockFormat();
        // Lengths of one step; the paragraph has them as a margin, as in all other files.
        if (format.indent() > 0 && !block.textList()) {
            format.setLeftMargin(format.leftMargin() + 40 * format.indent());
            format.setIndent(0);
        }
        // Qt also gives the colour of a cell to the paragraphs and the text inside.
        QBrush cell(Qt::NoBrush);
        if (const QTextTable *table = QTextCursor(block).currentTable())
            cell = table->cellAt(block.position()).format().background();
        if (cell.style() != Qt::NoBrush && format.background() == cell)
            format.clearBackground();
        if (format != block.blockFormat())
            QTextCursor(block).setBlockFormat(format);

        struct Piece {
            int start, end;
            QTextCharFormat format;
        };
        QList<Piece> pieces;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            Piece piece = {fragment.position(), fragment.position() + fragment.length(),
                           fragment.charFormat()};
            normaliseLetters(piece.format, format);
            if (cell.style() != Qt::NoBrush && piece.format.background() == cell)
                piece.format.clearBackground();
            if (piece.format != fragment.charFormat())
                pieces << piece;
        }
        QTextCursor at(&document);
        for (const Piece &piece : pieces) {
            at.setPosition(piece.start);
            at.setPosition(piece.end, QTextCursor::KeepAnchor);
            at.setCharFormat(piece.format);
        }
        QTextCharFormat end = block.charFormat();
        normaliseLetters(end, format);
        if (end != block.charFormat())
            QTextCursor(block).setBlockCharFormat(end);
    }
    cursor.endEditBlock();
}

namespace {

// The value of a declaration in the text of a style attribute.
QString declared(const QString &style, const char *property)
{
    for (const QString &rule : style.split(QLatin1Char(';'))) {
        const auto colon = rule.indexOf(QLatin1Char(':'));
        if (colon > 0 && rule.left(colon).trimmed().compare(QLatin1String(property),
                                                            Qt::CaseInsensitive) == 0)
            return rule.mid(colon + 1).trimmed().toLower();
    }
    return QString();
}

// Qt knows some things only as attributes from the time before style sheets: justified text, and
// border, width and padding of tables. They are added where the style says the same.
QString withOldAttributes(const QString &html)
{
    static const QRegularExpression tag(
        QStringLiteral("<!--.*?-->|<(p|h[1-6]|div|li|td|th|table)\\b([^>]*?)\\bstyle\\s*=\\s*"
                       "(\"[^\"]*\"|'[^']*')([^>]*)>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression pixels(QStringLiteral("\\b(\\d+)(\\.\\d+)?px"));
    QString out;
    int done = 0;
    int table = -1; // where the attributes of the last table end in `out`; its cells know more

    auto it = tag.globalMatch(html);
    while (it.hasNext()) {
        const auto match = it.next();
        const QString name = match.captured(1).toLower();
        if (name.isEmpty())
            continue; // a remark
        const QString style = match.captured(3).mid(1).chopped(1);
        QString more;
        const int start = int(match.capturedStart(1) + name.size());
        out += QStringView(html).mid(done, start - done).toString();
        done = start;
        if (declared(style, "text-align") == QLatin1String("justify"))
            more += QStringLiteral(" align=\"justify\"");
        if (name == QLatin1String("table")) {
            const auto border = pixels.match(declared(style, "border"));
            const QString width = declared(style, "width");
            if (border.hasMatch())
                more += QStringLiteral(" border=\"%1\"").arg(border.captured(1));
            if (!width.isEmpty())
                more += QStringLiteral(" width=\"%1\"").arg(QString(width).remove(QStringLiteral("px")));
            if (declared(style, "border-collapse") == QLatin1String("collapse"))
                more += QStringLiteral(" cellspacing=\"0\"");
            const bool centred = declared(style, "margin-left") == QLatin1String("auto");
            if (centred)
                more += declared(style, "margin-right") == QLatin1String("auto")
                            ? QStringLiteral(" align=\"center\"")
                            : QStringLiteral(" align=\"right\"");
        } else if (name == QLatin1String("td") || name == QLatin1String("th")) {
            const QString width = declared(style, "width");
            const auto padding = pixels.match(declared(style, "padding"));
            if (!width.isEmpty())
                more += QStringLiteral(" width=\"%1\"").arg(QString(width).remove(QStringLiteral("px")));
            // Qt has one padding for all cells of a table.
            if (table >= 0 && padding.hasMatch())
                out.insert(table, QStringLiteral(" cellpadding=\"%1\"").arg(padding.captured(1)));
            table = -1;
        }
        out += more;
        if (name == QLatin1String("table"))
            table = int(out.size());
    }
    return out + QStringView(html).mid(done).toString();
}

// Qt adds a space to a paragraph if white space follows its end, unless the next one is a paragraph.
QString withoutSpaceBetweenBlocks(const QString &html)
{
    static const QRegularExpression between(
        QStringLiteral("(</(?:p|h[1-6]|ul|ol|li|table|div|blockquote|body|html)>)\\s+(?=$|</?"
                       "(?:ul|ol|li|table|div|hr|p|h[1-6]|blockquote|body|html|td|th|tr)\\b)"),
        QRegularExpression::CaseInsensitiveOption);
    return QString(html).replace(between, QStringLiteral("\\1"));
}

// Stands around the first number of a list, which Qt does not tell, in the text of its first item.
const QChar numberMark(0xe000);

QString withListNumbers(const QString &html)
{
    static const QRegularExpression list(
        QStringLiteral("(<ol\\b[^>]*?\\bstart\\s*=\\s*[\"']?0*(\\d{1,9})\\b[^>]*>\\s*<li\\b[^>]*>"
                       "(?:\\s*<(?:p|div|h[1-6]|span|a|b|i|u|s|em|strong|font)\\b[^>]*>)*)"),
        QRegularExpression::CaseInsensitiveOption);
    if (html.contains(numberMark))
        return html;
    return QString(html).replace(
        list, QStringLiteral("\\1") + numberMark + QStringLiteral("\\2") + numberMark);
}

void applyListNumbers(Document &document)
{
    static const QRegularExpression number(QString(numberMark) + QStringLiteral("(\\d+)") +
                                           numberMark);
    QTextCursor cursor = document.find(number);
    while (!cursor.isNull()) {
        const int first = cursor.selectedText().mid(1).chopped(1).toInt();
        cursor.removeSelectedText();
        QTextList *list = cursor.currentList();
        if (first != 1 && !(list && continueList(list, first)))
            document.file.lose(QT_TRANSLATE_NOOP("WordProc", "lists that do not start with 1"));
        cursor = document.find(number, cursor);
    }
}

// Our own pages mark the title with a class, which Qt does not tell.
void findTitle(const QString &html, QTextDocument &document)
{
    static const QRegularExpression heading(QStringLiteral("<h1\\b([^>]*)>"),
                                            QRegularExpression::CaseInsensitiveOption);
    QList<bool> isTitle;
    QList<QTextBlock> blocks;
    auto it = heading.globalMatch(html);
    while (it.hasNext())
        isTitle << it.next().captured(1).contains(QLatin1String("class=\"title\""));
    if (!isTitle.contains(true))
        return;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
        if (block.blockFormat().headingLevel() == 1)
            blocks << block;
    if (blocks.size() != isTitle.size())
        return;
    for (int i = 0; i < blocks.size(); i++) {
        if (!isTitle[i])
            continue;
        QTextBlockFormat format = blocks[i].blockFormat();
        format.clearProperty(QTextFormat::HeadingLevel);
        format.setProperty(titleProperty, true);
        QTextCursor(blocks[i]).setBlockFormat(format);
    }
}

// The format of what is typed into this empty paragraph. The first one of a table cell shares its
// format with the cell, which must keep its own.
void setFormatOfEmpty(const QTextBlock &block, const QTextCharFormat &format)
{
    QTextCursor cursor(block);
    if (const QTextTable *table = cursor.currentTable()) {
        QTextTableCell cell = table->cellAt(cursor);
        if (cell.firstPosition() == block.position()) {
            const QTextCharFormat old = cell.format();
            QTextCharFormat both = format;
            const QMap<int, QVariant> properties = old.properties();
            for (auto it = properties.begin(); it != properties.end(); ++it) {
                const int id = it.key();
                if (id == QTextFormat::BackgroundBrush || id == QTextFormat::TextVerticalAlignment ||
                    (id >= QTextFormat::TableCellRowSpan && id < QTextFormat::ImageName))
                    both.setProperty(id, it.value());
            }
            cell.setFormat(both);
            return;
        }
    }
    cursor.setBlockCharFormat(format);
}

// Qt adds an empty paragraph behind a table, and writes an empty one as a line break.
void tidyEmptyParagraphs(QTextDocument &document)
{
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QTextFragment only = block.begin().atEnd() ? QTextFragment() : block.begin().fragment();
        const QChar c = block.length() == 2 ? block.text().at(0) : QChar();
        if (c == QChar(QChar::LineSeparator) || c == QChar(0x200b)) {
            QTextCharFormat format = only.charFormat();
            cursor.setPosition(block.position());
            cursor.deleteChar();
            normaliseLetters(format, block.blockFormat());
            setFormatOfEmpty(block, format);
            // In front of a table it must stay visible, so the hidden one is put behind it.
            const QTextBlock next = block.next();
            if (next.isValid() && isHiddenBeforeTable(block) &&
                document.frameAt(next.position())->parentFrame() ==
                    document.frameAt(block.position())) {
                cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
                block = cursor.block();
            }
        }
    }
    cursor.endEditBlock();
}

} // namespace

void adoptPictures(Document &document, bool keepNames)
{
    struct Place {
        int position;
        QTextImageFormat format; // without a name: to be removed
    };
    QList<Place> places;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.charFormat().isImageFormat())
                continue;
            QTextImageFormat format = fragment.charFormat().toImageFormat();
            QString name = format.name();
            if (document.picture(name).data.isEmpty()) {
                const QUrl address(name);
                document.resource(QTextDocument::ImageResource, address); // asks for the file
                name = address.toString(); // "a%20b.png" is known as "a b.png" now
            }
            const Document::Picture picture = document.picture(name);
            if (picture.data.isEmpty() && !keepNames)
                format.setName(QString());
            else if (name.startsWith(QLatin1String("data:")) && !keepNames)
                format.setName(document.addPicture(picture.data)); // not the picture once more
            else if (name != format.name())
                format.setName(name);
            else
                continue;
            for (int i = 0; i < fragment.length(); i++)
                places.prepend({fragment.position() + i, format});
        }
    }
    if (places.isEmpty())
        return;
    // From the end, so that the other places stay where they are.
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    for (const Place &place : places) {
        cursor.setPosition(place.position);
        cursor.setPosition(place.position + 1, QTextCursor::KeepAnchor);
        if (!place.format.name().isEmpty()) {
            cursor.setCharFormat(place.format);
            continue;
        }
        cursor.removeSelectedText();
        document.file.lose(QT_TRANSLATE_NOOP("WordProc", "pictures that are not beside the file"));
    }
    cursor.endEditBlock();
}

void removeBlocksBehindTables(QTextDocument &document)
{
    QTextCursor cursor(&document);
    QList<int> places;
    QList<const QTextFrame *> frames = {document.rootFrame()};
    while (!frames.isEmpty()) {
        const QTextFrame *outer = frames.takeFirst();
        const auto *table = qobject_cast<const QTextTable *>(outer);
        for (const QTextFrame *frame : outer->childFrames()) {
            frames << frame;
            const QTextBlock block = document.findBlock(frame->lastPosition() + 1);
            const QTextBlock next = block.next();
            if (block.length() == 1 && !block.textList() && next.isValid() &&
                document.frameAt(next.position()) == outer &&
                (!table || table->cellAt(next.position()) == table->cellAt(block.position())))
                places << block.position();
        }
    }
    std::sort(places.begin(), places.end(), std::greater<int>());
    cursor.beginEditBlock();
    for (int place : places) {
        // Deleting the empty paragraph would give its format to the next one.
        const QTextBlock next = document.findBlock(place).next();
        const QTextBlockFormat format = next.blockFormat();
        const QTextCharFormat letters = next.charFormat();
        cursor.setPosition(place);
        cursor.deleteChar();
        cursor.setBlockFormat(format);
        cursor.setBlockCharFormat(letters);
    }
    cursor.endEditBlock();
}

namespace {

// A sign that begins no element is ordinary text. Qt would drop everything up to the next ">".
QString withoutLoneSigns(const QString &html)
{
    static const QRegularExpression sign(QStringLiteral("<(?![A-Za-z/!?])"));
    return QString(html).replace(sign, QStringLiteral("&lt;"));
}

// Takes the style sheets away if there are so many rules that Qt would need minutes to compare them
// with all elements; those in other files are only read as long as there are not too many.
QString withLimitedStyles(const QString &html, int tags, Document &document)
{
    static const QRegularExpression sheet(
        QStringLiteral("<style\\b.*?(</style\\s*>|$)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    const qint64 most = 20 * 1000 * 1000 / qMax(1, tags);
    qint64 rules = 0;
    for (auto it = sheet.globalMatch(html); it.hasNext();)
        rules += it.next().captured().count(QLatin1Char('{'));
    document.setMostStyleRules(int(qMax(qint64(0), most - rules)));
    if (rules <= most)
        return html;
    document.file.lose(QT_TRANSLATE_NOOP("WordProc", "style sheets"));
    return QString(html).remove(sheet);
}

void noteLosses(const QString &html, Document &document)
{
    static const struct {
        QRegularExpression found;
        const char *part;
    } parts[] = {
        {QRegularExpression(QStringLiteral("<(script|form|input|select|textarea|button|iframe|object|"
                                           "embed|video|audio|canvas|svg|math|applet)\\b"),
                            QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("WordProc", "scripts, forms and embedded objects")},
        {QRegularExpression(QStringLiteral("<!--")), QT_TRANSLATE_NOOP("WordProc", "comments")},
        {QRegularExpression(QStringLiteral("<a\\b[^>]*\\bhref\\s*=\\s*[\"']?#"),
                            QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("WordProc", "bookmarks")},
        {QRegularExpression(QStringLiteral("<meta\\b[^>]*\\bname\\s*=\\s*[\"']?"
                                           "(author|description|keywords)\\b"),
                            QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("WordProc", "document properties other than the title")},
    };
    for (const auto &part : parts)
        if (html.contains(part.found))
            document.file.lose(part.part);
}

} // namespace

QString readHtml(const QString &html, Document &document)
{
    const Nesting nesting(html);
    if (nesting.frames > maxHtmlDepth || nesting.elements > maxHtmlElements ||
        nesting.steps > maxHtmlSteps)
        return i18n("its parts are nested too deeply");
    if (nesting.tags > maxHtmlTags || nesting.listSteps > maxListSteps)
        return i18n("it is too large");
    noteLosses(html, document);
    document.setUndoRedoEnabled(false);
    const QString safe = withLimitedStyles(withoutLoneSigns(html), nesting.tags, document);
    const QString numbered = withListNumbers(safe);
    document.setHtml(withoutSpaceBetweenBlocks(withOldAttributes(numbered)));
    if (numbered != safe)
        applyListNumbers(document);
    removeBlocksBehindTables(document);
    tidyEmptyParagraphs(document);
    findTitle(html, document);
    // Qt takes the colour of the page into the document. It is not a part of the text here.
    QTextFrameFormat root = document.rootFrame()->frameFormat();
    root.clearBackground();
    document.rootFrame()->setFrameFormat(root);
    normalise(document);
    readCheckBoxes(document);
    adoptPictures(document, false);
    return QString();
}

} // namespace wordproc
