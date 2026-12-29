// Formatting of characters and paragraphs, without any widget. Every function that changes
// something is one step to undo, and works on the selection of the cursor.
#pragma once

#include <QColor>
#include <QString>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextFormat>
#include <QTextList>

#include <functional>

namespace wordproc {

// From one position of a cursor to another one.
struct Range {
    int start, end;
};
// What the cursor has selected: in a table this can be a rectangle of cells, one range for each.
QList<Range> selectedRanges(const QTextCursor &cursor);
QString selectedText(const QTextCursor &cursor);

// OtherHeading are the levels 4 to 6, which files may have and the menu does not offer.
enum class ParagraphStyle { Text, Title, Heading1, Heading2, Heading3, OtherHeading };

// Marks a paragraph as the title of the document. All other styles are levels of headings, for
// which QTextBlockFormat has a property.
constexpr int titleProperty = QTextFormat::UserProperty + 1;

ParagraphStyle styleOf(const QTextBlockFormat &format);
// What the style says about the paragraph and about its characters.
QTextBlockFormat styleBlockFormat(ParagraphStyle style, int headingLevel = 4);
QTextCharFormat styleCharFormat(const QTextBlockFormat &format);
void setParagraphStyle(QTextCursor cursor, ParagraphStyle style);

constexpr double smallestSize = 1, largestSize = 400;

// The name of the first font, and the size in points that is really used. Both know what applies to
// text without a font or without a size of its own.
QString fontFamily(const QTextCharFormat &format);
QStringList fontFamilies(const QTextCharFormat &format);
void setFontFamilies(QTextCharFormat &format, const QStringList &families);
double fontSize(const QTextCharFormat &format);

// What the controls show. With different fonts or sizes in the selection these are empty and 0;
// everything else describes the first character.
struct CharacterState {
    QString family;
    double size = 0;
    bool bold = false, italic = false, underline = false, strikeOut = false;
    bool superscript = false, subscript = false;
    QColor color, background; // invalid: none of its own
    QString link;
};
CharacterState characterState(const QTextCursor &cursor);

struct ParagraphState {
    ParagraphStyle style = ParagraphStyle::Text;
    Qt::Alignment alignment = Qt::AlignLeft;
    double lineSpacing = 1;
    bool bullets = false, numbers = false;
};
ParagraphState paragraphState(const QTextCursor &cursor);

// Without a selection these change what is typed next.
void mergeCharacterFormat(QTextCursor &cursor, const QTextCharFormat &format);
// For taking something away, which merging cannot do.
void changeCharacterFormat(QTextCursor &cursor,
                           const std::function<void(QTextCharFormat &)> &change);
void clearCharacterFormat(QTextCursor &cursor);

void setLineSpacing(QTextCursor cursor, double factor);
double lineSpacing(const QTextBlockFormat &format);
void changeIndent(QTextCursor cursor, int steps);
void toggleList(QTextCursor cursor, bool numbered);
bool isNumbered(QTextListFormat::Style style);
// For files that write a numbered list in several pieces, each with its first number: joins this
// piece to the last list before it that goes on with this number. False if there is none.
bool continueList(QTextList *list, int firstNumber);

// The colour of links: the same on the screen, on paper and in files.
QColor linkColor();
QTextCharFormat linkFormat(const QString &address);
// Text that is not (or no longer) a link.
void clearLink(QTextCharFormat &format);
// Whether text that is typed here stands between two characters of the same link.
bool isInsideLink(const QTextCursor &cursor);
// What is typed into this empty paragraph gets this format: never that of a link, nor the colour of
// the table cell.
QTextCharFormat formatOfEmpty(const QTextBlock &block);
// The text of the selection, or `text`, becomes a link. An empty address takes the link away.
void setLink(QTextCursor &cursor, const QString &address, const QString &text = QString());
// Only addresses that a document may lead to: web, mail and files, no scripts.
bool isSafeLink(const QString &address);

// The items of a list of tasks have a box, which other formats than Markdown write as a character.
QString checkBox(const QTextBlock &block);
void readCheckBoxes(QTextDocument &document);

// Qt needs a paragraph in front of a table and does not show it if it is like this one: empty,
// outside of lists, and without a page break or a rule.
bool isHiddenBeforeTable(const QTextBlock &block);
QTextTable *insertTable(QTextCursor &cursor, int rows, int columns);

// The start of a page is forced before the paragraph of the cursor.
void insertPageBreak(QTextCursor &cursor);

} // namespace wordproc
