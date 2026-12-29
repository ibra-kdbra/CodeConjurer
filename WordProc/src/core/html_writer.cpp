#include "html.h"

#include "editing.h"
#include "i18n.h"
#include "picture.h"

#include <QHash>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>

#include <cstring>

namespace wordproc {

namespace {

QString points(double value)
{
    return QString::number(qRound(value * 100) / 100.0) + QStringLiteral("pt");
}

// Whole numbers, because Qt reads no others.
QString pixels(double value)
{
    return QString::number(qRound(value)) + QStringLiteral("px");
}

// Some characters may not be in an address; browsers accept them, validators do not.
QString encoded(const QString &address)
{
    QString out;
    for (const QChar c : address) {
        const ushort u = c.unicode();
        if (u <= 0x20 || u == 0x7f || (u < 0x80 && strchr("\"<>\\^`{|}", u)))
            out += QStringLiteral("%%1").arg(u, 2, 16, QLatin1Char('0')).toUpper();
        else
            out += c;
    }
    return out;
}

QString escaped(const QString &text)
{
    return withoutControls(text).toHtmlEscaped();
}

class Writer
{
public:
    explicit Writer(const Document &document) : m_document(document) {}
    QByteArray write();

private:
    static QStringList letterRules(const QTextCharFormat &format, const QTextBlockFormat &block);
    static QStringList paragraphRules(const QTextBlockFormat &format);
    static QString styleAttribute(const QStringList &rules);

    void writeFrame(QTextFrame::iterator it);
    void writeParagraph(const QTextBlock &block, bool inList);
    void writeInline(const QTextBlock &block);
    void writePicture(const QTextImageFormat &format);
    void writeTable(const QTextTable *table);
    void setList(const QTextList *list, int level);

    const Document &m_document;
    QString m_out;
    struct OpenList {
        const QTextList *list;
        bool numbered;
    };
    QList<OpenList> m_open;
    QHash<const QTextList *, int> m_numbers; // how many items of a list are written
};

QString Writer::styleAttribute(const QStringList &rules)
{
    if (rules.isEmpty())
        return QString();
    return QStringLiteral(" style=\"%1\"").arg(rules.join(QStringLiteral("; ")).toHtmlEscaped());
}

QStringList Writer::letterRules(const QTextCharFormat &format, const QTextBlockFormat &block)
{
    const QTextCharFormat base = styleCharFormat(block);
    QStringList rules;
    const QStringList families = fontFamilies(format);

    if (!families.isEmpty()) {
        QStringList quoted;
        for (QString family : families)
            quoted << QLatin1Char('\'') + family.remove(QLatin1Char('\'')) + QLatin1Char('\'');
        rules << QStringLiteral("font-family: ") + quoted.join(QStringLiteral(", "));
    }
    // When Qt reads the page, it gives the parts of a title the size of an ordinary <h1>.
    if (block.boolProperty(titleProperty) || qAbs(fontSize(format) - fontSize(base)) > 0.001)
        rules << QStringLiteral("font-size: ") + points(fontSize(format));
    const bool bold = format.fontWeight() >= QFont::DemiBold;
    if (bold != (base.fontWeight() >= QFont::DemiBold))
        rules << (bold ? QStringLiteral("font-weight: bold") : QStringLiteral("font-weight: normal"));
    if (format.fontItalic())
        rules << QStringLiteral("font-style: italic");
    // Links are blue and underlined without being told.
    const bool link = format.isAnchor() && !format.anchorHref().isEmpty();
    QStringList lines;
    if (format.fontUnderline() && !link)
        lines << QStringLiteral("underline");
    if (format.fontStrikeOut())
        lines << QStringLiteral("line-through");
    if (link && format.fontStrikeOut() && format.fontUnderline())
        lines.prepend(QStringLiteral("underline"));
    if (!lines.isEmpty())
        rules << QStringLiteral("text-decoration: ") + lines.join(QLatin1Char(' '));
    if (format.verticalAlignment() == QTextCharFormat::AlignSuperScript)
        rules << QStringLiteral("vertical-align: super");
    else if (format.verticalAlignment() == QTextCharFormat::AlignSubScript)
        rules << QStringLiteral("vertical-align: sub");
    if (format.foreground().style() != Qt::NoBrush &&
        !(link && format.foreground().color() == linkColor()))
        rules << QStringLiteral("color: ") + format.foreground().color().name();
    else if (link && format.foreground().style() == Qt::NoBrush)
        rules << QStringLiteral("color: #000000");
    if (format.background().style() != Qt::NoBrush && format.background().color().alpha())
        rules << QStringLiteral("background-color: ") + format.background().color().name();
    return rules;
}

QStringList Writer::paragraphRules(const QTextBlockFormat &format)
{
    QStringList rules;
    const Qt::Alignment a = format.alignment() & Qt::AlignHorizontal_Mask;
    // The style sheet in the head sets these margins, so only others are written.
    const QTextBlockFormat usual = styleBlockFormat(styleOf(format), format.headingLevel());
    const auto margin = [&](const char *name, double value, double normal) {
        if (qRound(value) != qRound(normal))
            rules << QLatin1String(name) + pixels(value);
    };

    if (a == Qt::AlignRight)
        rules << QStringLiteral("text-align: right");
    else if (a == Qt::AlignHCenter)
        rules << QStringLiteral("text-align: center");
    else if (a == Qt::AlignJustify)
        rules << QStringLiteral("text-align: justify");
    margin("margin-left: ", format.leftMargin() + 40 * format.indent(), 0);
    margin("margin-right: ", format.rightMargin(), 0);
    margin("margin-top: ", format.topMargin(), usual.topMargin());
    margin("margin-bottom: ", format.bottomMargin(), usual.bottomMargin());
    margin("text-indent: ", format.textIndent(), 0);
    if (qAbs(lineSpacing(format) - 1) > 0.001)
        rules << QStringLiteral("line-height: %1%").arg(qRound(lineSpacing(format) * 100));
    if (format.background().style() != Qt::NoBrush)
        rules << QStringLiteral("background-color: ") + format.background().color().name();
    if (format.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore)
        rules << QStringLiteral("page-break-before: always");
    if (format.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysAfter)
        rules << QStringLiteral("page-break-after: always");
    return rules;
}

void Writer::writePicture(const QTextImageFormat &format)
{
    const Document::Picture picture = m_document.picture(format.name());
    if (picture.data.isEmpty())
        return;
    m_out += QStringLiteral("<img src=\"data:%1;base64,%2\" alt=\"")
                 .arg(pictureMimeType(picture.type), QString::fromLatin1(picture.data.toBase64())) +
             escaped(format.stringProperty(QTextFormat::ImageAltText)) + QLatin1Char('"');
    if (format.width() > 0)
        m_out += QStringLiteral(" width=\"%1\"").arg(qRound(format.width()));
    if (format.height() > 0)
        m_out += QStringLiteral(" height=\"%1\"").arg(qRound(format.height()));
    m_out += QLatin1Char('>');
}

void Writer::writeInline(const QTextBlock &block)
{
    QString openLink; // the attributes of the link

    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        const QTextCharFormat f = fragment.charFormat();
        QString link;
        if (f.isAnchor() && !f.anchorHref().isEmpty()) {
            link = QStringLiteral(" href=\"%1\"").arg(escaped(encoded(f.anchorHref())));
            if (!f.toolTip().isEmpty())
                link += QStringLiteral(" title=\"%1\"").arg(escaped(f.toolTip()));
            // The line belongs to the link: nothing inside of it can take it away.
            if (!f.fontUnderline())
                link += QStringLiteral(" style=\"text-decoration: none\"");
        }
        if (link != openLink) {
            if (!openLink.isEmpty())
                m_out += QStringLiteral("</a>");
            if (!link.isEmpty())
                m_out += QStringLiteral("<a") + link + QLatin1Char('>');
            openLink = link;
        }
        if (f.isImageFormat()) {
            for (int i = 0; i < fragment.length(); i++)
                writePicture(f.toImageFormat());
            continue;
        }
        const QStringList rules = letterRules(f, block.blockFormat());
        if (!rules.isEmpty())
            m_out += QStringLiteral("<span") + styleAttribute(rules) + QLatin1Char('>');
        // The style sheet lets browsers show all spaces and tabs, so they can stay as they are.
        const QStringList lines = fragment.text().remove(QChar(QChar::ObjectReplacementCharacter))
                                      .split(QChar(QChar::LineSeparator));
        for (int i = 0; i < lines.size(); i++)
            m_out += (i ? QStringLiteral("<br>") : QString()) + escaped(lines[i]);
        if (!rules.isEmpty())
            m_out += QStringLiteral("</span>");
    }
    if (!openLink.isEmpty())
        m_out += QStringLiteral("</a>");
}

void Writer::writeParagraph(const QTextBlock &block, bool inList)
{
    const QTextBlockFormat format = block.blockFormat();
    const bool title = format.boolProperty(titleProperty);

    if (format.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth)) {
        m_out += QStringLiteral("<hr>");
        if (block.length() == 1)
            return;
    }
    const int level = title ? 1 : qMin(format.headingLevel(), 6);
    const QString tag = level > 0 ? QStringLiteral("h%1").arg(level) : QStringLiteral("p");
    const QStringList rules = paragraphRules(format);
    // Qt would take a line end in front of anything but a paragraph for a space of the text before.
    if (m_out.endsWith(QStringLiteral("</%1>").arg(tag)) && !inList)
        m_out += QLatin1Char('\n');
    m_out += QLatin1Char('<') + tag;
    if (title)
        m_out += QStringLiteral(" class=\"title\"");
    if (format.layoutDirection() == Qt::RightToLeft)
        m_out += QStringLiteral(" dir=\"rtl\"");
    m_out += styleAttribute(rules) + QLatin1Char('>') + checkBox(block);
    const QStringList emptyRules =
        block.length() == 1 ? letterRules(formatOfEmpty(block), format) : QStringList();
    // An empty paragraph keeps the size that text gets in it. Qt forgets the format of a line break,
    // so this needs a character: a space without a width, which the reader takes away again.
    if (!emptyRules.isEmpty())
        m_out += QStringLiteral("<span") + styleAttribute(emptyRules) +
                 QStringLiteral(">&#8203;</span>");
    else if (block.length() == 1)
        m_out += QStringLiteral("<br>");
    else
        writeInline(block);
    m_out += QStringLiteral("</%1>").arg(tag);
}

void Writer::setList(const QTextList *list, int level)
{
    const auto close = [&] {
        m_out += m_open.last().numbered ? QStringLiteral("</li>\n</ol>")
                                        : QStringLiteral("</li>\n</ul>");
        m_open.removeLast();
    };
    while (!m_open.isEmpty() && (!list || m_open.size() > level ||
                                 (m_open.size() == level && m_open.last().list != list)))
        close();
    if (!list)
        return;
    if (!m_open.isEmpty() && m_open.last().list == list) {
        m_out += QStringLiteral("</li>\n<li>");
        return;
    }
    const QTextListFormat format = list->format();
    const bool numbered = isNumbered(format.style());
    const char *type = format.style() == QTextListFormat::ListCircle       ? "circle"
                       : format.style() == QTextListFormat::ListSquare     ? "square"
                       : format.style() == QTextListFormat::ListLowerAlpha ? "lower-alpha"
                       : format.style() == QTextListFormat::ListUpperAlpha ? "upper-alpha"
                       : format.style() == QTextListFormat::ListLowerRoman ? "lower-roman"
                       : format.style() == QTextListFormat::ListUpperRoman ? "upper-roman"
                       : numbered                                          ? "decimal"
                                                                           : "disc";
    while (m_open.size() < level) {
        const bool own = m_open.size() + 1 == level;
        // The paragraphs of a list need not follow each other; the numbers go on.
        const int first = own ? m_numbers.value(list) + 1 : 1;
        m_out += QStringLiteral("<%1%2 style=\"list-style-type: %3\">\n<li>")
                     .arg(numbered ? QStringLiteral("ol") : QStringLiteral("ul"),
                          numbered && first > 1 ? QStringLiteral(" start=\"%1\"").arg(first)
                                                : QString(),
                          QLatin1String(type));
        m_open << OpenList{own ? list : nullptr, numbered};
    }
}

void Writer::writeTable(const QTextTable *table)
{
    const QTextTableFormat format = table->format();
    const Qt::Alignment a = format.alignment() & Qt::AlignHorizontal_Mask;
    const QString color = format.borderBrush().style() == Qt::NoBrush
                              ? QStringLiteral("#000000")
                              : format.borderBrush().color().name();
    QStringList rules = {QStringLiteral("border-collapse: collapse")};
    const QString border =
        format.border() > 0
            ? QStringLiteral("border: %1 solid %2").arg(pixels(format.border()), color)
            : QStringLiteral("border: none");

    rules << border;
    if (format.width().type() == QTextLength::PercentageLength)
        rules << QStringLiteral("width: %1%").arg(format.width().rawValue());
    else if (format.width().type() == QTextLength::FixedLength)
        rules << QStringLiteral("width: ") + pixels(format.width().rawValue());
    if (a == Qt::AlignHCenter)
        rules << QStringLiteral("margin-left: auto") << QStringLiteral("margin-right: auto");
    else if (a == Qt::AlignRight)
        rules << QStringLiteral("margin-left: auto");
    m_out += QStringLiteral("<table") + styleAttribute(rules) + QStringLiteral(">\n");

    const QVector<QTextLength> widths = format.columnWidthConstraints();
    QHash<int, bool> told; // the columns whose width has been written
    const int headers = qMin(format.headerRowCount(), table->rows());
    if (headers > 0)
        m_out += QStringLiteral("<thead>\n");
    for (int r = 0; r < table->rows(); r++) {
        if (r == headers)
            m_out += headers > 0 ? QStringLiteral("</thead>\n<tbody>\n") : QStringLiteral("<tbody>\n");
        m_out += QStringLiteral("<tr>\n");
        for (int c = 0; c < table->columns(); c++) {
            const QTextTableCell cell = table->cellAt(r, c);
            if (cell.row() != r || cell.column() != c)
                continue;
            const QTextTableCellFormat look = cell.format().toTableCellFormat();
            QStringList cellRules = {border,
                                     QStringLiteral("padding: ") + pixels(format.cellPadding())};
            if (c < widths.size() && cell.columnSpan() == 1 && !told.value(c) &&
                widths[c].type() == QTextLength::PercentageLength) {
                told[c] = true;
                cellRules << QStringLiteral("width: %1%")
                                 .arg(qRound(widths[c].rawValue() * 10) / 10.0);
            }
            if (look.background().style() != Qt::NoBrush)
                cellRules << QStringLiteral("background-color: ") + look.background().color().name();
            cellRules << (look.verticalAlignment() == QTextCharFormat::AlignMiddle
                              ? QStringLiteral("vertical-align: middle")
                          : look.verticalAlignment() == QTextCharFormat::AlignBottom
                              ? QStringLiteral("vertical-align: bottom")
                              : QStringLiteral("vertical-align: top"));
            m_out += QStringLiteral("<td");
            if (cell.columnSpan() > 1)
                m_out += QStringLiteral(" colspan=\"%1\"").arg(cell.columnSpan());
            if (cell.rowSpan() > 1)
                m_out += QStringLiteral(" rowspan=\"%1\"").arg(cell.rowSpan());
            m_out += styleAttribute(cellRules) + QLatin1Char('>');
            writeFrame(cell.begin());
            m_out += QStringLiteral("</td>\n");
        }
        m_out += QStringLiteral("</tr>\n");
    }
    m_out += headers == table->rows() ? QStringLiteral("</thead>\n</table>")
                                      : QStringLiteral("</tbody>\n</table>");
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
            if (!it.atEnd() && qobject_cast<const QTextTable *>(it.currentFrame()) &&
                isHiddenBeforeTable(block))
                continue;
            const QTextList *list = block.textList();
            setList(list, list ? qBound(1, list->format().indent(), 10) : 0);
            if (list)
                m_numbers[list]++;
            writeParagraph(block, list != nullptr);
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

QByteArray Writer::write()
{
    // A page must have a title that is not empty.
    QString title = m_document.metaInformation(QTextDocument::DocumentTitle).simplified();
    for (QTextBlock block = m_document.begin(); block.isValid() && title.isEmpty();
         block = block.next())
        title = block.text().remove(QChar(QChar::ObjectReplacementCharacter)).simplified().left(80);
    if (title.isEmpty())
        title = i18n("Document");

    m_out = QStringLiteral("<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n<title>") +
            escaped(title) + QStringLiteral("</title>\n<style>\n");
    m_out += QStringLiteral("body { font-family: '%1', sans-serif; font-size: %2 }\n")
                 .arg(defaultFont().family(), points(defaultFont().pointSizeF()));
    m_out += QStringLiteral("p, ul, ol { margin: 0 }\np, h1, h2, h3, h4, h5, h6 { white-space: pre-wrap }\n");
    for (int level = 1; level <= 6; level++) {
        const auto style = level > 3 ? ParagraphStyle::OtherHeading
                                     : ParagraphStyle(int(ParagraphStyle::Text) + 1 + level);
        const QTextBlockFormat block = styleBlockFormat(style, level);
        m_out += QStringLiteral("h%1 { font-size: %2; font-weight: bold; margin: %3 0 %4 0 }\n")
                     .arg(level)
                     .arg(points(fontSize(styleCharFormat(block))), pixels(block.topMargin()),
                          pixels(block.bottomMargin()));
    }
    const QTextBlockFormat titleBlock = styleBlockFormat(ParagraphStyle::Title);
    m_out += QStringLiteral("h1.title { font-size: %1; margin: 0 0 %2 0 }\n")
                 .arg(points(fontSize(styleCharFormat(titleBlock))),
                      pixels(titleBlock.bottomMargin()));
    m_out += QStringLiteral("a { color: %1; text-decoration: underline }\n").arg(linkColor().name());
    m_out += QStringLiteral("</style>\n</head>\n<body>\n");
    writeFrame(m_document.rootFrame()->begin());
    if (!m_out.endsWith(QLatin1Char('\n')))
        m_out += QLatin1Char('\n');
    m_out += QStringLiteral("</body>\n</html>\n");
    return m_out.toUtf8();
}

} // namespace

QByteArray writeHtml(const Document &document)
{
    return Writer(document).write();
}

} // namespace wordproc
