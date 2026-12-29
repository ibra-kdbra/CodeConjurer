#include "odt.h"

#include "editing.h"
#include "picture.h"
#include "zip.h"

#include <QBuffer>
#include <QTextFrame>
#include <QTextTable>
#include <QXmlStreamWriter>

namespace wordproc {

namespace {

const char rootAttributes[] =
    " xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\""
    " xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\""
    " xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\""
    " xmlns:table=\"urn:oasis:names:tc:opendocument:xmlns:table:1.0\""
    " xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\""
    " xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\""
    " xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\""
    " xmlns:meta=\"urn:oasis:names:tc:opendocument:xmlns:meta:1.0\""
    " xmlns:dc=\"http://purl.org/dc/elements/1.1/\""
    " xmlns:xlink=\"http://www.w3.org/1999/xlink\""
    " office:version=\"1.2\"";

const char xmlStart[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";

QString number(double value)
{
    // Four digits are enough for a thousandth of a millimetre; no exponents.
    QString text = QString::number(value, 'f', 4);
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text == QLatin1String("-0") ? QStringLiteral("0") : text;
}

QString cm(double pixels)
{
    return number(pixels / pixelsPerCm) + QStringLiteral("cm");
}

QString mm(double value)
{
    return number(value / 10) + QStringLiteral("cm");
}

// Builds one part of the file as text. QXmlStreamWriter takes care of the special characters.
class Xml
{
public:
    Xml() : m_writer(&m_text) {}

    void start(const char *name) { m_writer.writeStartElement(QLatin1String(name)); }
    void end() { m_writer.writeEndElement(); }
    void attribute(const char *name, const QString &value)
    {
        m_writer.writeAttribute(QLatin1String(name), withoutControls(value));
    }
    void attribute(const char *name, const char *value)
    {
        m_writer.writeAttribute(QLatin1String(name), QLatin1String(value));
    }
    void text(const QString &value) { m_writer.writeCharacters(value); }
    void element(const char *name, const QString &content)
    {
        start(name);
        text(withoutControls(content));
        end();
    }
    // Everything so far. The writer closes the start of the last element only with the next call.
    QByteArray result()
    {
        m_writer.writeCharacters(QString());
        return m_text.toUtf8();
    }

private:
    QString m_text;
    QXmlStreamWriter m_writer;
};

// The properties of text that the file can hold, with the values that really apply.
struct Letters {
    QStringList families;
    double size = 0;
    bool bold = false, italic = false, underline = false, strikeOut = false;
    int script = 0;
    QColor color, background;

    explicit Letters(const QTextCharFormat &format)
    {
        families = fontFamilies(format);
        if (families.isEmpty())
            families << defaultFont().family();
        size = fontSize(format);
        bold = format.fontWeight() >= QFont::DemiBold;
        italic = format.fontItalic();
        underline = format.fontUnderline();
        strikeOut = format.fontStrikeOut();
        if (format.verticalAlignment() == QTextCharFormat::AlignSuperScript)
            script = 1;
        else if (format.verticalAlignment() == QTextCharFormat::AlignSubScript)
            script = -1;
        if (format.foreground().style() != Qt::NoBrush)
            color = format.foreground().color();
        if (format.background().style() != Qt::NoBrush)
            background = format.background().color();
    }
};

class Writer
{
public:
    explicit Writer(const Document &document) : m_document(document) {}
    QByteArray write();

private:
    // The names of the automatic styles: the same description gets the same name.
    QString styleName(const char *prefix, const char *family, const QString &parent,
                      const QByteArray &properties);
    static QByteArray textProperties(const QTextCharFormat &format, const QTextCharFormat &base);
    static QByteArray paragraphProperties(const QTextBlockFormat &format,
                                          const QTextBlockFormat &base);
    QString parentStyle(const QTextBlockFormat &format);

    void writeFrame(QTextFrame::iterator it);
    void writeBlock(const QTextBlock &block, const QTextFrame *follower);
    void writeParagraph(const QTextBlock &block);
    void writeText(const QString &text, bool &afterSpace, bool lastPiece);
    void writePicture(const QTextImageFormat &format);
    void writeTable(const QTextTable *table);
    void setList(const QTextList *list, int level);
    QString listStyle(const QTextList *list);
    QByteArray content();
    QByteArray styles();
    QByteArray meta() const;

    const Document &m_document;
    Xml m_body;
    QHash<QByteArray, QString> m_names;
    QHash<QByteArray, int> m_counters;
    QByteArray m_styles;
    QHash<const QTextList *, QString> m_listStyles;
    QHash<const QTextList *, int> m_listNumbers; // the last element that was written for a list
    int m_lists = 0, m_tables = 0, m_pictures = 0;
    struct OpenList {
        const QTextList *list;
        int depth;
    };
    QList<OpenList> m_open;
    QMap<QString, Document::Picture> m_files;
    QStringList m_languages; // of program code
};

QString Writer::styleName(const char *prefix, const char *family, const QString &parent,
                          const QByteArray &properties)
{
    const QByteArray key = QByteArray(family) + '|' + parent.toUtf8() + '|' + properties;
    QString &name = m_names[key];

    if (name.isEmpty()) {
        name = QLatin1String(prefix) + QString::number(++m_counters[prefix]);
        m_styles += "<style:style style:name=\"" + name.toUtf8() + "\" style:family=\"" + family + '"';
        if (!parent.isEmpty())
            m_styles += " style:parent-style-name=\"" + parent.toUtf8() + '"';
        m_styles += '>' + properties + "</style:style>\n";
    }
    return name;
}

QByteArray Writer::textProperties(const QTextCharFormat &format, const QTextCharFormat &base)
{
    const Letters now(format), usual(base);
    const bool link = format.isAnchor() && !format.anchorHref().isEmpty();
    Xml xml;
    bool any = false;
    const auto put = [&](const char *name, const QString &value) {
        if (!any)
            xml.start("style:text-properties");
        any = true;
        xml.attribute(name, value);
    };
    // Western, Asian and complex scripts have separate properties; here they are always the same.
    const auto putAll = [&](const char *name, const QString &value) {
        put(name, value);
        const QByteArray style = QByteArray(name).replace("fo:", "style:");
        put((style + "-asian").constData(), value);
        put((style + "-complex").constData(), value);
    };

    if (now.families != usual.families) {
        QStringList quoted;
        for (QString family : now.families)
            quoted << QLatin1Char('\'') + family.remove(QLatin1Char('\'')) + QLatin1Char('\'');
        put("fo:font-family", quoted.join(QStringLiteral(", ")));
        put("style:font-family-asian", quoted.join(QStringLiteral(", ")));
        put("style:font-family-complex", quoted.join(QStringLiteral(", ")));
    }
    if (qAbs(now.size - usual.size) > 0.001)
        putAll("fo:font-size", number(now.size) + QStringLiteral("pt"));
    if (now.bold != usual.bold)
        putAll("fo:font-weight", now.bold ? QStringLiteral("bold") : QStringLiteral("normal"));
    if (now.italic != usual.italic)
        putAll("fo:font-style", now.italic ? QStringLiteral("italic") : QStringLiteral("normal"));
    // A link is blue and underlined for every program, unless something else is said.
    if (now.underline != usual.underline || link) {
        put("style:text-underline-style",
            now.underline ? QStringLiteral("solid") : QStringLiteral("none"));
        if (now.underline) {
            put("style:text-underline-width", QStringLiteral("auto"));
            put("style:text-underline-color", QStringLiteral("font-color"));
        }
    }
    if (now.strikeOut != usual.strikeOut)
        put("style:text-line-through-style",
            now.strikeOut ? QStringLiteral("solid") : QStringLiteral("none"));
    if (now.script != usual.script)
        put("style:text-position", now.script > 0   ? QStringLiteral("super 58%")
                                   : now.script < 0 ? QStringLiteral("sub 58%")
                                                    : QStringLiteral("0% 100%"));
    if (now.color != usual.color && now.color.isValid())
        put("fo:color", now.color.name());
    else if (link && !now.color.isValid())
        put("style:use-window-font-color", QStringLiteral("true"));
    if (now.background != usual.background && now.background.isValid())
        put("fo:background-color",
            now.background.alpha() ? now.background.name() : QStringLiteral("transparent"));
    if (!any)
        return QByteArray();
    xml.end();
    return xml.result();
}

QByteArray Writer::paragraphProperties(const QTextBlockFormat &format, const QTextBlockFormat &base)
{
    Xml xml;
    bool any = false;
    const auto put = [&](const char *name, const QString &value) {
        if (!any)
            xml.start("style:paragraph-properties");
        any = true;
        xml.attribute(name, value);
    };
    const auto differs = [](double a, double b) { return qAbs(a - b) > 0.01; };

    if (format.hasProperty(QTextFormat::BlockAlignment)) {
        const Qt::Alignment a = format.alignment() & Qt::AlignHorizontal_Mask;
        put("fo:text-align", a == Qt::AlignRight     ? QStringLiteral("end")
                             : a == Qt::AlignHCenter ? QStringLiteral("center")
                             : a == Qt::AlignJustify ? QStringLiteral("justify")
                                                     : QStringLiteral("start"));
    }
    // Qt can also indent in steps of 40 pixels; in a list they belong to the list.
    const bool inList = format.objectIndex() >= 0;
    const double left = format.leftMargin() + (inList ? 0 : 40 * format.indent());
    // LibreOffice takes a margin that is not named for zero as soon as the one opposite is named,
    // even if the style above says something else.
    const bool list = inList && left == 0; // otherwise the list decides
    if (differs(left, base.leftMargin()) || differs(format.rightMargin(), base.rightMargin()) ||
        differs(format.textIndent(), base.textIndent())) {
        if (!list)
            put("fo:margin-left", cm(left));
        put("fo:margin-right", cm(format.rightMargin()));
        if (!list || format.textIndent() != 0)
            put("fo:text-indent", cm(format.textIndent()));
    }
    if (differs(format.topMargin(), base.topMargin()) ||
        differs(format.bottomMargin(), base.bottomMargin())) {
        put("fo:margin-top", cm(format.topMargin()));
        put("fo:margin-bottom", cm(format.bottomMargin()));
    }
    if (qAbs(lineSpacing(format) - 1) > 0.001)
        put("fo:line-height", number(lineSpacing(format) * 100) + QLatin1Char('%'));
    if (format.background().style() != Qt::NoBrush)
        put("fo:background-color", format.background().color().name());
    if (format.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore)
        put("fo:break-before", QStringLiteral("page"));
    if (format.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysAfter)
        put("fo:break-after", QStringLiteral("page"));
    if (format.layoutDirection() == Qt::RightToLeft)
        put("style:writing-mode", QStringLiteral("rl-tb"));
    if (!any)
        return QByteArray();
    xml.end();
    return xml.result();
}

QString Writer::parentStyle(const QTextBlockFormat &format)
{
    if (format.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth))
        return QStringLiteral("Horizontal_20_Line");
    if (format.boolProperty(titleProperty))
        return QStringLiteral("Title");
    if (format.headingLevel() > 0)
        return QStringLiteral("Heading_20_%1").arg(qMin(format.headingLevel(), 6));
    const QString language = format.stringProperty(QTextFormat::BlockCodeLanguage);
    if (!language.isEmpty()) {
        if (!m_languages.contains(language))
            m_languages << language;
        return QStringLiteral("Code_20_%1").arg(m_languages.indexOf(language) + 1);
    }
    if (format.nonBreakableLines() || format.hasProperty(QTextFormat::BlockCodeFence) ||
        format.hasProperty(QTextFormat::BlockCodeLanguage))
        return QStringLiteral("Preformatted_20_Text");
    if (format.intProperty(QTextFormat::BlockQuoteLevel) > 0)
        return QStringLiteral("Quotations");
    return QStringLiteral("Standard");
}

void Writer::writeText(const QString &text, bool &afterSpace, bool lastPiece)
{
    // Spaces that a reader would drop are written as elements, and so are tabs and line breaks.
    QString plain;
    const auto flush = [&] {
        if (!plain.isEmpty())
            m_body.text(withoutControls(plain));
        plain.clear();
    };

    for (int i = 0; i < text.size(); i++) {
        const QChar c = text[i];
        if (c == QLatin1Char(' ')) {
            const bool last = lastPiece && i + 1 == text.size();
            if (!afterSpace && !last) {
                plain += c;
                afterSpace = true;
                continue;
            }
            int n = 1;
            while (i + 1 < text.size() && text[i + 1] == c) {
                n++;
                i++;
            }
            flush();
            m_body.start("text:s");
            if (n > 1)
                m_body.attribute("text:c", QString::number(n));
            m_body.end();
            afterSpace = true;
            continue;
        }
        if (c == QLatin1Char('\t') || c == QChar(QChar::LineSeparator)) {
            flush();
            m_body.start(c == QLatin1Char('\t') ? "text:tab" : "text:line-break");
            m_body.end();
            afterSpace = c != QLatin1Char('\t');
            continue;
        }
        if (c != QChar(QChar::ObjectReplacementCharacter))
            plain += c;
        afterSpace = false;
    }
    flush();
}

void Writer::writePicture(const QTextImageFormat &format)
{
    const Document::Picture picture = m_document.picture(format.name());
    if (picture.data.isEmpty())
        return;
    double width = format.width(), height = format.height();
    const QSizeF size = picture.image.size();
    if (width <= 0 && height <= 0) {
        width = size.width();
        height = size.height();
    } else if (width <= 0) {
        width = height * size.width() / size.height();
    } else if (height <= 0) {
        height = width * size.height() / size.width();
    }
    QString file;
    for (auto it = m_files.constBegin(); it != m_files.constEnd(); ++it)
        if (it->data == picture.data)
            file = it.key();
    if (file.isEmpty()) {
        file = QStringLiteral("Pictures/%1.%2").arg(m_files.size() + 1).arg(picture.type);
        m_files.insert(file, picture);
    }
    m_body.start("draw:frame");
    m_body.attribute("draw:style-name", "Graphics");
    m_body.attribute("draw:name", QStringLiteral("Picture %1").arg(++m_pictures));
    m_body.attribute("text:anchor-type", "as-char");
    m_body.attribute("svg:width", cm(width));
    m_body.attribute("svg:height", cm(height));
    m_body.start("draw:image");
    m_body.attribute("xlink:href", file);
    m_body.attribute("xlink:type", "simple");
    m_body.attribute("xlink:show", "embed");
    m_body.attribute("xlink:actuate", "onLoad");
    m_body.end();
    const QString instead = format.stringProperty(QTextFormat::ImageAltText);
    if (!instead.isEmpty())
        m_body.element("svg:title", instead);
    m_body.end();
}

void Writer::writeParagraph(const QTextBlock &block)
{
    const QTextBlockFormat format = block.blockFormat();
    const QTextBlockFormat baseBlock = styleBlockFormat(styleOf(format), format.headingLevel());
    const QTextCharFormat base = styleCharFormat(format);
    const bool heading = format.headingLevel() > 0 && !format.boolProperty(titleProperty);
    QByteArray properties = paragraphProperties(format, baseBlock);
    const QString parent = parentStyle(format);

    // The end of the paragraph has a format too. It matters when the paragraph is empty.
    if (block.length() == 1)
        properties += textProperties(formatOfEmpty(block), base);
    m_body.start(heading ? "text:h" : "text:p");
    m_body.attribute("text:style-name",
                     properties.isEmpty() ? parent
                                          : styleName("P", "paragraph", parent, properties));
    if (heading)
        m_body.attribute("text:outline-level", QString::number(qMin(format.headingLevel(), 6)));

    bool afterSpace = true;
    writeText(checkBox(block), afterSpace, false);
    QString openLink, openTitle;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        const QTextCharFormat f = fragment.charFormat();
        const QString link = f.isAnchor() ? f.anchorHref() : QString();
        const QString title = link.isEmpty() ? QString() : f.toolTip();
        const bool last = fragment.position() + fragment.length() >=
                          block.position() + block.length() - 1;
        if (link != openLink || title != openTitle) {
            if (!openLink.isEmpty())
                m_body.end();
            if (!link.isEmpty()) {
                m_body.start("text:a");
                m_body.attribute("xlink:type", "simple");
                m_body.attribute("xlink:href", link);
                if (!title.isEmpty())
                    m_body.attribute("office:title", title);
            }
            openLink = link;
            openTitle = title;
        }
        if (f.isImageFormat()) {
            for (int i = 0; i < fragment.length(); i++)
                writePicture(f.toImageFormat());
            afterSpace = false;
            continue;
        }
        const QByteArray letters = textProperties(f, base);
        if (!letters.isEmpty()) {
            m_body.start("text:span");
            m_body.attribute("text:style-name", styleName("T", "text", QString(), letters));
        }
        writeText(fragment.text(), afterSpace, last);
        if (!letters.isEmpty())
            m_body.end();
    }
    if (!openLink.isEmpty())
        m_body.end();
    m_body.end();
}

QString Writer::listStyle(const QTextList *list)
{
    QString &name = m_listStyles[list];
    if (!name.isEmpty())
        return name;
    name = QStringLiteral("L%1").arg(m_listStyles.size());

    const QTextListFormat format = list->format();
    Xml xml;
    xml.start("text:list-style");
    xml.attribute("style:name", name);
    for (int level = 1; level <= 10; level++) {
        if (isNumbered(format.style())) {
            const char *type = format.style() == QTextListFormat::ListLowerAlpha   ? "a"
                               : format.style() == QTextListFormat::ListUpperAlpha ? "A"
                               : format.style() == QTextListFormat::ListLowerRoman ? "i"
                               : format.style() == QTextListFormat::ListUpperRoman ? "I"
                                                                                   : "1";
            xml.start("text:list-level-style-number");
            xml.attribute("text:level", QString::number(level));
            if (!format.numberPrefix().isEmpty())
                xml.attribute("style:num-prefix", format.numberPrefix());
            xml.attribute("style:num-suffix", format.hasProperty(QTextFormat::ListNumberSuffix)
                                                  ? format.numberSuffix()
                                                  : QStringLiteral("."));
            xml.attribute("style:num-format", type);
        } else {
            const ushort bullet = format.style() == QTextListFormat::ListCircle   ? 0x25e6
                                  : format.style() == QTextListFormat::ListSquare ? 0x25aa
                                                                                  : 0x2022;
            xml.start("text:list-level-style-bullet");
            xml.attribute("text:level", QString::number(level));
            xml.attribute("text:bullet-char", QString(QChar(bullet)));
        }
        xml.start("style:list-level-properties");
        xml.attribute("text:list-level-position-and-space-mode", "label-alignment");
        xml.start("style:list-level-label-alignment");
        xml.attribute("text:label-followed-by", "listtab");
        xml.attribute("text:list-tab-stop-position", number(1.27 * level) + QStringLiteral("cm"));
        xml.attribute("fo:text-indent", "-0.635cm");
        xml.attribute("fo:margin-left", number(1.27 * level) + QStringLiteral("cm"));
        xml.end();
        xml.end();
        xml.end();
    }
    xml.end();
    m_styles += xml.result() + '\n';
    return name;
}

// Opens and closes the elements around a paragraph, so that it is in this list. The level of a list
// is the depth of its element; levels that are left out need elements of their own.
void Writer::setList(const QTextList *list, int level)
{
    while (!m_open.isEmpty() &&
           (!list || m_open.last().depth > level ||
            (m_open.last().depth == level && m_open.last().list != list))) {
        m_body.end(); // the item
        m_body.end(); // the list
        m_open.removeLast();
    }
    if (!list)
        return;
    if (!m_open.isEmpty() && m_open.last().list == list) {
        m_body.end();
        m_body.start("text:list-item");
        return;
    }
    while (m_open.size() < level) {
        const int depth = int(m_open.size()) + 1;
        m_body.start("text:list");
        m_body.attribute("xml:id", QStringLiteral("list%1").arg(++m_lists));
        m_body.attribute("text:style-name", listStyle(list));
        if (depth == level) {
            // The paragraphs of a list need not follow each other.
            if (m_listNumbers.contains(list)) {
                m_body.attribute("text:continue-numbering", "true");
                m_body.attribute("text:continue-list",
                                 QStringLiteral("list%1").arg(m_listNumbers.value(list)));
            }
            m_listNumbers[list] = m_lists;
        }
        m_body.start("text:list-item");
        m_open << OpenList{depth == level ? list : nullptr, depth};
    }
}

void Writer::writeBlock(const QTextBlock &block, const QTextFrame *follower)
{
    if (qobject_cast<const QTextTable *>(follower) && isHiddenBeforeTable(block))
        return;
    const QTextList *list = block.textList();
    setList(list, list ? qBound(1, list->format().indent(), 10) : 0);
    writeParagraph(block);
}

void Writer::writeFrame(QTextFrame::iterator it)
{
    const QList<OpenList> outer = m_open;
    m_open.clear();
    while (!it.atEnd()) {
        const QTextBlock block = it.currentBlock();
        const QTextFrame *frame = it.currentFrame();
        ++it;
        if (block.isValid()) {
            writeBlock(block, it.atEnd() ? nullptr : it.currentFrame());
        } else if (const auto *table = qobject_cast<const QTextTable *>(frame)) {
            setList(nullptr, 0);
            writeTable(table);
        } else if (frame) {
            setList(nullptr, 0);
            writeFrame(frame->begin());
        }
    }
    setList(nullptr, 0);
    m_open = outer;
}

void Writer::writeTable(const QTextTable *table)
{
    const QTextTableFormat format = table->format();
    const PageSetup &page = m_document.pageSetup();
    const double textWidth =
        (page.paper.width() - page.margins.left() - page.margins.right()) / 10; // cm
    double percent = 100;
    if (format.width().type() == QTextLength::PercentageLength)
        percent = qBound(1.0, format.width().rawValue(), 100.0);
    else if (format.width().type() == QTextLength::FixedLength)
        percent = qBound(1.0, format.width().rawValue() / pixelsPerCm / textWidth * 100, 100.0);

    m_tables++;
    const QString name = QStringLiteral("Table%1").arg(m_tables);
    const Qt::Alignment a = format.alignment() & Qt::AlignHorizontal_Mask;
    const double width = textWidth * percent / 100;
    QByteArray properties = "<style:table-properties style:width=\"" + number(width).toUtf8() +
                            "cm\" style:rel-width=\"" + number(percent).toUtf8() +
                            "%\" table:align=\"" +
                            (a == Qt::AlignRight     ? "right"
                             : a == Qt::AlignHCenter ? "center"
                                                     : "left") +
                            "\"/>";
    m_body.start("table:table");
    m_body.attribute("table:name", name);
    m_body.attribute("table:style-name", styleName("Ta", "table", QString(), properties));

    // The widths of the columns as parts of the width of the table.
    const QVector<QTextLength> lengths = format.columnWidthConstraints();
    QVector<double> parts(table->columns(), 0);
    double known = 0;
    int unknown = 0;
    for (int c = 0; c < parts.size(); c++) {
        if (c < lengths.size() && lengths[c].type() != QTextLength::VariableLength)
            parts[c] = lengths[c].type() == QTextLength::PercentageLength
                           ? lengths[c].rawValue() / 100
                           : lengths[c].rawValue() / pixelsPerCm / width;
        parts[c] = qMax(0.0, parts[c]);
        known += parts[c];
        unknown += parts[c] <= 0;
    }
    for (double &part : parts)
        if (part <= 0)
            part = known < 0.95 ? (1 - known) / unknown : 0.1;
    double sum = 0;
    for (double part : parts)
        sum += part;
    for (double part : parts) {
        properties = "<style:table-column-properties style:column-width=\"" +
                     number(width * part / sum).toUtf8() + "cm\" style:rel-column-width=\"" +
                     QByteArray::number(qMax(1, int(part / sum * 65535))) + "*\"/>";
        m_body.start("table:table-column");
        m_body.attribute("table:style-name", styleName("Co", "table-column", QString(), properties));
        m_body.end();
    }

    const int headers = qMin(format.headerRowCount(), table->rows());
    if (headers > 0)
        m_body.start("table:table-header-rows");
    for (int r = 0; r < table->rows(); r++) {
        m_body.start("table:table-row");
        for (int c = 0; c < table->columns(); c++) {
            const QTextTableCell cell = table->cellAt(r, c);
            if (cell.row() != r || cell.column() != c) {
                m_body.start("table:covered-table-cell");
                m_body.end();
                continue;
            }
            const QTextTableCellFormat cf = cell.format().toTableCellFormat();
            QByteArray p = "<style:table-cell-properties fo:padding=\"" +
                           cm(format.cellPadding()).toUtf8() + "\" fo:border=\"";
            if (format.border() > 0)
                p += number(format.border() / pixelsPerPoint).toUtf8() + "pt solid " +
                     (format.borderBrush().style() == Qt::NoBrush
                          ? QByteArray("#000000")
                          : format.borderBrush().color().name().toUtf8());
            else
                p += "none";
            p += '"';
            if (cf.background().style() != Qt::NoBrush)
                p += " fo:background-color=\"" + cf.background().color().name().toUtf8() + '"';
            if (cf.verticalAlignment() == QTextCharFormat::AlignMiddle)
                p += " style:vertical-align=\"middle\"";
            else if (cf.verticalAlignment() == QTextCharFormat::AlignBottom)
                p += " style:vertical-align=\"bottom\"";
            m_body.start("table:table-cell");
            m_body.attribute("table:style-name",
                             styleName("Ce", "table-cell", QString(), p + "/>"));
            m_body.attribute("office:value-type", "string");
            if (cell.columnSpan() > 1)
                m_body.attribute("table:number-columns-spanned", QString::number(cell.columnSpan()));
            if (cell.rowSpan() > 1)
                m_body.attribute("table:number-rows-spanned", QString::number(cell.rowSpan()));
            writeFrame(cell.begin());
            m_body.end();
        }
        m_body.end();
        if (r + 1 == headers)
            m_body.end();
    }
    m_body.end();
}

QByteArray Writer::content()
{
    writeFrame(m_document.rootFrame()->begin());
    const QByteArray body = m_body.result();

    return xmlStart + QByteArray("<office:document-content") + rootAttributes +
           ">\n<office:automatic-styles>\n" + m_styles +
           "</office:automatic-styles>\n<office:body><office:text>" + body +
           "</office:text></office:body></office:document-content>\n";
}

QByteArray Writer::styles()
{
    const PageSetup page = m_document.pageSetup();
    const QByteArray family = '\'' + defaultFont().family().toUtf8() + '\'';
    QByteArray out = xmlStart + QByteArray("<office:document-styles") + rootAttributes + ">\n";

    out += "<office:styles>\n<style:default-style style:family=\"paragraph\">"
           "<style:paragraph-properties style:tab-stop-distance=\"2cm\"/>"
           "<style:text-properties fo:font-family=\"" + family + "\" style:font-family-asian=\"" +
           family + "\" style:font-family-complex=\"" + family +
           "\" style:use-window-font-color=\"true\" fo:font-size=\"12pt\" style:font-size-asian=\"12pt\" "
           "style:font-size-complex=\"12pt\"/></style:default-style>\n"
           "<style:style style:name=\"Standard\" style:family=\"paragraph\" "
           "style:class=\"text\"/>\n"
           "<style:style style:name=\"Quotations\" style:family=\"paragraph\" "
           "style:parent-style-name=\"Standard\" style:class=\"html\"/>\n"
           "<style:style style:name=\"Preformatted_20_Text\" style:display-name=\"Preformatted Text\" "
           "style:family=\"paragraph\" style:parent-style-name=\"Standard\" style:class=\"html\"/>\n";
    for (int i = 0; i < m_languages.size(); i++)
        out += "<style:style style:name=\"Code_20_" + QByteArray::number(i + 1) +
               "\" style:display-name=\"" +
               withoutControls(codeStyle() + m_languages[i]).toHtmlEscaped().toUtf8() +
               "\" style:family=\"paragraph\" style:parent-style-name=\"Preformatted_20_Text\"/>\n";
    const auto named = [&](const QByteArray &name, const QByteArray &shown,
                           const QTextBlockFormat &block, const QByteArray &more) {
        out += "<style:style style:name=\"" + name + "\" style:display-name=\"" + shown +
               "\" style:family=\"paragraph\" style:parent-style-name=\"Standard\" "
               "style:next-style-name=\"Standard\"" + more + '>' +
               paragraphProperties(block, QTextBlockFormat()) +
               textProperties(styleCharFormat(block), QTextCharFormat()) + "</style:style>\n";
    };
    named("Title", "Title", styleBlockFormat(ParagraphStyle::Title), " style:class=\"chapter\"");
    for (int level = 1; level <= 6; level++) {
        const QByteArray n = QByteArray::number(level);
        const auto style = level > 3 ? ParagraphStyle::OtherHeading
                                     : ParagraphStyle(int(ParagraphStyle::Text) + 1 + level);
        named("Heading_20_" + n, "Heading " + n, styleBlockFormat(style, level),
              " style:class=\"text\" style:default-outline-level=\"" + n + '"');
    }
    out += "<style:style style:name=\"Horizontal_20_Line\" style:display-name=\"Horizontal Line\" "
           "style:family=\"paragraph\" style:parent-style-name=\"Standard\">"
           "<style:paragraph-properties fo:border-left=\"none\" fo:border-right=\"none\" "
           "fo:border-top=\"none\" fo:border-bottom=\"0.75pt solid #808080\" "
           "fo:padding=\"0cm\"/></style:style>\n"
           "<style:style style:name=\"Graphics\" style:family=\"graphic\">"
           "<style:graphic-properties text:anchor-type=\"as-char\" style:vertical-pos=\"top\" "
           "style:vertical-rel=\"baseline\"/></style:style>\n"
           "</office:styles>\n<office:automatic-styles>\n";
    if (page.pageNumbers)
        out += "<style:style style:name=\"Footer\" style:family=\"paragraph\" "
               "style:parent-style-name=\"Standard\"><style:paragraph-properties "
               "fo:text-align=\"center\"/><style:text-properties fo:font-size=\"10pt\"/>"
               "</style:style>\n";
    // The number stands inside of the lower margin, so that the text keeps its place.
    const double space = page.pageNumbers ? qMin(10.0, page.margins.bottom()) : 0;
    out += "<style:page-layout style:name=\"Page\"><style:page-layout-properties fo:page-width=\"" +
           mm(page.paper.width()).toUtf8() + "\" fo:page-height=\"" +
           mm(page.paper.height()).toUtf8() + "\" style:print-orientation=\"" +
           (page.isLandscape() ? "landscape" : "portrait") + "\" fo:margin-left=\"" +
           mm(page.margins.left()).toUtf8() + "\" fo:margin-right=\"" +
           mm(page.margins.right()).toUtf8() + "\" fo:margin-top=\"" +
           mm(page.margins.top()).toUtf8() + "\" fo:margin-bottom=\"" +
           mm(page.margins.bottom() - space).toUtf8() + "\"/>";
    if (page.pageNumbers)
        out += "<style:footer-style><style:header-footer-properties fo:min-height=\"" +
               mm(space).toUtf8() + "\" fo:margin-top=\"0cm\"/></style:footer-style>";
    out += "</style:page-layout>\n</office:automatic-styles>\n<office:master-styles>"
           "<style:master-page style:name=\"Standard\" style:page-layout-name=\"Page\">";
    if (page.pageNumbers)
        out += "<style:footer><text:p text:style-name=\"Footer\"><text:page-number "
               "text:select-page=\"current\">1</text:page-number></text:p></style:footer>";
    out += "</style:master-page></office:master-styles></office:document-styles>\n";
    return out;
}

QByteArray Writer::meta() const
{
    Xml xml;
    xml.start("office:meta");
    xml.element("meta:generator", QStringLiteral("WordProc"));
    const QString title = m_document.metaInformation(QTextDocument::DocumentTitle);
    if (!title.isEmpty())
        xml.element("dc:title", title);
    xml.end();
    return xmlStart + QByteArray("<office:document-meta") + rootAttributes + ">" + xml.result() +
           "</office:document-meta>\n";
}

QByteArray Writer::write()
{
    ZipWriter zip;
    // First and not compressed, so that programs find the type at a fixed place of the file.
    zip.add(QStringLiteral("mimetype"), "application/vnd.oasis.opendocument.text", false);
    zip.add(QStringLiteral("content.xml"), content());
    zip.add(QStringLiteral("styles.xml"), styles());
    zip.add(QStringLiteral("meta.xml"), meta());
    QByteArray manifest =
        xmlStart +
        QByteArray("<manifest:manifest "
                   "xmlns:manifest=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\" "
                   "manifest:version=\"1.2\">\n<manifest:file-entry manifest:full-path=\"/\" "
                   "manifest:version=\"1.2\" "
                   "manifest:media-type=\"application/vnd.oasis.opendocument.text\"/>\n");
    const auto entry = [&](const QByteArray &path, const QByteArray &type) {
        manifest += "<manifest:file-entry manifest:full-path=\"" + path +
                    "\" manifest:media-type=\"" + type + "\"/>\n";
    };
    entry("content.xml", "text/xml");
    entry("styles.xml", "text/xml");
    entry("meta.xml", "text/xml");
    for (auto it = m_files.constBegin(); it != m_files.constEnd(); ++it) {
        zip.add(it.key(), it->data, false);
        entry(it.key().toUtf8(), pictureMimeType(it->type).toUtf8());
    }
    zip.add(QStringLiteral("META-INF/manifest.xml"), manifest + "</manifest:manifest>\n");
    return zip.finish();
}

} // namespace

QByteArray writeOdt(const Document &document)
{
    return Writer(document).write();
}

} // namespace wordproc
