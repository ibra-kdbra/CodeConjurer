#include "editing.h"

#include "document.h"

#include <QRegularExpression>
#include <QTextDocument>
#include <QTextTable>
#include <QtMath>

namespace wordproc {

QList<Range> selectedRanges(const QTextCursor &cursor)
{
    int row = -1, rows = 0, column = -1, columns = 0;
    const QTextTable *table = cursor.currentTable();
    if (table && cursor.hasComplexSelection())
        cursor.selectedTableCells(&row, &rows, &column, &columns);
    if (row < 0 || column < 0)
        return {{cursor.selectionStart(), cursor.selectionEnd()}};

    QList<Range> ranges;
    for (int r = row; r < row + rows; r++) {
        for (int c = column; c < column + columns; c++) {
            const QTextTableCell cell = table->cellAt(r, c);
            // The place of a cell that covers others is the one at its top left.
            if (cell.row() == r && cell.column() == c)
                ranges << Range{cell.firstPosition(), cell.lastPosition() + 1};
        }
    }
    return ranges;
}

QString selectedText(const QTextCursor &cursor)
{
    QStringList parts;
    const QList<Range> ranges = selectedRanges(cursor);
    for (const Range &range : ranges) {
        const int last = ranges.size() > 1 ? range.end - 1 : range.end; // not the end of the cell
        QTextBlock block = cursor.document()->findBlock(range.start);
        for (; block.isValid() && block.position() <= last; block = block.next()) {
            const int start = qMax(0, range.start - block.position());
            parts << block.text().mid(start, last - block.position() - start);
        }
    }
    QString text = parts.join(QLatin1Char('\n'));
    text.replace(QChar(QChar::LineSeparator), QLatin1Char('\n'));
    text.remove(QChar(QChar::ObjectReplacementCharacter));
    return text;
}

namespace {

// Calls `visit` for each piece of text with one format inside of the selection.
void visitFragments(const QTextCursor &cursor,
                    const std::function<bool(int start, int end, const QTextCharFormat &)> &visit)
{
    for (const Range &range : selectedRanges(cursor)) {
        QTextBlock block = cursor.document()->findBlock(range.start);
        for (; block.isValid() && block.position() < range.end; block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const QTextFragment fragment = it.fragment();
                const int start = qMax(range.start, fragment.position());
                const int end = qMin(range.end, fragment.position() + fragment.length());
                if (start < end && !visit(start, end, fragment.charFormat()))
                    return;
            }
            // The end of a paragraph carries the format that text gets in an empty paragraph.
            const int last = block.position() + block.length() - 1;
            if (block.length() == 1 && last >= range.start && last < range.end &&
                !visit(last, last, block.charFormat()))
                return;
        }
    }
}

QList<QTextBlock> selectedBlocks(const QTextCursor &cursor)
{
    QList<QTextBlock> blocks;
    for (const Range &range : selectedRanges(cursor)) {
        QTextBlock block = cursor.document()->findBlock(range.start);
        // A selection that ends at the very start of a paragraph does not mean this paragraph.
        do {
            blocks << block;
            block = block.next();
        } while (block.isValid() && block.position() < range.end);
    }
    return blocks;
}

class EditBlock
{
public:
    explicit EditBlock(QTextCursor &cursor) : m_cursor(cursor) { m_cursor.beginEditBlock(); }
    ~EditBlock() { m_cursor.endEditBlock(); }
    EditBlock(const EditBlock &) = delete;
    EditBlock &operator=(const EditBlock &) = delete;

private:
    QTextCursor m_cursor;
};

} // namespace

// --- Styles ---

ParagraphStyle styleOf(const QTextBlockFormat &format)
{
    if (format.boolProperty(titleProperty))
        return ParagraphStyle::Title;
    switch (format.headingLevel()) {
    case 0: return ParagraphStyle::Text;
    case 1: return ParagraphStyle::Heading1;
    case 2: return ParagraphStyle::Heading2;
    case 3: return ParagraphStyle::Heading3;
    default: return ParagraphStyle::OtherHeading;
    }
}

QTextBlockFormat styleBlockFormat(ParagraphStyle style, int headingLevel)
{
    QTextBlockFormat format;

    if (style == ParagraphStyle::Title) {
        format.setProperty(titleProperty, true);
        format.setBottomMargin(12 * pixelsPerPoint);
    } else if (style != ParagraphStyle::Text) {
        const int level = style == ParagraphStyle::OtherHeading
                              ? qBound(4, headingLevel, 6)
                              : int(style) - int(ParagraphStyle::Heading1) + 1;
        format.setHeadingLevel(level);
        format.setTopMargin(12 * pixelsPerPoint);
        format.setBottomMargin(6 * pixelsPerPoint);
    }
    return format;
}

QTextCharFormat styleCharFormat(const QTextBlockFormat &block)
{
    QTextCharFormat format;
    const ParagraphStyle style = styleOf(block);

    if (style != ParagraphStyle::Text) {
        static const double sizes[] = {12, 26, 20, 16, 14, 12};
        format.setFontPointSize(sizes[int(style)]);
        format.setFontWeight(QFont::Bold);
    }
    return format;
}

void setParagraphStyle(QTextCursor cursor, ParagraphStyle style)
{
    EditBlock step(cursor);
    const QTextBlockFormat wanted = styleBlockFormat(style);

    for (const QTextBlock &block : selectedBlocks(cursor)) {
        QTextCursor at(block);
        QTextBlockFormat format = block.blockFormat();
        // Both directions in one go, because the level of a heading must be taken away again.
        for (int property : {int(titleProperty), int(QTextFormat::HeadingLevel),
                             int(QTextFormat::BlockTopMargin), int(QTextFormat::BlockBottomMargin)}) {
            if (wanted.hasProperty(property))
                format.setProperty(property, wanted.property(property));
            else
                format.clearProperty(property);
        }
        at.setBlockFormat(format);

        const QTextCharFormat letters = styleCharFormat(wanted);
        const auto change = [&](QTextCharFormat &f) {
            f.clearProperty(QTextFormat::FontPointSize);
            f.clearProperty(QTextFormat::FontWeight);
            f.merge(letters);
        };
        QTextCharFormat empty = block.charFormat();
        change(empty);
        at.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        if (at.hasSelection())
            changeCharacterFormat(at, change);
        QTextCursor(block).setBlockCharFormat(empty);
    }
}

// --- Characters ---

QStringList fontFamilies(const QTextCharFormat &format)
{
    QStringList names = format.property(QTextFormat::FontFamilies).toStringList();
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    if (names.isEmpty() && format.hasProperty(QTextFormat::FontFamily))
        names << format.property(QTextFormat::FontFamily).toString();
#endif
    names.removeAll(QString());
    return names;
}

QString fontFamily(const QTextCharFormat &format)
{
    const QStringList names = fontFamilies(format);
    return names.isEmpty() ? defaultFont().family() : names.first();
}

void setFontFamilies(QTextCharFormat &format, const QStringList &families)
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    format.clearProperty(QTextFormat::FontFamily);
#endif
    if (families.isEmpty())
        format.clearProperty(QTextFormat::FontFamilies);
    else
        format.setProperty(QTextFormat::FontFamilies, families);
}

double fontSize(const QTextCharFormat &format)
{
    const double size = format.fontPointSize();
    return size > 0 ? size : defaultFont().pointSizeF();
}

CharacterState characterState(const QTextCursor &cursor)
{
    CharacterState state;
    QTextCharFormat first = cursor.charFormat();
    bool any = false;

    if (cursor.hasSelection()) {
        visitFragments(cursor, [&](int, int, const QTextCharFormat &f) {
            if (!any) {
                first = f;
                state.family = fontFamily(f);
                state.size = fontSize(f);
                any = true;
                return true;
            }
            if (!state.family.isEmpty() && fontFamily(f) != state.family)
                state.family.clear();
            if (state.size > 0 && qAbs(fontSize(f) - state.size) > 0.01)
                state.size = 0;
            return !state.family.isEmpty() || state.size > 0;
        });
    }
    if (!any) {
        state.family = fontFamily(first);
        state.size = fontSize(first);
    }
    state.bold = first.fontWeight() >= QFont::DemiBold;
    state.italic = first.fontItalic();
    state.underline = first.fontUnderline() ||
                      (first.underlineStyle() != QTextCharFormat::NoUnderline &&
                       first.underlineStyle() != QTextCharFormat::SpellCheckUnderline);
    state.strikeOut = first.fontStrikeOut();
    state.superscript = first.verticalAlignment() == QTextCharFormat::AlignSuperScript;
    state.subscript = first.verticalAlignment() == QTextCharFormat::AlignSubScript;
    if (first.foreground().style() != Qt::NoBrush)
        state.color = first.foreground().color();
    if (first.background().style() != Qt::NoBrush)
        state.background = first.background().color();
    if (first.isAnchor())
        state.link = first.anchorHref();
    return state;
}

void mergeCharacterFormat(QTextCursor &cursor, const QTextCharFormat &format)
{
    cursor.mergeCharFormat(format);
}

void changeCharacterFormat(QTextCursor &cursor,
                           const std::function<void(QTextCharFormat &)> &change)
{
    if (!cursor.hasSelection()) {
        QTextCharFormat format = cursor.charFormat();
        change(format);
        cursor.setCharFormat(format);
        return;
    }
    struct Piece {
        int start, end;
        QTextCharFormat format;
    };
    QList<Piece> pieces;
    visitFragments(cursor, [&](int start, int end, const QTextCharFormat &f) {
        Piece piece = {start, end, f};
        change(piece.format);
        if (piece.format != f)
            pieces << piece;
        return true;
    });
    if (pieces.isEmpty())
        return;
    EditBlock step(cursor);
    QTextCursor at(cursor.document());
    for (const Piece &piece : pieces) {
        at.setPosition(piece.start);
        if (piece.start == piece.end) {
            at.setBlockCharFormat(piece.format);
        } else {
            at.setPosition(piece.end, QTextCursor::KeepAnchor);
            at.setCharFormat(piece.format);
        }
    }
}

void clearCharacterFormat(QTextCursor &cursor)
{
    if (!cursor.hasSelection()) {
        cursor.setCharFormat(styleCharFormat(cursor.blockFormat()));
        return;
    }
    // Paragraph by paragraph, because each one has its own style.
    EditBlock step(cursor);
    const QList<Range> ranges = selectedRanges(cursor);
    for (const QTextBlock &block : selectedBlocks(cursor)) {
        const QTextCharFormat plain = styleCharFormat(block.blockFormat());
        // Only the first and the last paragraph can be selected in part, cells are complete.
        const int start = qMax(ranges.first().start, block.position());
        const int end = qMin(ranges.last().end, block.position() + block.length() - 1);
        QTextCursor at(block);
        at.setPosition(start);
        at.setPosition(end, QTextCursor::KeepAnchor);
        if (start < end) {
            changeCharacterFormat(at, [&](QTextCharFormat &f) {
                if (!f.isImageFormat()) // a picture is not a way to format text
                    f = plain;
            });
        } else if (block.length() == 1) {
            at.setBlockCharFormat(plain);
        }
    }
}

// --- Paragraphs ---

double lineSpacing(const QTextBlockFormat &format)
{
    if (format.lineHeightType() != QTextBlockFormat::ProportionalHeight || format.lineHeight() <= 0)
        return 1;
    return format.lineHeight() / 100;
}

ParagraphState paragraphState(const QTextCursor &cursor)
{
    ParagraphState state;
    const QTextBlock block = cursor.document()->findBlock(cursor.selectionStart());
    const QTextBlockFormat format = block.blockFormat();
    const Qt::Alignment alignment = format.alignment() & Qt::AlignHorizontal_Mask;

    state.style = styleOf(format);
    // A paragraph without an alignment of its own starts where its script starts.
    if (alignment == Qt::AlignRight || alignment == Qt::AlignHCenter || alignment == Qt::AlignJustify)
        state.alignment = alignment;
    state.lineSpacing = lineSpacing(format);
    if (const QTextList *list = block.textList()) {
        state.numbers = isNumbered(list->format().style());
        state.bullets = !state.numbers;
    }
    return state;
}

void setLineSpacing(QTextCursor cursor, double factor)
{
    QTextBlockFormat format;
    format.setLineHeight(factor * 100, QTextBlockFormat::ProportionalHeight);
    cursor.mergeBlockFormat(format);
}

bool isNumbered(QTextListFormat::Style style)
{
    return style <= QTextListFormat::ListDecimal; // the styles are negative, bullets come last
}

namespace {

QTextListFormat::Style styleForLevel(bool numbered, int level)
{
    static const QTextListFormat::Style bullets[] = {
        QTextListFormat::ListDisc, QTextListFormat::ListCircle, QTextListFormat::ListSquare};
    static const QTextListFormat::Style numbers[] = {QTextListFormat::ListDecimal,
                                                     QTextListFormat::ListLowerAlpha,
                                                     QTextListFormat::ListLowerRoman};
    const int index = level > 1 ? (level - 1) % 3 : 0;
    return numbered ? numbers[index] : bullets[index];
}

// A paragraph that belongs directly to `block` in a list of the same level, or nothing.
QTextList *neighbourList(const QTextBlock &block, int level, bool numbered)
{
    for (QTextBlock b = block.previous(); b.isValid(); b = b.previous()) {
        QTextList *list = b.textList();
        if (!list || list->format().indent() < level)
            return nullptr;
        if (list->format().indent() == level)
            return isNumbered(list->format().style()) == numbered ? list : nullptr;
    }
    return nullptr;
}

void takeFromList(const QTextBlock &block)
{
    if (QTextList *list = block.textList()) {
        list->remove(block);
        // Qt keeps the indentation of the list in the paragraph.
        QTextBlockFormat format = block.blockFormat();
        format.setIndent(0);
        QTextCursor(block).setBlockFormat(format);
    }
}

void putInList(const QTextBlock &block, int level, bool numbered)
{
    QTextCursor at(block);
    QTextList *neighbour = neighbourList(block, level, numbered);
    takeFromList(block);
    if (neighbour) {
        neighbour->add(block);
        return;
    }
    QTextListFormat format;
    format.setStyle(styleForLevel(numbered, level));
    format.setIndent(level);
    at.createList(format);
}

} // namespace

bool continueList(QTextList *list, int firstNumber)
{
    const QTextListFormat format = list->format();
    QTextBlock block = list->item(0).previous();
    // Far back in a long text there is nothing that belongs together.
    for (int i = 0; i < 5000 && block.isValid(); i++, block = block.previous()) {
        QTextList *before = block.textList();
        if (!before || before == list || before->count() + 1 != firstNumber ||
            before->format().indent() != format.indent() ||
            before->format().style() != format.style())
            continue;
        QList<QTextBlock> items;
        for (int i = 0; i < list->count(); i++)
            items << list->item(i);
        for (const QTextBlock &item : items)
            before->add(item);
        return true;
    }
    return false;
}

void changeIndent(QTextCursor cursor, int steps)
{
    EditBlock step(cursor);
    for (const QTextBlock &block : selectedBlocks(cursor)) {
        if (const QTextList *list = block.textList()) {
            const int level = list->format().indent() + steps;
            const bool numbered = isNumbered(list->format().style());
            if (level < 1)
                takeFromList(block);
            else if (level <= 9)
                putInList(block, level, numbered);
            continue;
        }
        // Steps of one centimetre; a value from a file goes to the next one.
        QTextBlockFormat format;
        const double now = block.blockFormat().leftMargin() / pixelsPerCm;
        const double next = steps > 0 ? qFloor(now + 0.01) + steps : qCeil(now - 0.01) + steps;
        format.setLeftMargin(qBound(0.0, next, 12.0) * pixelsPerCm);
        QTextCursor(block).mergeBlockFormat(format);
    }
}

void toggleList(QTextCursor cursor, bool numbered)
{
    EditBlock step(cursor);
    const QList<QTextBlock> blocks = selectedBlocks(cursor);
    bool all = true;

    for (const QTextBlock &block : blocks)
        all = all && block.textList() &&
              isNumbered(block.textList()->format().style()) == numbered;
    for (const QTextBlock &block : blocks) {
        if (all)
            takeFromList(block);
        else
            putInList(block, block.textList() ? block.textList()->format().indent() : 1, numbered);
    }
}

// --- Links, tables, pages ---

QColor linkColor()
{
    return QColor(0x11, 0x55, 0xcc);
}

bool isSafeLink(const QString &address)
{
    // Other programs ignore blanks and control characters, so they must not hide anything here.
    QString text;
    for (const QChar c : address)
        if (c.unicode() > 0x20)
            text += c.toLower();
    static const QRegularExpression pattern(QStringLiteral("^([^/?#:]*):"));
    const QString scheme = pattern.match(text).captured(1);
    return scheme.isEmpty() || scheme == QLatin1String("http") || scheme == QLatin1String("https") ||
           scheme == QLatin1String("mailto") || scheme == QLatin1String("ftp") ||
           scheme == QLatin1String("file") || scheme == QLatin1String("tel");
}

QTextCharFormat linkFormat(const QString &address)
{
    QTextCharFormat format;
    format.setAnchor(true);
    format.setAnchorHref(address);
    format.setForeground(linkColor());
    format.setFontUnderline(true);
    return format;
}

void clearLink(QTextCharFormat &format)
{
    if (!format.isAnchor())
        return;
    for (int property : {QTextFormat::IsAnchor, QTextFormat::AnchorHref, QTextFormat::AnchorName,
                         QTextFormat::ForegroundBrush, QTextFormat::TextUnderlineStyle,
                         QTextFormat::FontUnderline, QTextFormat::TextToolTip})
        format.clearProperty(property);
}

QTextCharFormat formatOfEmpty(const QTextBlock &block)
{
    QTextCharFormat format = block.charFormat();
    clearLink(format);
    if (const QTextTable *table = QTextCursor(block).currentTable())
        if (table->cellAt(block.position()).format().background() == format.background())
            format.clearBackground();
    return format;
}

bool isInsideLink(const QTextCursor &cursor)
{
    const QTextBlock block = cursor.block();
    const int position = cursor.position();
    if (position == block.position() || position >= block.position() + block.length() - 1)
        return false;
    // A new cursor has the format of the character before it.
    QTextCursor before(block), after(block);
    before.setPosition(position);
    after.setPosition(position + 1);
    return before.charFormat().isAnchor() && after.charFormat().isAnchor() &&
           before.charFormat().anchorHref() == after.charFormat().anchorHref();
}

void setLink(QTextCursor &cursor, const QString &address, const QString &text)
{
    EditBlock step(cursor);
    if (address.isEmpty()) {
        changeCharacterFormat(cursor, clearLink);
        return;
    }
    if (cursor.hasSelection() && (text.isEmpty() || text == selectedText(cursor))) {
        changeCharacterFormat(cursor, [&](QTextCharFormat &format) {
            format.clearProperty(QTextFormat::TextToolTip); // of another address
            format.merge(linkFormat(address));
        });
        return;
    }
    // Text that is typed behind the link does not belong to it.
    const QTextCharFormat before = cursor.charFormat();
    QTextCharFormat format = before;
    format.merge(linkFormat(address));
    cursor.insertText(text.isEmpty() ? address : text, format);
    cursor.setCharFormat(before);
}

QString checkBox(const QTextBlock &block)
{
    if (!block.textList())
        return QString();
    switch (block.blockFormat().marker()) {
    case QTextBlockFormat::MarkerType::Unchecked: return QStringLiteral("\u2610 ");
    case QTextBlockFormat::MarkerType::Checked: return QStringLiteral("\u2611 ");
    default: return QString();
    }
}

void readCheckBoxes(QTextDocument &document)
{
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QString text = block.textList() ? block.text().left(2) : QString();
        const bool checked = text == QString::fromUtf8("\u2611 ");
        if (!checked && text != QString::fromUtf8("\u2610 "))
            continue;
        QTextCursor cursor(block);
        QTextBlockFormat format = block.blockFormat();
        format.setMarker(checked ? QTextBlockFormat::MarkerType::Checked
                                 : QTextBlockFormat::MarkerType::Unchecked);
        cursor.setBlockFormat(format);
        cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, 2);
        cursor.removeSelectedText();
    }
}

bool isHiddenBeforeTable(const QTextBlock &block)
{
    const QTextBlockFormat format = block.blockFormat();
    return block.length() == 1 && !block.textList() &&
           !format.hasProperty(QTextFormat::PageBreakPolicy) &&
           !format.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth);
}

QTextTable *insertTable(QTextCursor &cursor, int rows, int columns)
{
    QTextTableFormat format;
    QVector<QTextLength> widths;

    format.setBorder(1);
    format.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    format.setBorderBrush(QColor(0x80, 0x80, 0x80));
    format.setBorderCollapse(true);
    format.setCellPadding(4);
    format.setCellSpacing(0);
    format.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    for (int i = 0; i < columns; i++)
        widths << QTextLength(QTextLength::PercentageLength, 100.0 / columns);
    format.setColumnWidthConstraints(widths);
    return cursor.insertTable(rows, columns, format);
}

void insertPageBreak(QTextCursor &cursor)
{
    EditBlock step(cursor);
    if (cursor.hasSelection() || !cursor.atBlockStart())
        cursor.insertBlock();
    QTextBlockFormat format;
    format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
    cursor.mergeBlockFormat(format);
}

} // namespace wordproc
