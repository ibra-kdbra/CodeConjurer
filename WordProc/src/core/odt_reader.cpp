#include "odt.h"

#include "editing.h"
#include "i18n.h"
#include "zip.h"

#include <QRegularExpression>
#include <QTextList>
#include <QTextTable>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>

namespace wordproc {

namespace {

// A file can claim much more than it is worth. These limits are far above real documents.
constexpr qint64 maxXmlSize = 200 * 1000 * 1000;
constexpr qint64 maxPictureSize = 100 * 1000 * 1000;
constexpr qint64 maxAllPictures = 500 * 1000 * 1000;
constexpr int maxDepth = 100;       // elements inside of elements
constexpr int maxTableDepth = 6;    // tables inside of tables
constexpr int maxCells = 100 * 1000;
constexpr int maxColumns = 500;
constexpr int maxExtraSpaces = 1000 * 1000;
constexpr int maxElements = 2 * 1000 * 1000;

const char specialFormat[] =
    QT_TRANSLATE_NOOP("WordProc", "tab stops, borders of paragraphs and other special formatting");
const char unknownPart[] = QT_TRANSLATE_NOOP("WordProc", "parts of an unknown kind");

using Properties = QHash<QString, QString>;

// The usual prefix for a namespace, whatever the file calls it.
QString prefixFor(const QString &space)
{
    static const QHash<QString, QString> known = {
        {QStringLiteral("office:1.0"), QStringLiteral("office:")},
        {QStringLiteral("style:1.0"), QStringLiteral("style:")},
        {QStringLiteral("text:1.0"), QStringLiteral("text:")},
        {QStringLiteral("table:1.0"), QStringLiteral("table:")},
        {QStringLiteral("drawing:1.0"), QStringLiteral("draw:")},
        {QStringLiteral("xsl-fo-compatible:1.0"), QStringLiteral("fo:")},
        {QStringLiteral("svg-compatible:1.0"), QStringLiteral("svg:")},
        {QStringLiteral("meta:1.0"), QStringLiteral("meta:")},
    };
    static const QLatin1String start("urn:oasis:names:tc:opendocument:xmlns:");
    if (space.startsWith(start))
        return known.value(space.mid(start.size()), QStringLiteral("other:"));
    if (space == QLatin1String("http://purl.org/dc/elements/1.1/"))
        return QStringLiteral("dc:");
    if (space == QLatin1String("http://www.w3.org/1999/xlink"))
        return QStringLiteral("xlink:");
    if (space == QLatin1String("http://www.w3.org/XML/1998/namespace"))
        return QStringLiteral("xml:");
    return QStringLiteral("other:");
}

// A length in pixels, or nothing if it is not one (a percentage, for example).
bool readLength(const QString &text, double &pixels)
{
    static const QHash<QString, double> units = {
        {QStringLiteral("cm"), pixelsPerCm},      {QStringLiteral("mm"), pixelsPerCm / 10},
        {QStringLiteral("in"), 96},               {QStringLiteral("pt"), pixelsPerPoint},
        {QStringLiteral("pc"), 12 * pixelsPerPoint}, {QStringLiteral("px"), 1},
    };
    int digits = 0;
    while (digits < text.size() && !text[digits].isLetter() && text[digits] != QLatin1Char('%'))
        digits++;
    bool ok;
    const double value = text.left(digits).toDouble(&ok);
    const auto unit = units.constFind(text.mid(digits).trimmed());
    if (!ok || unit == units.constEnd())
        return false;
    pixels = qBound(-20000.0, value * *unit, 20000.0);
    return true;
}

struct Style {
    QString parent, shown; // the name that the user sees, if there is one
    Properties text, paragraph, other; // other: of tables, columns, cells and pictures
};

// Puts the properties of text of an inner style over those of an outer one.
void putOver(Properties &outer, const Properties &inner)
{
    const QString size = QStringLiteral("fo:font-size");
    const QString automatic = QStringLiteral("style:use-window-font-color");
    const QString before = outer.value(size);

    // These two pairs say the same thing in two ways; the inner one counts, whichever way it uses.
    if (inner.contains(QStringLiteral("fo:color")))
        outer.remove(automatic);
    if (inner.contains(QStringLiteral("fo:font-family")))
        outer.remove(QStringLiteral("style:font-name"));
    for (auto it = inner.constBegin(); it != inner.constEnd(); ++it)
        outer.insert(it.key(), it.value());

    // A size can be a part of the size outside.
    QString part = inner.value(size);
    if (!part.endsWith(QLatin1Char('%')) || before.isEmpty())
        return;
    part.chop(1);
    double length = 0;
    if (before.endsWith(QLatin1Char('%')))
        outer.insert(size, QString::number(before.chopped(1).toDouble() * part.toDouble() / 100) +
                               QLatin1Char('%'));
    else if (readLength(before, length))
        outer.insert(size, QString::number(length / pixelsPerPoint * part.toDouble() / 100) +
                               QStringLiteral("pt"));
}

struct ListLevel {
    QTextListFormat::Style style = QTextListFormat::ListDisc;
    QString prefix, suffix = QStringLiteral(".");
    bool otherStart = false; // the first number is not 1
};

// The number of rows of each table, by the place where the table begins. Rows that are added or
// removed later would be slow, and Qt would take the format of the last paragraph away.
QHash<qint64, int> countRows(const QByteArray &data)
{
    struct Table {
        qint64 place;
        int rows;
    };
    QHash<qint64, int> result;
    QList<Table> open;
    QXmlStreamReader xml;

    xml.addData(data);
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD)
            break; // refused later
        if ((token != QXmlStreamReader::StartElement && token != QXmlStreamReader::EndElement) ||
            prefixFor(xml.namespaceUri().toString()) != QLatin1String("table:"))
            continue;
        const bool start = token == QXmlStreamReader::StartElement;
        if (xml.name() == QLatin1String("table")) {
            if (start) {
                open << Table{xml.characterOffset(), 0};
            } else if (!open.isEmpty()) {
                const Table table = open.takeLast();
                result.insert(table.place, table.rows);
            }
        } else if (start && !open.isEmpty() && xml.name() == QLatin1String("table-row")) {
            open.last().rows++;
        }
    }
    return result;
}

class Reader
{
public:
    Reader(const QByteArray &data, Document &document)
        : m_zip(data), m_document(document), m_cursor(&document)
    {
    }
    QString read();

private:
    // --- XML ---
    QString name() const;
    QString attribute(const char *name) const;
    Properties attributes() const;
    bool nextChild();
    bool countElement();
    bool skipElement();
    void lost(const char *part);
    void fail(const QString &reason);

    // --- Styles ---
    bool readPart(const QString &file, void (Reader::*handler)());
    void readStylesPart();
    void readContentPart();
    void readMetaPart();
    void readStyles();
    void readStyle(const QString &family);
    void readListStyle();
    void readPageLayout();
    void readMasterStyles();
    void readFooter(bool isHeader);
    const Style &resolved(const QString &family, const QString &name);
    Properties defaultText() const;
    QTextCharFormat letters(const Properties &p) const;
    QTextBlockFormat paragraph(const QString &styleName, int level);

    // --- Content ---
    struct List {
        QString style;
        QTextList *list = nullptr;
        bool newItem = false;
        bool numbered = false;
    };
    void readBlocks(int depth);
    void readParagraph(int depth, int headingLevel);
    void readInline(int depth, const Properties &properties, const QString &link);
    void readFrame(int depth);
    void readList(int depth);
    void readTable(int depth);
    void insert(const QString &text);
    void startParagraph(const QTextBlockFormat &block, const QTextCharFormat &format);

    ZipReader m_zip;
    Document &m_document;
    QTextCursor m_cursor;
    QXmlStreamReader m_xml;
    QString m_error;
    QHash<QString, Style> m_styles; // family/name
    QHash<QString, Style> m_resolved; // the same with everything from the parents
    QHash<QString, QHash<int, ListLevel>> m_listStyles;
    QHash<QString, Properties> m_pageLayouts;
    QHash<QString, QString> m_masterPages; // the layouts that they use
    QString m_pageLayout;
    bool m_pageNumbers = false;
    QHash<QString, double> m_footerSpaces;

    QTextCharFormat m_letters;  // of the text that is being read
    bool m_needBlock = false;   // the next paragraph needs a new block
    bool m_afterSpace = true;   // a space here would be dropped
    int m_extraSpaces = 0, m_tableDepth = 0, m_cells = 0, m_elements = 0, m_paragraphs = 0;
    qint64 m_listSteps = 0;
    QHash<qint64, int> m_rows; // of the tables in the part that is being read
    qint64 m_pictureBytes = 0;
    QList<List> m_lists;        // the lists around the paragraph
    QHash<QString, QTextList *> m_listIds;       // by xml:id
    QHash<QString, QTextList *> m_lastLists;     // by style and level
};

// --- XML ---

QString Reader::name() const
{
    return prefixFor(m_xml.namespaceUri().toString()) + m_xml.name().toString();
}

QString Reader::attribute(const char *wanted) const
{
    const QString text = QLatin1String(wanted);
    for (const QXmlStreamAttribute &a : m_xml.attributes())
        if (text.endsWith(a.name()) && prefixFor(a.namespaceUri().toString()) + a.name().toString() == text)
            return a.value().toString();
    return QString();
}

Properties Reader::attributes() const
{
    Properties p;
    for (const QXmlStreamAttribute &a : m_xml.attributes())
        p.insert(prefixFor(a.namespaceUri().toString()) + a.name().toString(), a.value().toString());
    return p;
}

// Goes to the next element inside of the current one. False at the end of the current one.
bool Reader::nextChild()
{
    while (!m_xml.atEnd() && m_error.isEmpty()) {
        switch (m_xml.readNext()) {
        case QXmlStreamReader::StartElement:
            return countElement();
        case QXmlStreamReader::EndElement:
            return false;
        case QXmlStreamReader::DTD:
            fail(i18n("it contains definitions that are not allowed in a document"));
            return false;
        default:
            break;
        }
    }
    return false;
}

// A small file can contain millions of elements when it is unpacked.
bool Reader::countElement()
{
    if (++m_elements > maxElements)
        fail(i18n("it is too large"));
    return m_error.isEmpty();
}

// Skips the element and tells whether there was any text in it.
bool Reader::skipElement()
{
    bool text = false;
    for (int depth = 1; depth > 0 && !m_xml.atEnd();) {
        m_xml.readNext();
        if (m_xml.isStartElement())
            depth++;
        else if (m_xml.isEndElement())
            depth--;
        else if (m_xml.isCharacters() && !m_xml.isWhitespace())
            text = true;
    }
    return text;
}

void Reader::lost(const char *part)
{
    m_document.file.lose(part);
}

void Reader::fail(const QString &reason)
{
    if (m_error.isEmpty())
        m_error = reason;
}

bool Reader::readPart(const QString &file, void (Reader::*handler)())
{
    bool ok;
    const QByteArray data = m_zip.read(file, maxXmlSize, &ok);
    if (!ok) {
        if (m_zip.contains(file))
            fail(i18n("a part of the file is damaged or too large: %1").arg(file));
        return false;
    }
    m_rows = data.contains("table-row") ? countRows(data) : QHash<qint64, int>();
    m_xml.clear();
    m_xml.addData(data);
    if (nextChild())
        (this->*handler)();
    // The handler may have stopped early; the rest must be well formed as well.
    if (m_error.isEmpty() && m_xml.hasError())
        fail(i18n("a part of the file is damaged: %1, line %2")
                 .arg(file)
                 .arg(m_xml.lineNumber()));
    return m_error.isEmpty();
}

// --- Styles ---

namespace {

// Whether these properties change the look of the text in a way that a document here cannot have.
bool isSpecialText(const Properties &p)
{
    const auto differs = [&](const char *property, std::initializer_list<const char *> usual) {
        const QString value = p.value(QLatin1String(property));
        return !value.isEmpty() && std::none_of(usual.begin(), usual.end(), [&](const char *u) {
                   return value == QLatin1String(u);
               });
    };
    return differs("fo:font-variant", {"normal"}) || differs("fo:text-transform", {"none"}) ||
           differs("text:display", {"true"}) ||
           differs("style:text-underline-style", {"none", "solid"}) ||
           differs("style:text-underline-type", {"none", "single"}) ||
           differs("fo:letter-spacing", {"normal", "0cm", "0in", "0pt"}) ||
           differs("fo:text-shadow", {"none"}) || differs("style:text-outline", {"false"}) ||
           differs("style:font-relief", {"none"}) || differs("style:text-emphasize", {"none"}) ||
           differs("style:text-rotation-angle", {"0"}) || differs("style:text-scale", {"100%"});
}

bool isSpecialParagraph(const Properties &p)
{
    for (const char *border : {"fo:border", "fo:border-left", "fo:border-right", "fo:border-top",
                               "fo:border-bottom"}) {
        const QString value = p.value(QLatin1String(border));
        if (!value.isEmpty() && !value.contains(QLatin1String("none")))
            return true;
    }
    const QString height = p.value(QStringLiteral("fo:line-height"));
    double x = 0;
    return (!height.isEmpty() && height != QLatin1String("normal") &&
            !height.endsWith(QLatin1Char('%'))) ||
           (readLength(p.value(QStringLiteral("style:line-height-at-least")), x) && x > 0) ||
           (readLength(p.value(QStringLiteral("style:line-spacing")), x) && x > 0);
}

} // namespace

void Reader::readStyle(const QString &family)
{
    Style style;
    style.shown = attribute("style:display-name");
    const QString key = family + QLatin1Char('/') + attribute("style:name");
    style.parent = attribute("style:parent-style-name");
    if (!attribute("style:master-page-name").isEmpty())
        style.paragraph.insert(QStringLiteral("master-page"), attribute("style:master-page-name"));
    while (nextChild()) {
        const QString element = name();
        if (element == QLatin1String("style:text-properties")) {
            style.text = attributes();
            if (isSpecialText(style.text))
                style.text.insert(QStringLiteral("special"), QStringLiteral("true"));
        } else if (element == QLatin1String("style:paragraph-properties")) {
            const Properties own = attributes();
            for (auto it = own.constBegin(); it != own.constEnd(); ++it)
                style.paragraph.insert(it.key(), it.value());
            bool special = isSpecialParagraph(own);
            while (nextChild()) {
                const QString part = name();
                if (part == QLatin1String("style:tab-stops"))
                    while (nextChild()) {
                        special = true;
                        m_xml.skipCurrentElement();
                    }
                else {
                    special = special || part == QLatin1String("style:background-image") ||
                              (part == QLatin1String("style:drop-cap") &&
                               attribute("style:lines").toInt() > 1);
                    m_xml.skipCurrentElement();
                }
            }
            if (special)
                style.paragraph.insert(QStringLiteral("special"), QStringLiteral("true"));
            continue;
        } else if (element.endsWith(QLatin1String("-properties"))) {
            style.other = attributes();
            while (nextChild()) {
                if (name() == QLatin1String("style:columns") &&
                    attribute("fo:column-count").toInt() > 1)
                    style.other.insert(QStringLiteral("columns"), QStringLiteral("true"));
                m_xml.skipCurrentElement();
            }
            continue;
        }
        m_xml.skipCurrentElement();
    }
    m_styles.insert(key, style);
    m_resolved.clear();
}

void Reader::readListStyle()
{
    QHash<int, ListLevel> levels;
    const QString styleName = attribute("style:name");

    while (nextChild()) {
        const QString element = name();
        ListLevel level;
        const int number = attribute("text:level").toInt();
        if (element == QLatin1String("text:list-level-style-number")) {
            const QString type = attribute("style:num-format");
            level.style = type == QLatin1String("a")   ? QTextListFormat::ListLowerAlpha
                          : type == QLatin1String("A") ? QTextListFormat::ListUpperAlpha
                          : type == QLatin1String("i") ? QTextListFormat::ListLowerRoman
                          : type == QLatin1String("I") ? QTextListFormat::ListUpperRoman
                                                       : QTextListFormat::ListDecimal;
            level.prefix = attribute("style:num-prefix");
            level.suffix = attribute("style:num-suffix");
            level.otherStart = attribute("text:start-value").toInt() > 1;
        } else {
            const QString bullet = attribute("text:bullet-char");
            const ushort c = bullet.isEmpty() ? 0 : bullet[0].unicode();
            if (c == 0x25e6 || c == 0x25cb || c == 'o')
                level.style = QTextListFormat::ListCircle;
            else if (c == 0x25aa || c == 0x25a0 || c == 0x25fe)
                level.style = QTextListFormat::ListSquare;
        }
        levels.insert(number, level);
        m_xml.skipCurrentElement();
    }
    m_listStyles.insert(styleName, levels);
}

void Reader::readPageLayout()
{
    const QString layout = attribute("style:name");
    while (nextChild()) {
        const QString element = name();
        if (element == QLatin1String("style:page-layout-properties")) {
            m_pageLayouts.insert(layout, attributes());
            while (nextChild()) {
                if (name() == QLatin1String("style:columns") &&
                    attribute("fo:column-count").toInt() > 1)
                    lost(QT_TRANSLATE_NOOP("WordProc", "columns"));
                m_xml.skipCurrentElement();
            }
            continue;
        }
        if (element == QLatin1String("style:footer-style")) {
            while (nextChild()) {
                double height = 0;
                if (!readLength(attribute("fo:min-height"), height))
                    readLength(attribute("svg:height"), height);
                m_footerSpaces.insert(layout, height);
                m_xml.skipCurrentElement();
            }
            continue;
        }
        m_xml.skipCurrentElement();
    }
}

void Reader::readStyles()
{
    while (nextChild()) {
        const QString element = name();
        if (element == QLatin1String("style:style"))
            readStyle(attribute("style:family"));
        else if (element == QLatin1String("style:default-style"))
            readStyle(QStringLiteral("default-") + attribute("style:family"));
        else if (element == QLatin1String("text:list-style"))
            readListStyle();
        else if (element == QLatin1String("style:page-layout"))
            readPageLayout();
        else if (element == QLatin1String("style:font-face"))
        {
            Style face;
            face.other = attributes();
            m_styles.insert(QStringLiteral("font/") + attribute("style:name"), face);
            m_xml.skipCurrentElement();
        } else {
            m_xml.skipCurrentElement();
        }
    }
}

void Reader::readFooter(bool isHeader)
{
    bool number = false, more = false;
    int depth = 1;
    while (depth > 0 && !m_xml.atEnd()) {
        m_xml.readNext();
        if (m_xml.isStartElement()) {
            depth++;
            if (name() == QLatin1String("text:page-number")) {
                number = true;
                more = more || isHeader; // here it stands at the bottom
                m_xml.skipCurrentElement();
                depth--;
            }
            more = more || name().startsWith(QLatin1String("draw:"));
        } else if (m_xml.isEndElement()) {
            depth--;
        } else if (m_xml.isCharacters() && !m_xml.text().trimmed().isEmpty()) {
            more = true;
        }
    }
    m_pageNumbers = m_pageNumbers || number;
    if (more)
        lost(QT_TRANSLATE_NOOP("WordProc", "headers and footers"));
}

void Reader::readMasterStyles()
{
    bool first = true;
    while (nextChild()) {
        if (name() != QLatin1String("style:master-page")) {
            m_xml.skipCurrentElement();
            continue;
        }
        const QString layout = attribute("style:page-layout-name");
        m_masterPages.insert(attribute("style:name"), layout);
        if (first || attribute("style:name") == QLatin1String("Standard"))
            m_pageLayout = layout;
        first = false;
        while (nextChild()) {
            if (name().startsWith(QLatin1String("style:header")) ||
                name().startsWith(QLatin1String("style:footer")))
                readFooter(name().startsWith(QLatin1String("style:header")));
            else
                m_xml.skipCurrentElement();
        }
    }
}

void Reader::readStylesPart()
{
    while (nextChild()) {
        if (name() == QLatin1String("office:master-styles"))
            readMasterStyles();
        else
            readStyles();
    }
}

void Reader::readMetaPart()
{
    while (nextChild()) { // office:meta
        while (nextChild()) {
            if (name() == QLatin1String("dc:title"))
                m_document.setMetaInformation(
                    QTextDocument::DocumentTitle,
                    withoutControls(m_xml.readElementText(QXmlStreamReader::SkipChildElements)));
            else if (name() == QLatin1String("dc:subject") ||
                     name() == QLatin1String("dc:description") ||
                     name() == QLatin1String("meta:keyword") ||
                     name() == QLatin1String("meta:user-defined")) {
                if (skipElement())
                    lost(QT_TRANSLATE_NOOP("WordProc", "document properties other than the title"));
            } else
                m_xml.skipCurrentElement();
        }
    }
}

// The style with everything that it takes from its parents.
const Style &Reader::resolved(const QString &family, const QString &name)
{
    const QString key = family + QLatin1Char('/') + name;
    const auto known = m_resolved.constFind(key);
    if (known != m_resolved.constEnd())
        return *known;
    QList<Style> chain;
    QString next = name;

    while (!next.isEmpty() && chain.size() < 50) { // a style may be its own grandparent
        const auto found = m_styles.constFind(family + QLatin1Char('/') + next);
        if (found == m_styles.constEnd())
            break;
        chain.prepend(*found);
        next = found->parent;
    }
    Style result;
    for (const Style &style : chain) {
        putOver(result.text, style.text);
        for (auto it = style.paragraph.constBegin(); it != style.paragraph.constEnd(); ++it)
            result.paragraph.insert(it.key(), it.value());
        for (auto it = style.other.constBegin(); it != style.other.constEnd(); ++it)
            result.other.insert(it.key(), it.value());
    }
    return *m_resolved.insert(key, result);
}

Properties Reader::defaultText() const
{
    Properties p = m_styles.value(QStringLiteral("default-paragraph/")).text;
    // Black for everything is no choice of the author, it is what other programs start with.
    if (p.value(QStringLiteral("fo:color")) == QLatin1String("#000000"))
        p.remove(QStringLiteral("fo:color"));
    return p;
}

QTextCharFormat Reader::letters(const Properties &p) const
{
    QTextCharFormat format;
    static const QRegularExpression separator(QStringLiteral("\\s*,\\s*"));

    // The font: its name directly, or the name of a declaration.
    QString family = p.value(QStringLiteral("fo:font-family"));
    const QString face = p.value(QStringLiteral("style:font-name"));
    if (!face.isEmpty()) {
        family = m_styles.value(QStringLiteral("font/") + face)
                     .other.value(QStringLiteral("svg:font-family"), face);
    }
    QStringList families;
    for (QString name : family.split(separator)) {
        name = name.remove(QLatin1Char('\'')).remove(QLatin1Char('"')).trimmed();
        if (!name.isEmpty())
            families << name;
    }
    if (!families.isEmpty() && families != QStringList(defaultFont().family()))
        setFontFamilies(format, families);

    double size = 0;
    if (readLength(p.value(QStringLiteral("fo:font-size")), size) && size > 0) {
        size = qRound(size / pixelsPerPoint * 100) / 100.0;
        if (qAbs(size - defaultFont().pointSizeF()) > 0.001)
            format.setFontPointSize(size);
    }
    const QString weight = p.value(QStringLiteral("fo:font-weight"));
    if (weight == QLatin1String("bold") || weight.toInt() >= 600)
        format.setFontWeight(QFont::Bold);
    const QString slant = p.value(QStringLiteral("fo:font-style"));
    if (slant == QLatin1String("italic") || slant == QLatin1String("oblique"))
        format.setFontItalic(true);
    const auto drawn = [&](const char *property) {
        const QString value = p.value(QLatin1String(property));
        return !value.isEmpty() && value != QLatin1String("none");
    };
    if (drawn("style:text-underline-style"))
        format.setFontUnderline(true);
    if (drawn("style:text-line-through-style") || drawn("style:text-line-through-type"))
        format.setFontStrikeOut(true);
    const QString position = p.value(QStringLiteral("style:text-position"));
    if (position.startsWith(QLatin1String("super")))
        format.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
    else if (position.startsWith(QLatin1String("sub")))
        format.setVerticalAlignment(QTextCharFormat::AlignSubScript);
    else if (position.contains(QLatin1Char('%')) && !position.startsWith(QLatin1Char('0')))
        format.setVerticalAlignment(position.startsWith(QLatin1Char('-'))
                                        ? QTextCharFormat::AlignSubScript
                                        : QTextCharFormat::AlignSuperScript);
    const QColor color(p.value(QStringLiteral("fo:color")));
    // "Automatic" is the colour of the paper reversed; the value beside it does not count.
    if (color.isValid() && p.value(QStringLiteral("style:use-window-font-color")) != QLatin1String("true"))
        format.setForeground(color);
    const QColor back(p.value(QStringLiteral("fo:background-color")));
    if (back.isValid() && back.alpha() == 255)
        format.setBackground(back);
    return format;
}

QTextBlockFormat Reader::paragraph(const QString &styleName, int level)
{
    const Properties p = resolved(QStringLiteral("paragraph"), styleName).paragraph;
    QTextBlockFormat format;

    // The name of the style, or of one that it is made from, tells what the paragraph is.
    QString next = styleName;
    bool quote = false;
    for (int i = 0; i < 50 && !next.isEmpty(); i++) {
        if (next == QLatin1String("Title") && level == 0) {
            format.setProperty(titleProperty, true);
            break;
        }
        if (next == QLatin1String("Horizontal_20_Line")) {
            format.setProperty(QTextFormat::BlockTrailingHorizontalRulerWidth,
                               QTextLength(QTextLength::PercentageLength, 100));
            break;
        }
        if (next == QLatin1String("Quotations"))
            quote = true;
        if (next == QLatin1String("Preformatted_20_Text"))
            format.setNonBreakableLines(true);
        const Style style = m_styles.value(QStringLiteral("paragraph/") + next);
        // The language of program code is written as the name of a style.
        if (style.parent == QLatin1String("Preformatted_20_Text") &&
            style.shown.startsWith(codeStyle())) {
            format.setProperty(QTextFormat::BlockCodeLanguage, style.shown.mid(codeStyle().size()));
            format.setProperty(QTextFormat::BlockCodeFence, QStringLiteral("`"));
        }
        next = style.parent;
    }
    if (level > 0)
        format.setHeadingLevel(qMin(level, 6));

    const QString align = p.value(QStringLiteral("fo:text-align"));
    if (align == QLatin1String("center"))
        format.setAlignment(Qt::AlignHCenter);
    else if (align == QLatin1String("end") || align == QLatin1String("right"))
        format.setAlignment(Qt::AlignRight);
    else if (align == QLatin1String("justify"))
        format.setAlignment(Qt::AlignJustify);
    else if (align == QLatin1String("start") || align == QLatin1String("left"))
        format.setAlignment(Qt::AlignLeft);

    double x = 0, all = 0;
    readLength(p.value(QStringLiteral("fo:margin")), all);
    const auto margin = [&](const char *side) {
        double length = all;
        readLength(p.value(QLatin1String(side)), length);
        return length;
    };
    if (margin("fo:margin-left") != 0)
        format.setLeftMargin(margin("fo:margin-left"));
    if (margin("fo:margin-right") != 0)
        format.setRightMargin(margin("fo:margin-right"));
    if (margin("fo:margin-top") != 0)
        format.setTopMargin(margin("fo:margin-top"));
    if (margin("fo:margin-bottom") != 0)
        format.setBottomMargin(margin("fo:margin-bottom"));
    if (quote) // one step for each level, as in Markdown
        format.setProperty(QTextFormat::BlockQuoteLevel, qMax(1, qRound(format.leftMargin() / 40)));
    if (p.contains(QStringLiteral("special")) &&
        !format.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth))
        lost(specialFormat);
    if (readLength(p.value(QStringLiteral("fo:text-indent")), x) && x != 0)
        format.setTextIndent(x);
    QString height = p.value(QStringLiteral("fo:line-height"));
    if (height.endsWith(QLatin1Char('%'))) {
        height.chop(1);
        const double percent = height.toDouble();
        if (percent >= 10 && percent <= 1000 && qAbs(percent - 100) > 0.01)
            format.setLineHeight(percent, QTextBlockFormat::ProportionalHeight);
    }
    const QColor back(p.value(QStringLiteral("fo:background-color")));
    if (back.isValid() && back.alpha() == 255)
        format.setBackground(back);
    if (p.value(QStringLiteral("fo:break-before")) == QLatin1String("page"))
        format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
    else if (p.value(QStringLiteral("fo:break-after")) == QLatin1String("page"))
        format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysAfter);
    if (p.value(QStringLiteral("style:writing-mode")).startsWith(QLatin1String("rl")))
        format.setLayoutDirection(Qt::RightToLeft);
    return format;
}

// --- Content ---

void Reader::startParagraph(const QTextBlockFormat &block, const QTextCharFormat &format)
{
    if (++m_paragraphs > maxParagraphs)
        fail(i18n("it is too large"));
    if (m_needBlock) {
        m_cursor.insertBlock(block, format);
    } else {
        m_cursor.setBlockFormat(block);
        m_cursor.setBlockCharFormat(format);
    }
    m_cursor.setCharFormat(format);
    m_needBlock = true;
    m_afterSpace = true;

    if (m_lists.isEmpty())
        return;
    List &here = m_lists.last();
    if (!here.newItem) {
        // A second paragraph of an item has no mark, but stands below the text of the first one.
        QTextBlockFormat indented = m_cursor.blockFormat();
        indented.setLeftMargin(indented.leftMargin() + 40.0 * int(m_lists.size()));
        m_cursor.setBlockFormat(indented);
        return;
    }
    here.newItem = false;
    if (here.list) {
        m_listSteps += here.list->count();
        if (m_listSteps > maxListSteps)
            fail(i18n("it is too large"));
        here.list->add(m_cursor.block());
        return;
    }
    const int level = int(m_lists.size());
    const QHash<int, ListLevel> levels = m_listStyles.value(here.style);
    const ListLevel look = levels.value(level);
    QTextListFormat list;
    list.setIndent(level);
    list.setStyle(look.style);
    if (isNumbered(look.style)) {
        if (!look.prefix.isEmpty())
            list.setNumberPrefix(look.prefix);
        if (look.suffix != QLatin1String("."))
            list.setNumberSuffix(look.suffix);
        if (look.otherStart)
            lost(QT_TRANSLATE_NOOP("WordProc", "lists that do not start with 1"));
    }
    here.list = m_cursor.createList(list);
    m_lastLists.insert(here.style + QString::number(level), here.list);
}

void Reader::insert(const QString &text)
{
    if (!text.isEmpty())
        m_cursor.insertText(withoutControls(text), m_letters);
}

void Reader::readInline(int depth, const Properties &properties, const QString &link)
{
    if (depth > maxDepth) {
        fail(i18n("its parts are nested too deeply"));
        return;
    }
    const auto useFormat = [&] {
        m_letters = letters(properties);
        if (properties.contains(QStringLiteral("special")))
            lost(specialFormat);
        if (!link.isEmpty()) {
            m_letters.setAnchor(true);
            m_letters.setAnchorHref(link);
            if (properties.contains(QStringLiteral("title")))
                m_letters.setToolTip(properties.value(QStringLiteral("title")));
        }
    };
    useFormat();
    while (!m_xml.atEnd() && m_error.isEmpty()) {
        m_xml.readNext();
        if (m_xml.isEndElement())
            return;
        if (m_xml.isCharacters()) {
            // Any number of spaces and line ends in the file is one space in the text.
            QString plain;
            for (const QChar c : m_xml.text()) {
                const bool space = c == QLatin1Char(' ') || c == QLatin1Char('\t') ||
                                   c == QLatin1Char('\n') || c == QLatin1Char('\r');
                if (!space)
                    plain += c;
                else if (!m_afterSpace)
                    plain += QLatin1Char(' ');
                m_afterSpace = space;
            }
            insert(plain);
            continue;
        }
        if (!m_xml.isStartElement())
            continue;
        if (!countElement())
            return;
        const QString element = name();
        if (element == QLatin1String("text:span")) {
            Properties inner = properties;
            putOver(inner, resolved(QStringLiteral("text"), attribute("text:style-name")).text);
            readInline(depth + 1, inner, link);
            useFormat();
        } else if (element == QLatin1String("text:a")) {
            const QString address = attribute("xlink:href");
            Properties inner = properties;
            if (isSafeLink(address)) // spans inside of the link can change its look
                putOver(inner, {{QStringLiteral("fo:color"), linkColor().name()},
                                {QStringLiteral("style:text-underline-style"),
                                 QStringLiteral("solid")}});
            else if (!address.isEmpty())
                lost(QT_TRANSLATE_NOOP("WordProc", "links to other kinds of addresses"));
            inner.remove(QStringLiteral("title"));
            if (!attribute("office:title").isEmpty())
                inner.insert(QStringLiteral("title"), withoutControls(attribute("office:title")));
            readInline(depth + 1, inner, isSafeLink(address) ? address : link);
            useFormat();
        } else if (element == QLatin1String("draw:a")) {
            const QString address = attribute("xlink:href"); // around a picture
            readInline(depth + 1, properties, isSafeLink(address) ? address : link);
            useFormat();
        } else if (element == QLatin1String("text:s")) {
            const QString count = attribute("text:c");
            const int n = count.isEmpty() ? 1 : count.toInt();
            m_extraSpaces += qBound(0, n, maxExtraSpaces + 1);
            if (m_extraSpaces > maxExtraSpaces)
                fail(i18n("it is too large"));
            else
                insert(QString(qMax(0, n), QLatin1Char(' ')));
            m_afterSpace = true;
            m_xml.skipCurrentElement();
        } else if (element == QLatin1String("text:tab")) {
            insert(QStringLiteral("\t"));
            m_afterSpace = false;
            m_xml.skipCurrentElement();
        } else if (element == QLatin1String("text:line-break")) {
            m_cursor.insertText(QString(QChar(QChar::LineSeparator)), m_letters);
            m_afterSpace = true;
            m_xml.skipCurrentElement();
        } else if (element == QLatin1String("draw:frame")) {
            readFrame(depth + 1);
        } else if (element == QLatin1String("text:note")) {
            lost(QT_TRANSLATE_NOOP("WordProc", "footnotes"));
            m_xml.skipCurrentElement();
        } else if (element == QLatin1String("office:annotation") ||
                   element == QLatin1String("office:annotation-end")) {
            lost(QT_TRANSLATE_NOOP("WordProc", "comments"));
            m_xml.skipCurrentElement();
        } else if (element.startsWith(QLatin1String("draw:"))) {
            lost(QT_TRANSLATE_NOOP("WordProc", "drawings and objects"));
            m_xml.skipCurrentElement();
        } else if (element.startsWith(QLatin1String("text:bookmark")) ||
                   element.startsWith(QLatin1String("text:reference-mark"))) {
            if (element != QLatin1String("text:bookmark-ref")) {
                lost(QT_TRANSLATE_NOOP("WordProc", "bookmarks"));
                m_xml.skipCurrentElement();
                continue;
            }
            lost(QT_TRANSLATE_NOOP("WordProc", "fields"));
            readInline(depth + 1, properties, link);
            useFormat();
        } else if (element.startsWith(QLatin1String("text:change")) ||
                   element == QLatin1String("text:soft-page-break") ||
                   element == QLatin1String("text:number") ||
                   element == QLatin1String("text:ruby-text")) {
            m_xml.skipCurrentElement();
        } else {
            // Fields such as the date: their last value is ordinary text here.
            if (element.startsWith(QLatin1String("text:")) &&
                !element.startsWith(QLatin1String("text:ruby")) &&
                element != QLatin1String("text:meta"))
                lost(QT_TRANSLATE_NOOP("WordProc", "fields"));
            readInline(depth + 1, properties, link);
            useFormat();
        }
    }
}

void Reader::readFrame(int depth)
{
    double width = 0, height = 0;
    readLength(attribute("svg:width"), width);
    readLength(attribute("svg:height"), height);
    if (depth > maxDepth) {
        fail(i18n("its parts are nested too deeply"));
        return;
    }
    bool done = false;
    QString instead;
    int place = -1;
    while (nextChild()) {
        if (name() == QLatin1String("svg:title")) {
            instead = withoutControls(m_xml.readElementText(QXmlStreamReader::SkipChildElements));
            continue;
        }
        if (name() == QLatin1String("draw:image") && !done) {
            const QString path = attribute("xlink:href");
            bool ok = false;
            QByteArray data;
            // Only pictures inside of the file; nothing outside is ever opened.
            if (m_zip.contains(path))
                data = m_zip.read(path, maxPictureSize, &ok);
            m_pictureBytes += data.size();
            if (m_pictureBytes > maxAllPictures) {
                fail(i18n("it is too large"));
                return;
            }
            const QString picture = ok ? m_document.addPicture(data) : QString();
            if (picture.isEmpty()) {
                lost(QT_TRANSLATE_NOOP("WordProc", "pictures"));
            } else {
                QTextImageFormat image;
                image.merge(m_letters);
                image.setObjectType(QTextFormat::ImageObject);
                image.setName(picture);
                const QSizeF natural = m_document.picture(picture).image.size();
                if (width > 0 && qAbs(width - natural.width()) > 0.5)
                    image.setWidth(width);
                if (height > 0 && qAbs(height - natural.height()) > 0.5)
                    image.setHeight(height);
                place = m_cursor.position();
                m_cursor.insertImage(image);
                m_afterSpace = false;
                done = true;
            }
        } else if (name() == QLatin1String("draw:text-box")) {
            lost(QT_TRANSLATE_NOOP("WordProc", "text boxes"));
        } else if (name().startsWith(QLatin1String("draw:")) && !done) {
            lost(QT_TRANSLATE_NOOP("WordProc", "drawings and objects"));
        }
        m_xml.skipCurrentElement();
    }
    if (place < 0 || instead.isEmpty())
        return;
    QTextCursor cursor(&m_document);
    cursor.setPosition(place);
    cursor.setPosition(place + 1, QTextCursor::KeepAnchor);
    QTextCharFormat format;
    format.setProperty(QTextFormat::ImageAltText, instead);
    cursor.mergeCharFormat(format);
}

void Reader::readParagraph(int depth, int headingLevel)
{
    const QString styleName = attribute("text:style-name");
    const Style style = resolved(QStringLiteral("paragraph"), styleName);
    const QString page = style.paragraph.value(QStringLiteral("master-page"));
    Properties text = defaultText();

    if (!text.contains(QStringLiteral("fo:font-size")))
        text.insert(QStringLiteral("fo:font-size"), QStringLiteral("12pt"));
    putOver(text, style.text);
    QTextBlockFormat format = paragraph(styleName, headingLevel);
    if (!page.isEmpty() && m_masterPages.contains(page)) {
        const QString layout = m_masterPages.value(page);
        if (m_paragraphs == 0)
            m_pageLayout = layout; // the text begins on such a page
        else
            format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        if (layout != m_pageLayout)
            lost(QT_TRANSLATE_NOOP("WordProc", "pages of different formats"));
    }
    startParagraph(format, letters(text));
    readInline(depth + 1, text, QString());
}

void Reader::readList(int depth)
{
    List list;
    const int level = int(m_lists.size()) + 1;
    list.style = attribute("text:style-name");
    if (list.style.isEmpty() && !m_lists.isEmpty())
        list.style = m_lists.last().style;
    const QString id = attribute("xml:id"), before = attribute("text:continue-list");
    if (!before.isEmpty() && m_listIds.contains(before))
        list.list = m_listIds.value(before);
    else if (attribute("text:continue-numbering") == QLatin1String("true"))
        list.list = m_lastLists.value(list.style + QString::number(level));
    m_lists << list;
    while (nextChild()) {
        if (name() == QLatin1String("text:list-item") || name() == QLatin1String("text:list-header")) {
            m_lists.last().newItem = name() == QLatin1String("text:list-item");
            if (attribute("text:start-value").toInt() > 1)
                lost(QT_TRANSLATE_NOOP("WordProc", "lists that do not start with 1"));
            readBlocks(depth + 1);
        } else {
            m_xml.skipCurrentElement();
        }
    }
    if (!id.isEmpty() && m_lists.last().list)
        m_listIds.insert(id, m_lists.last().list);
    m_lists.removeLast();
}

void Reader::readTable(int depth)
{
    const QTextCharFormat letters = m_letters;
    const int rows = qMax(1, m_rows.value(m_xml.characterOffset()));
    const Style style = resolved(QStringLiteral("table"), attribute("table:style-name"));
    QTextTableFormat format;
    QVector<double> widths;
    QList<Properties> cellLooks;
    struct Merge {
        int row, column, rows, columns;
    };
    QList<Merge> merges;
    QTextTable *table = nullptr;
    int row = 0, columns = 0, headerRows = 0, inHeader = 0, groups = 0;
    const QList<List> outer = m_lists;

    if (++m_tableDepth > maxTableDepth || depth > maxDepth) {
        fail(i18n("its parts are nested too deeply"));
        return;
    }
    m_lists.clear();

    const auto makeTable = [&](int count) {
        columns = count;
        // An empty paragraph of the file must stay visible, so the hidden one is put behind it.
        if (m_needBlock && isHiddenBeforeTable(m_cursor.block()))
            m_cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
        format.setCellSpacing(0);
        format.setBorderCollapse(true);
        format.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
        if (qint64(rows) * columns > maxCells)
            fail(i18n("it is too large"));
        else
            table = m_cursor.insertTable(rows, columns, format);
    };
    // Rows can stand inside of groups and headers; they are read as if they stood in the table.
    while (m_error.isEmpty() && !m_xml.atEnd()) {
        if (!nextChild()) {
            if (groups == 0)
                break;
            groups--;
            if (inHeader > groups)
                inHeader = 0;
            continue;
        }
        const QString element = name();
        if (element == QLatin1String("table:table-column")) {
            const int n = qBound(1, attribute("table:number-columns-repeated").toInt(), maxColumns);
            const Properties p =
                resolved(QStringLiteral("table-column"), attribute("table:style-name")).other;
            double width = 0;
            QString relative = p.value(QStringLiteral("style:rel-column-width"));
            if (!readLength(p.value(QStringLiteral("style:column-width")), width) &&
                relative.endsWith(QLatin1Char('*'))) {
                relative.chop(1);
                width = relative.toDouble();
            }
            for (int i = 0; i < n && widths.size() < maxColumns; i++)
                widths << qMax(0.0, width);
            m_xml.skipCurrentElement();
        } else if (element == QLatin1String("table:table-row")) {
            const int cellDepth = depth + groups + 2;
            if (attribute("table:number-rows-repeated").toInt() > 1)
                lost(unknownPart);
            QList<Properties> cells;
            int column = 0;
            while (nextChild()) {
                const QString cell = name();
                const int repeated =
                    qBound(1, attribute("table:number-columns-repeated").toInt(), maxColumns);
                if (cell == QLatin1String("table:covered-table-cell")) {
                    column += repeated;
                    m_xml.skipCurrentElement();
                    continue;
                }
                if (cell != QLatin1String("table:table-cell")) {
                    m_xml.skipCurrentElement();
                    continue;
                }
                if (!table)
                    makeTable(qBound(1, int(widths.size()), maxColumns));
                if (!table)
                    return;
                if (++m_cells > maxCells || row >= rows || column >= maxColumns ||
                    (column >= columns && qint64(rows) * (column + 1) > maxCells)) {
                    fail(i18n("it is too large"));
                    return;
                }
                if (column >= columns) {
                    table->appendColumns(column + 1 - columns);
                    columns = column + 1;
                }
                const Merge merge = {row, column,
                                     qBound(1, attribute("table:number-rows-spanned").toInt(), maxCells),
                                     qBound(1, attribute("table:number-columns-spanned").toInt(),
                                            maxColumns)};
                if (merge.rows > 1 || merge.columns > 1)
                    merges << merge;
                const Properties look =
                    resolved(QStringLiteral("table-cell"), attribute("table:style-name")).other;
                QTextTableCell target = table->cellAt(row, column);
                cells << look;
                m_cursor = target.firstCursorPosition();
                m_needBlock = false;
                readBlocks(cellDepth);
                // Qt keeps the format of a cell and that of its first paragraph in the same place,
                // so the cell comes second.
                QTextTableCellFormat cellFormat = target.format().toTableCellFormat();
                const QColor back(look.value(QStringLiteral("fo:background-color")));
                if (back.isValid() && back.alpha() == 255)
                    cellFormat.setBackground(back);
                const QString vertical = look.value(QStringLiteral("style:vertical-align"));
                if (vertical == QLatin1String("middle"))
                    cellFormat.setVerticalAlignment(QTextCharFormat::AlignMiddle);
                else if (vertical == QLatin1String("bottom"))
                    cellFormat.setVerticalAlignment(QTextCharFormat::AlignBottom);
                target.setFormat(cellFormat);
                if (repeated > 1 && target.lastPosition() > target.firstPosition())
                    lost(unknownPart);
                column += repeated;
            }
            cellLooks += cells;
            if (inHeader)
                headerRows++;
            row++;
        } else if (element == QLatin1String("table:table-header-rows") ||
                   element == QLatin1String("table:table-rows") ||
                   element == QLatin1String("table:table-row-group") ||
                   element == QLatin1String("table:table-columns") ||
                   element == QLatin1String("table:table-column-group") ||
                   element == QLatin1String("table:table-header-columns")) {
            if (++groups > maxDepth) {
                fail(i18n("its parts are nested too deeply"));
                return;
            }
            if (element == QLatin1String("table:table-header-rows"))
                inHeader = groups;
        } else {
            m_xml.skipCurrentElement();
        }
    }
    m_tableDepth--;
    m_lists = outer;
    m_letters = letters;
    if (!table)
        return;
    for (const Merge &m : merges)
        table->mergeCells(m.row, m.column, qMin(m.rows, table->rows() - m.row),
                          qMin(m.columns, table->columns() - m.column));

    // Qt has one border and one padding for the whole table: those of the first cell that has any.
    double border = 0, padding = 0;
    QColor color(Qt::black);
    for (const Properties &look : cellLooks) {
        for (const char *side : {"fo:border", "fo:border-left", "fo:border-bottom"}) {
            const QStringList parts = look.value(QLatin1String(side)).split(QLatin1Char(' '));
            double width = 0;
            if (parts.size() < 3 || border > 0 || parts[1] == QLatin1String("none") ||
                !readLength(parts[0], width))
                continue;
            border = qMax(1.0, width);
            if (QColor(parts[2]).isValid())
                color = QColor(parts[2]);
        }
        for (const char *side : {"fo:padding", "fo:padding-left"})
            if (padding <= 0)
                readLength(look.value(QLatin1String(side)), padding);
        if (border > 0 && padding > 0)
            break;
    }
    format.setBorder(border);
    format.setBorderBrush(color);
    format.setCellPadding(qBound(0.0, padding, 100.0));
    format.setHeaderRowCount(headerRows);
    const QString align = style.other.value(QStringLiteral("table:align"));
    if (align == QLatin1String("center"))
        format.setAlignment(Qt::AlignHCenter);
    else if (align == QLatin1String("right"))
        format.setAlignment(Qt::AlignRight);
    QString relative = style.other.value(QStringLiteral("style:rel-width"));
    double width = 0;
    if (relative.endsWith(QLatin1Char('%'))) {
        relative.chop(1);
        format.setWidth(QTextLength(QTextLength::PercentageLength,
                                    qBound(1.0, relative.toDouble(), 100.0)));
    } else if (align != QLatin1String("margins") &&
               readLength(style.other.value(QStringLiteral("style:width")), width) && width > 0) {
        format.setWidth(QTextLength(QTextLength::FixedLength, width));
    } else {
        format.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    }
    double sum = 0;
    for (double w : widths)
        sum += w;
    if (sum > 0 && widths.size() == table->columns()) {
        QVector<QTextLength> lengths;
        for (double w : widths)
            lengths << QTextLength(QTextLength::PercentageLength, 100 * w / sum);
        format.setColumnWidthConstraints(lengths);
    }
    table->setFormat(format);
    // Qt has made an empty paragraph behind the table, which the next one uses.
    m_cursor = table->lastCursorPosition();
    m_cursor.movePosition(QTextCursor::NextBlock);
    m_needBlock = false;
}

void Reader::readBlocks(int depth)
{
    if (depth > maxDepth) {
        fail(i18n("its parts are nested too deeply"));
        return;
    }
    while (nextChild()) {
        const QString element = name();
        if (element == QLatin1String("text:p")) {
            readParagraph(depth + 1, 0);
        } else if (element == QLatin1String("text:h")) {
            readParagraph(depth + 1, qMax(1, attribute("text:outline-level").toInt()));
        } else if (element == QLatin1String("text:list")) {
            readList(depth + 1);
        } else if (element == QLatin1String("table:table")) {
            readTable(depth + 1);
        } else if (element == QLatin1String("text:section")) {
            if (resolved(QStringLiteral("section"), attribute("text:style-name"))
                    .other.contains(QStringLiteral("columns")))
                lost(QT_TRANSLATE_NOOP("WordProc", "columns"));
            if (attribute("text:display") == QLatin1String("none"))
                lost(specialFormat);
            readBlocks(depth + 1);
        } else if (element == QLatin1String("text:numbered-paragraph")) {
            lost(QT_TRANSLATE_NOOP("WordProc", "lists"));
            readBlocks(depth + 1);
        } else if (element == QLatin1String("text:tracked-changes")) {
            lost(QT_TRANSLATE_NOOP("WordProc", "tracked changes"));
            m_xml.skipCurrentElement();
        } else if (element.startsWith(QLatin1String("text:")) &&
                   (element.endsWith(QLatin1String("-index")) ||
                    element == QLatin1String("text:table-of-content") ||
                    element == QLatin1String("text:bibliography"))) {
            lost(QT_TRANSLATE_NOOP("WordProc", "tables of contents (kept as text)"));
            while (nextChild()) {
                if (name() == QLatin1String("text:index-body"))
                    readBlocks(depth + 2);
                else
                    m_xml.skipCurrentElement();
            }
        } else if (element == QLatin1String("text:index-title")) {
            readBlocks(depth + 1);
        } else if (element.startsWith(QLatin1String("draw:"))) {
            lost(QT_TRANSLATE_NOOP("WordProc", "drawings and objects"));
            m_xml.skipCurrentElement();
        } else if (element == QLatin1String("office:forms")) {
            while (nextChild()) {
                lost(QT_TRANSLATE_NOOP("WordProc", "scripts, forms and embedded objects"));
                m_xml.skipCurrentElement();
            }
        } else if (element == QLatin1String("text:number")) {
            m_xml.skipCurrentElement(); // of a list, as another program has counted it
        } else if (skipElement()) { // most are declarations without any text
            lost(unknownPart);
        }
    }
}

void Reader::readContentPart()
{
    while (nextChild()) {
        if (name() != QLatin1String("office:body")) {
            readStyles();
            continue;
        }
        while (nextChild()) {
            if (name() == QLatin1String("office:text"))
                readBlocks(0);
            else
                m_xml.skipCurrentElement();
        }
    }
}

QString Reader::read()
{
    if (!m_zip.isValid())
        return i18n("the file is damaged or cut off");
    if (m_zip.read(QStringLiteral("META-INF/manifest.xml"), maxXmlSize)
            .contains("encryption-data"))
        return i18n("it is protected with a password");
    if (!m_zip.contains(QStringLiteral("content.xml")))
        return i18n("the file is damaged: it has no content");

    m_document.setUndoRedoEnabled(false);
    readPart(QStringLiteral("styles.xml"), &Reader::readStylesPart);
    if (m_error.isEmpty())
        readPart(QStringLiteral("meta.xml"), &Reader::readMetaPart);
    if (m_error.isEmpty()) {
        m_cursor.beginEditBlock(); // the layout is made once, at the end
        readPart(QStringLiteral("content.xml"), &Reader::readContentPart);
        m_cursor.endEditBlock();
    }
    if (!m_error.isEmpty())
        return m_error;
    readCheckBoxes(m_document);

    const Properties p = m_pageLayouts.value(m_pageLayout);
    double width = 0, height = 0;
    if (readLength(p.value(QStringLiteral("fo:page-width")), width) &&
        readLength(p.value(QStringLiteral("fo:page-height")), height) && width > 0 && height > 0) {
        PageSetup page;
        const auto millimetres = [&](const char *side) {
            double x = 0;
            if (!readLength(p.value(QLatin1String(side)), x))
                readLength(p.value(QStringLiteral("fo:margin")), x);
            return x / pixelsPerCm * 10;
        };
        page.paper = QSizeF(width / pixelsPerCm * 10, height / pixelsPerCm * 10);
        page.margins = QMarginsF(millimetres("fo:margin-left"), millimetres("fo:margin-top"),
                                 millimetres("fo:margin-right"),
                                 millimetres("fo:margin-bottom") +
                                     m_footerSpaces.value(m_pageLayout) / pixelsPerCm * 10);
        page.pageNumbers = m_pageNumbers;
        m_document.setPageSetup(page);
    }
    return QString();
}

} // namespace

QString readOdt(const QByteArray &data, Document &document)
{
    return Reader(data, document).read();
}

} // namespace wordproc
