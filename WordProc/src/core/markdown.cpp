#include "markdown.h"

#include "editing.h"
#include "html.h"
#include "i18n.h"

#include <QRegularExpression>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QUrl>

#include <algorithm>

namespace wordproc {

namespace {

// Marks HTML and footnotes, which are shown as they stand in the file and written like that again.
constexpr int sourceProperty = QTextFormat::UserProperty + 2;

// The only text that may be written without a backslash because of this property, wherever the user
// has typed something into it.
const QRegularExpression &sourceText()
{
    static const QRegularExpression text(
        QStringLiteral("</?[A-Za-z][A-Za-z0-9-]*(\\s[^<>]*)?/?>|<!--.*?-->|\\[\\^[^\\]\\s]+\\]"));
    return text;
}

// Text that would mean something in Markdown gets a backslash. `behind` is the character that follows.
QString escaped(const QString &text, QChar behind = QLatin1Char(' '))
{
    static const QString special = QStringLiteral("\\`*_[]<>~|");
    QString out;
    const QString clean = withoutControls(text);

    for (int i = 0; i < clean.size(); i++) {
        const QChar c = clean[i];
        const QChar next = i + 1 < clean.size() ? clean[i + 1] : behind;
        const bool entity = c == QLatin1Char('&') &&
                            (next.isLetter() || next == QLatin1Char('#')); // &amp; and &#38;
        const bool image = c == QLatin1Char('!') && next == QLatin1Char('[');
        if (special.contains(c) || entity || image)
            out += QLatin1Char('\\');
        out += c;
    }
    return out;
}

// What only has a meaning at the start of a line.
QString escapedStart(const QString &line)
{
    static const QRegularExpression marker(QStringLiteral("^(#{1,6}(?=\\s|$)|[-+](?=\\s|$)|=+\\s*$|-[-\\s]*$)"));
    static const QRegularExpression number(QStringLiteral("^(\\d{1,9})([.)])(?=\\s|$)"));

    if (marker.match(line).hasMatch())
        return QLatin1Char('\\') + line;
    const auto match = number.match(line);
    if (match.hasMatch())
        return match.captured(1) + QLatin1Char('\\') + line.mid(match.capturedLength(1));
    return line;
}

// Reads a text without HTML. Inside of an edit block Qt does not lay a paragraph out again for each
// piece of it.
void parseMarkdown(const QString &text, QTextDocument &document)
{
    // Qt 6 underlines _text_, which is italic everywhere else.
    constexpr int underline = 0x4000;
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    document.setMarkdown(text, QTextDocument::MarkdownFeatures(
                                   (int(QTextDocument::MarkdownDialectGitHub) & ~underline) |
                                   int(QTextDocument::MarkdownNoHTML)));
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    // Qt 5 puts one empty line too many at the end of each block of code.
    const auto isCodeLine = [](const QTextBlock &block) {
        return block.blockFormat().hasProperty(QTextFormat::BlockCodeFence) ||
               block.blockFormat().hasProperty(QTextFormat::BlockCodeLanguage);
    };
    for (QTextBlock block = document.lastBlock(); block.blockNumber() > 0;) {
        const QTextBlock before = block.previous(), after = block.next();
        if (block.length() == 1 && isCodeLine(block) && isCodeLine(before) &&
            !(after.isValid() && isCodeLine(after) &&
              after.blockFormat().property(QTextFormat::BlockCodeLanguage) ==
                  block.blockFormat().property(QTextFormat::BlockCodeLanguage))) {
            cursor.setPosition(block.position());
            cursor.deletePreviousChar();
        }
        block = before;
    }
#endif
    cursor.endEditBlock();
}

bool isCode(const QTextCharFormat &format)
{
    if (format.fontFixedPitch())
        return true;
    const QString family = fontFamilies(format).value(0);
    return family.compare(QLatin1String("monospace"), Qt::CaseInsensitive) == 0;
}

QString escapedAddress(const QString &address)
{
    static const QRegularExpression entity(QStringLiteral("&(?=#?[A-Za-z0-9]+;)"));
    QString out;
    for (const QChar c : withoutControls(address)) {
        if (c == QLatin1Char('<') || c == QLatin1Char('>') || c == QLatin1Char('\n'))
            out += QStringLiteral("%%1").arg(c.unicode(), 2, 16, QLatin1Char('0')).toUpper();
        else if (c == QLatin1Char('\\'))
            out += QStringLiteral("\\\\");
        else
            out += c;
    }
    out.replace(entity, QStringLiteral("\\&"));
    return QLatin1Char('<') + out + QLatin1Char('>');
}

// As above, but HTML and footnotes stay as they are.
QString escapedSource(const QString &text, QChar behind)
{
    QString out;
    int done = 0;
    for (auto it = sourceText().globalMatch(text); it.hasNext();) {
        const auto match = it.next();
        out += escaped(text.mid(done, match.capturedStart() - done)) + match.captured();
        done = int(match.capturedEnd());
    }
    return out + escaped(text.mid(done), behind);
}

// The short form for a link whose text is the address, or nothing if it is none.
QString ownAddress(const QString &text, const QString &link)
{
    static const QRegularExpression address(QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]{1,31}:[^\\s<>]*$"));
    static const QRegularExpression mail(
        QStringLiteral("^[A-Za-z0-9._+-]+@[A-Za-z0-9-]+(\\.[A-Za-z0-9-]+)+$"));
    static const QRegularExpression entity(QStringLiteral("&#?[A-Za-z0-9]+;"));
    if (text.contains(entity)) // not every program reads this in the same way
        return QString();
    const bool same = (text == link && address.match(text).hasMatch()) ||
                      (QStringLiteral("mailto:") + text == link && mail.match(text).hasMatch());
    return same ? QLatin1Char('<') + text + QLatin1Char('>') : QString();
}

// Something that looks like an address would become a link inside of the link.
QString withoutAddresses(const QString &escapedText)
{
    return QString(escapedText)
        .replace(QLatin1String("://"), QLatin1String("\\://"))
        .replace(QLatin1String("www."), QLatin1String("www\\."))
        .replace(QLatin1Char('@'), QLatin1String("\\@"));
}

QString escapedTitle(const QString &title)
{
    if (title.isEmpty())
        return QString();
    return QStringLiteral(" \"") +
           escaped(title.simplified()).replace(QLatin1Char('"'), QLatin1String("\\\"")) +
           QLatin1Char('"');
}

class Writer
{
public:
    explicit Writer(const Document &document) : m_document(document) {}
    QString write()
    {
        writeFrame(m_document.rootFrame()->begin());
        return m_out;
    }

private:
    enum class Place { Paragraph, Heading, Cell, HeaderCell }; // all but the first have one line
    QString inlineText(const QTextBlock &block, Place place) const;
    void writeFrame(QTextFrame::iterator it);
    void writeBlock(const QTextBlock &block);
    void beginCode(const QTextBlock &block, const QString &before);
    void endCode();
    void writeTable(const QTextTable *table);
    void collectTexts(QTextFrame::iterator it, Place place, QStringList &texts) const;
    QString placeOf(const QTextBlock &block, bool code);
    void separate(const QString &before);

    const Document &m_document;
    QString m_out;
    QString m_before; // what the lines of the last paragraph began with
    struct Level {
        const QTextList *list;
        int number;
        int width; // of the mark, which the following lines are indented by
        int quote; // the level of the quotation in which the item stands
    };
    QList<Level> m_levels;
    QHash<const QTextList *, int> m_numbers;
    bool m_inCode = false;
    QTextBlockFormat m_code; // of the lines of code that are being written
    QString m_fence;
    bool m_afterItem = false; // the last paragraph was the item of a list
    bool m_otherMark = false; // a second list right after the first one needs another mark
};

const auto quoteMark = QStringLiteral("> ");

QString withoutBlanksAtEnd(QString text)
{
    while (text.endsWith(QLatin1Char(' ')))
        text.chop(1);
    return text;
}

// An empty line between the last paragraph and one whose lines begin with `before`. A quotation that
// both are in must not end there.
void Writer::separate(const QString &before)
{
    if (m_out.isEmpty())
        return;
    int common = 0;
    while (common < before.size() && common < m_before.size() && before[common] == m_before[common])
        common++;
    m_out += withoutBlanksAtEnd(before.left(common)) + QLatin1Char('\n');
}

// What the lines of a paragraph that is no item begin with. If it belongs to an item, it is indented
// like its text: by one step for each level, and one for each quotation.
QString Writer::placeOf(const QTextBlock &block, bool code)
{
    const QTextBlockFormat format = block.blockFormat();
    const int quote = qBound(0, format.intProperty(QTextFormat::BlockQuoteLevel), 100);
    int level = qRound(format.leftMargin() / 40) - quote;
    if (level < 0 || level > m_levels.size() || (block.length() == 1 && !code) ||
        qAbs(format.leftMargin() - 40 * (level + quote)) > 1 ||
        (level > 0 && m_levels[level - 1].quote > quote))
        level = 0;
    while (m_levels.size() > level)
        m_levels.removeLast();
    int indent = 0;
    for (const Level &l : m_levels)
        indent += l.width;
    const int outside = m_levels.isEmpty() ? quote : m_levels.last().quote;
    return quoteMark.repeated(outside) + QString(indent, QLatin1Char(' ')) +
           quoteMark.repeated(quote - outside);
}

enum Marks { Bold = 1, Italic = 2, Strike = 4, AllMarks = 7 };

// Text with the same meaning everywhere.
struct Run {
    QString text, link, title;
    int marks = 0;
    bool code = false, picture = false, source = false;
};

QList<Run> runsOf(const QTextBlock &block, const Document *document, bool heading)
{
    QList<Run> runs;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        const QTextCharFormat f = fragment.charFormat();
        Run run;
        run.link = f.isAnchor() ? f.anchorHref() : QString();
        run.title = run.link.isEmpty() ? QString() : f.toolTip();
        run.source = f.boolProperty(sourceProperty);
        run.marks = (f.fontWeight() >= QFont::DemiBold && !heading ? Bold : 0) |
                    (f.fontItalic() ? Italic : 0) | (f.fontStrikeOut() ? Strike : 0);
        run.picture = f.isImageFormat();
        run.code = !run.picture && isCode(f);
        if (run.picture) {
            const QString name = f.toImageFormat().name();
            const Document::Picture picture = document ? document->picture(name) : Document::Picture();
            // A picture in a Markdown file is the name of another file. Those that the file came
            // with keep their name; others cannot be written and are reported as lost.
            if (!picture.data.isEmpty() && !picture.isFile)
                continue;
            run.text = QStringLiteral("![") + escaped(f.stringProperty(QTextFormat::ImageAltText)) +
                       QStringLiteral("](") + escapedAddress(name) +
                       escapedTitle(f.stringProperty(QTextFormat::ImageTitle)) + QLatin1Char(')');
            run.text = run.text.repeated(fragment.length()); // the same picture several times
            run.marks = 0;
        } else {
            run.text = fragment.text().remove(QChar(QChar::ObjectReplacementCharacter));
        }
        if (!runs.isEmpty() && !run.picture && !runs.last().picture &&
            runs.last().link == run.link && runs.last().title == run.title &&
            runs.last().source == run.source && runs.last().marks == run.marks &&
            runs.last().code == run.code)
            runs.last().text += run.text; // other fonts or colours make no difference here
        else if (!run.text.isEmpty())
            runs << run;
    }
    return runs;
}

struct WritingStyle {
    QChar italic = QLatin1Char('*');
    bool marksAroundLinks = true; // if they go on behind the link
    bool inTable = false;
};

QString codeText(QString text, bool inTable)
{
    text.replace(QChar(QChar::LineSeparator), QLatin1Char(' '));
    // The fence is longer than every row of such marks in the text.
    int longest = 0, now = 0;
    for (const QChar c : text) {
        now = c == QLatin1Char('`') ? now + 1 : 0;
        longest = qMax(longest, now);
    }
    const QString fence(longest + 1, QLatin1Char('`'));
    const QString pad = longest ? QStringLiteral(" ") : QString();
    if (inTable)
        text.replace(QLatin1Char('|'), QLatin1String("\\|"));
    return fence + pad + text + pad + fence;
}

// A piece of a paragraph: blanks, text, or something complete such as a link.
struct Piece {
    enum Kind { Blank, Text, Complete } kind;
    QString text;
    int marks;
    bool source, isInLink;
};

// Marks stand inside of each other, and directly at the text instead of beside a space.
QString withMarks(QList<Piece> pieces, const WritingStyle &style)
{
    for (int i = int(pieces.size()) - 1; i > 0; i--) {
        if (pieces[i].kind == Piece::Blank && pieces[i - 1].kind == Piece::Blank) {
            pieces[i - 1].text += pieces[i].text;
            pieces[i - 1].marks &= pieces[i].marks;
            pieces.removeAt(i);
        }
    }
    // Between a letter and a sign, marks neither begin nor end anything: the sign must stand outside.
    // Other symbols than those of ASCII are signs for some programs only.
    const auto canBeSign = [](QChar c) { return c.isPunct() || c.isSymbol() || c.isSurrogate(); };
    const auto isSign = [](QChar c) {
        return c.isSpace() || c.isPunct() || (c.isSymbol() && c.unicode() < 128);
    };
    const QChar blank = QLatin1Char(' ');
    QString out;
    QList<int> open;
    const auto isOpen = [&] {
        int all = 0;
        for (const int mark : open)
            all |= mark;
        return all;
    };
    const auto markText = [&](int mark) {
        return mark == Bold ? QStringLiteral("**") : mark == Strike ? QStringLiteral("~~") : QString(style.italic);
    };
    // Closes these marks, and those inside of them for a moment.
    const auto close = [&](int marks) {
        while (isOpen() & marks)
            out += markText(open.takeLast());
    };
    const auto written = [&](const QString &text, const Piece &piece, QChar behind) {
        // In a table a "|" needs a backslash, wherever it stands.
        const bool source = piece.source && !(style.inTable && text.contains(QLatin1Char('|')));
        const QString result = source ? escapedSource(text, behind) : escaped(text, behind);
        return piece.isInLink ? withoutAddresses(result) : result;
    };

    for (int i = 0; i < pieces.size(); i++) {
        const Piece &piece = pieces[i];
        if (piece.kind == Piece::Blank) {
            const int behind = i + 1 < pieces.size() ? pieces[i + 1].marks : 0;
            close(AllMarks & ~(piece.marks & behind));
            out += piece.text;
            continue;
        }
        const QChar before = out.isEmpty() ? blank : out.back();
        close(AllMarks & ~piece.marks);
        // How far each mark reaches; the longest stands outside.
        QList<QPair<int, int>> missing;
        int staying = i + 1 < pieces.size() ? pieces[i + 1].marks & piece.marks : 0;
        for (const int mark : {Strike, Bold, Italic}) {
            if (!(piece.marks & mark) || (isOpen() & mark))
                continue;
            int last = i;
            for (int k = i + 1; k < pieces.size() && (pieces[k].marks & mark); k++)
                if (pieces[k].kind != Piece::Blank)
                    last = k;
            missing << qMakePair(-last, mark);
        }
        std::stable_sort(missing.begin(), missing.end(),
                         [](const auto &a, const auto &b) { return a.first < b.first; });

        const QChar next = i + 1 < pieces.size() ? pieces[i + 1].text[0] : blank;
        int front = 0, back = int(piece.text.size());
        if (piece.kind == Piece::Text) {
            if (!missing.isEmpty() && !isSign(before))
                while (front < back && canBeSign(piece.text[front]))
                    front++;
            if ((piece.marks & ~staying) && !isSign(next))
                while (back > front && canBeSign(piece.text[back - 1]))
                    back--;
        }
        if (front == back) // only signs
            staying &= isOpen();
        const auto charAt = [&](int at) { return at < piece.text.size() ? piece.text[at] : next; };
        out += written(piece.text.left(front), piece, charAt(front));
        if (front < back) {
            for (const auto &mark : missing) {
                out += markText(mark.second);
                open << mark.second;
            }
            out += piece.kind == Piece::Complete
                       ? piece.text
                       : written(piece.text.mid(front, back - front), piece, charAt(back));
        }
        close(AllMarks & ~staying);
        out += written(piece.text.mid(back), piece, next);
    }
    close(AllMarks);
    return out;
}

// Appends the text of a run, with the blanks at its ends as pieces of their own.
void addPieces(QList<Piece> &pieces, const Run &run, const WritingStyle &style)
{
    int front = 0, back = int(run.text.size());
    while (front < back && run.text[front].isSpace())
        front++;
    while (back > front && run.text[back - 1].isSpace())
        back--;
    const auto add = [&](Piece::Kind kind, const QString &text) {
        // Nobody sees whether a blank is bold or italic.
        const int marks = kind == Piece::Blank ? run.marks | Bold | Italic : run.marks;
        if (!text.isEmpty())
            pieces << Piece{kind, text, marks, run.source, !run.link.isEmpty()};
    };
    if (run.picture) {
        add(Piece::Complete, run.text);
        return;
    }
    add(Piece::Blank, run.text.left(front));
    const QString text = run.text.mid(front, back - front);
    const QString own = run.code || !run.title.isEmpty() ? QString() : ownAddress(text, run.link);
    if (run.code && !text.isEmpty())
        add(Piece::Complete, codeText(text, style.inTable));
    else if (!own.isEmpty())
        add(Piece::Complete, own);
    else
        add(Piece::Text, text);
    add(Piece::Blank, run.text.mid(back));
}

QString written(const QList<Run> &runs, const WritingStyle &style)
{
    QList<Piece> pieces;
    for (int i = 0, end; i < runs.size(); i = end) {
        end = i + 1;
        if (runs[i].link.isEmpty()) {
            addPieces(pieces, runs[i], style);
            continue;
        }
        while (end < runs.size() && runs[end].link == runs[i].link && runs[end].title == runs[i].title)
            end++;
        QList<Piece> inside;
        for (int k = i; k < end; k++)
            addPieces(inside, runs[k], style);
        while (!inside.isEmpty() && inside.first().kind == Piece::Blank)
            pieces << inside.takeFirst();
        QList<Piece> behind;
        while (!inside.isEmpty() && inside.last().kind == Piece::Blank)
            behind.prepend(inside.takeLast());
        if (inside.size() == 1 && inside[0].kind == Piece::Complete &&
            inside[0].text.startsWith(QLatin1Char('<'))) {
            pieces << inside[0]; // the short form
        } else if (!inside.isEmpty()) {
            int marks = AllMarks;
            for (const Piece &piece : inside)
                marks &= piece.marks;
            const auto beside = [&](int k, int step) {
                int all = AllMarks;
                for (; k >= 0 && k < runs.size() && runs[k].text.trimmed().isEmpty(); k += step)
                    all &= runs[k].marks | Bold | Italic;
                return k >= 0 && k < runs.size() ? runs[k].marks & all : 0;
            };
            marks &= style.marksAroundLinks ? beside(i - 1, -1) | beside(end, 1) : 0;
            for (Piece &piece : inside)
                piece.marks &= ~marks;
            pieces << Piece{Piece::Complete,
                            QLatin1Char('[') + withMarks(inside, style) + QStringLiteral("](") +
                                escapedAddress(runs[i].link) + escapedTitle(runs[i].title) +
                                QLatin1Char(')'),
                            marks, false, false};
        }
        pieces << behind;
    }
    return withMarks(pieces, style);
}

// Compares only what can be seen: how many characters have another format, or -1 if it is another text.
int difference(const QList<Run> &a, const QList<Run> &b)
{
    struct Letter {
        QChar c;
        const Run *run;
    };
    const auto lettersOf = [](const QList<Run> &runs) {
        QList<Letter> letters;
        for (const Run &run : runs)
            for (const QChar c : run.text)
                if (!run.picture && !c.isSpace())
                    letters << Letter{c, &run};
        return letters;
    };
    const QList<Letter> x = lettersOf(a), y = lettersOf(b);
    int different = 0;
    if (x.size() != y.size())
        return -1;
    for (int i = 0; i < x.size(); i++) {
        if (x[i].c != y[i].c)
            return -1;
        different += x[i].run->marks != y[i].run->marks || x[i].run->link != y[i].run->link ||
                     x[i].run->code != y[i].run->code;
    }
    return different;
}

// Marks that touch other text or each other can mean something else than they should. So the result is
// read again, and another way is tried if it is not the same. The text is more important than its
// format: in the end the marks are left out.
QString Writer::inlineText(const QTextBlock &block, Place place) const
{
    const bool heading = place == Place::HeaderCell || block.blockFormat().headingLevel() > 0 ||
                         block.blockFormat().boolProperty(titleProperty);
    const QList<Run> runs = runsOf(block, &m_document, heading);
    int marks = 0;
    for (const Run &run : runs)
        marks |= run.marks;

    WritingStyle style;
    style.inTable = place == Place::Cell || place == Place::HeaderCell;
    QString best;
    int least = -1;
    const auto attempt = [&](int wanted, QChar italic, bool around) {
        QList<Run> some;
        for (Run run : runs) {
            run.marks &= wanted;
            if (!some.isEmpty() && !run.picture && !some.last().picture && some.last().marks == run.marks &&
                some.last().link == run.link && some.last().title == run.title &&
                some.last().source == run.source && some.last().code == run.code)
                some.last().text += run.text;
            else
                some << run;
        }
        style.italic = italic;
        style.marksAroundLinks = around;
        const QString text = written(some, style);
        if (wanted == 0) {
            if (least < 0)
                best = text;
            return;
        }
        WritingStyle outside = style;
        outside.inTable = false;
        QTextDocument test;
        // A letter at the start and at the end, so that this is a paragraph with ordinary spaces.
        parseMarkdown(QStringLiteral("x ") + (style.inTable ? written(some, outside) : text) +
                          QStringLiteral(" x"), test);
        Run letter;
        letter.text = QStringLiteral("x");
        QList<Run> all = runs;
        all.prepend(letter);
        all.append(letter);
        const int found = test.blockCount() == 1 ? difference(all, runsOf(test.begin(), nullptr, false)) : -1;
        if (found >= 0 && (least < 0 || found < least)) {
            least = found;
            best = text;
        }
    };
    const QChar star = QLatin1Char('*'), line = QLatin1Char('_');
    if (marks) {
        attempt(AllMarks, star, true);
        if (least != 0)
            attempt(AllMarks, star, false);
        if (least != 0 && (marks & Italic)) {
            attempt(AllMarks, line, true);
            if (least != 0)
                attempt(AllMarks, line, false);
        }
        for (const int fewer : {Bold | Italic, int(Bold), int(Italic)})
            if (least < 0)
                attempt(fewer, star, false);
    }
    if (least < 0)
        attempt(0, star, false);

    static const QRegularExpression lineBreak(QStringLiteral("[ \\t]*\\x{2028}[ \\t]*"));
    best.replace(lineBreak,
                 place == Place::Paragraph ? QStringLiteral("\\\n") : QStringLiteral(" "));
    return best;
}

bool isSameCode(const QTextBlockFormat &a, const QTextBlockFormat &b)
{
    return a.property(QTextFormat::BlockCodeFence) == b.property(QTextFormat::BlockCodeFence) &&
           a.property(QTextFormat::BlockCodeLanguage) == b.property(QTextFormat::BlockCodeLanguage) &&
           a.property(QTextFormat::BlockQuoteLevel) == b.property(QTextFormat::BlockQuoteLevel) &&
           a.leftMargin() == b.leftMargin();
}

void Writer::beginCode(const QTextBlock &block, const QString &before)
{
    static const QRegularExpression marks(QStringLiteral("^[ \\t]*(`{3,})"));
    separate(before);
    m_before = before;
    m_afterItem = false;
    m_code = block.blockFormat();
    m_inCode = true;
    // Longer than every fence inside of the code.
    m_fence = QStringLiteral("```");
    for (QTextBlock line = block; line.isValid() && isSameCode(line.blockFormat(), m_code);
         line = line.next()) {
        const QString inside = marks.match(line.text()).captured(1);
        if (inside.size() >= m_fence.size())
            m_fence = inside + QLatin1Char('`');
    }
    m_out += m_before + m_fence + m_code.stringProperty(QTextFormat::BlockCodeLanguage) +
             QLatin1Char('\n');
}

void Writer::endCode()
{
    if (m_inCode)
        m_out += m_before + m_fence + QLatin1Char('\n');
    m_inCode = false;
}

void Writer::writeBlock(const QTextBlock &block)
{
    const QTextBlockFormat format = block.blockFormat();
    const bool code = format.hasProperty(QTextFormat::BlockCodeFence) ||
                      format.hasProperty(QTextFormat::BlockCodeLanguage) ||
                      format.nonBreakableLines();

    // Two pieces of code can follow each other, for example one with fences and one without.
    if (m_inCode && !(code && isSameCode(format, m_code)))
        endCode();
    if (code) {
        if (!m_inCode)
            beginCode(block, placeOf(block, true));
        for (const QString &line : block.text().split(QChar(QChar::LineSeparator)))
            m_out += (line.isEmpty() ? withoutBlanksAtEnd(m_before) : m_before + line) + QLatin1Char('\n');
        return;
    }
    if (format.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth)) {
        const QString before = placeOf(block, true);
        separate(before);
        m_out += before + QStringLiteral("- - -\n");
        m_before = before;
        m_afterItem = false;
        if (block.length() == 1)
            return;
    }

    const int heading = format.boolProperty(titleProperty) ? 1 : qMin(format.headingLevel(), 6);
    QString text = inlineText(block, heading > 0 ? Place::Heading : Place::Paragraph);
    // Spaces at the ends would vanish or mean something: four are code, two are a new line.
    while (text.startsWith(QLatin1Char(' ')) || text.startsWith(QLatin1Char('\t')))
        text.remove(0, 1);
    while (text.endsWith(QLatin1Char(' ')) || text.endsWith(QLatin1Char('\t')))
        text.chop(1);

    const QTextList *list = block.textList();
    if (text.isEmpty() && !list)
        return; // such paragraphs do not exist in Markdown, but such items do
    QString begin, rest;
    if (list) {
        const int quote = qBound(0, format.intProperty(QTextFormat::BlockQuoteLevel), 100);
        const int level = qBound(1, list->format().indent(), 10);
        const bool numbered = isNumbered(list->format().style());
        const auto before = m_levels.size();
        if (!m_levels.isEmpty() && level == 1 && m_levels.first().list != list &&
            m_levels.first().quote == quote &&
            isNumbered(m_levels.first().list->format().style()) == numbered)
            m_otherMark = !m_otherMark;
        else if (m_levels.isEmpty() || (level == 1 && m_levels.first().list != list))
            m_otherMark = false;
        while (m_levels.size() > level || (m_levels.size() == level && m_levels.last().list != list))
            m_levels.removeLast();
        const QString quotes = quoteMark.repeated(quote);
        const bool first = m_levels.isEmpty();
        if (first || m_levels.last().list != list)
            m_levels << Level{list, m_numbers.value(list, 0), 2, quote};
        // Directly below the text of the item outside, a mark without a text or with another number
        // than 1 would belong to this text.
        const bool deeper = m_levels.size() > before;
        if (first || !m_afterItem ||
            (deeper && (text.isEmpty() || (numbered && m_levels.last().number > 0))))
            separate(quotes);
        Level &here = m_levels.last();
        here.number++;
        m_numbers[list] = here.number;
        QString mark = numbered ? QString::number(here.number) +
                                      (m_otherMark ? QLatin1Char(')') : QLatin1Char('.'))
                                : QString(m_otherMark ? QLatin1Char('+') : QLatin1Char('-'));
        mark += QLatin1Char(' ');
        here.width = int(mark.size());
        int indent = 0;
        for (int i = 0; i + 1 < m_levels.size(); i++)
            indent += m_levels[i].width;
        if (format.marker() == QTextBlockFormat::MarkerType::Checked)
            mark += QStringLiteral("[x] ");
        else if (format.marker() == QTextBlockFormat::MarkerType::Unchecked)
            mark += QStringLiteral("[ ] ");
        begin = quotes + QString(indent, QLatin1Char(' ')) + mark;
        rest = quotes + QString(indent + here.width, QLatin1Char(' '));
    } else {
        begin = rest = placeOf(block, false);
    }

    if (text.isEmpty()) {
        begin = withoutBlanksAtEnd(begin);
    } else if (heading > 0) {
        text = QString(heading, QLatin1Char('#')) + QLatin1Char(' ') + text;
        if (text.endsWith(QLatin1Char('#')))
            text.insert(text.size() - 1, QLatin1Char('\\'));
    } else {
        QStringList lines = text.split(QLatin1Char('\n'));
        for (QString &line : lines) {
            while (line.startsWith(QLatin1Char(' ')) || line.startsWith(QLatin1Char('\t')))
                line.remove(0, 1);
            line = escapedStart(line);
        }
        text = lines.join(QLatin1Char('\n') + rest);
    }
    if (!list)
        separate(rest);
    m_out += begin + text + QLatin1Char('\n');
    m_before = rest;
    m_afterItem = list;
}

// All paragraphs in a cell, also those of tables inside of it: a cell has a single line, but its
// words must not get lost.
void Writer::collectTexts(QTextFrame::iterator it, Place place, QStringList &texts) const
{
    for (; !it.atEnd(); ++it) {
        if (it.currentBlock().isValid()) {
            const QString text = inlineText(it.currentBlock(), place).trimmed();
            if (!text.isEmpty())
                texts << text;
        } else if (const auto *table = qobject_cast<const QTextTable *>(it.currentFrame())) {
            for (int r = 0; r < table->rows(); r++)
                for (int c = 0; c < table->columns(); c++) {
                    const QTextTableCell cell = table->cellAt(r, c);
                    if (cell.row() == r && cell.column() == c)
                        collectTexts(cell.begin(), place, texts);
                }
        } else if (it.currentFrame()) {
            collectTexts(it.currentFrame()->begin(), place, texts);
        }
    }
}

void Writer::writeTable(const QTextTable *table)
{
    separate(QString());
    m_before.clear();
    m_afterItem = false;
    m_levels.clear();
    for (int r = 0; r < table->rows(); r++) {
        QString line = QStringLiteral("|");
        for (int c = 0; c < table->columns(); c++) {
            const QTextTableCell cell = table->cellAt(r, c);
            QStringList parts;
            if (cell.row() == r && cell.column() == c)
                collectTexts(cell.begin(),
                             r < table->format().headerRowCount() ? Place::HeaderCell : Place::Cell,
                             parts);
            line += QLatin1Char(' ') + parts.join(QLatin1Char(' ')) + QStringLiteral(" |");
        }
        m_out += line + QLatin1Char('\n');
        if (r > 0)
            continue;
        m_out += QLatin1Char('|');
        for (int c = 0; c < table->columns(); c++) {
            const Qt::Alignment a = markdownAlignment(table, c);
            m_out += a == Qt::AlignRight     ? QStringLiteral(" ---: |")
                     : a == Qt::AlignHCenter ? QStringLiteral(" :---: |")
                                             : QStringLiteral(" --- |");
        }
        m_out += QLatin1Char('\n');
    }
}

void Writer::writeFrame(QTextFrame::iterator it)
{
    for (; !it.atEnd(); ++it) {
        if (it.currentBlock().isValid()) {
            writeBlock(it.currentBlock());
        } else if (it.currentFrame()) {
            endCode();
            if (const auto *table = qobject_cast<const QTextTable *>(it.currentFrame()))
                writeTable(table);
            else
                writeFrame(it.currentFrame()->begin());
        }
    }
    endCode();
}

} // namespace

Qt::Alignment markdownAlignment(const QTextTable *table, int column)
{
    // Qt tells it in the rows below the header, not in the header itself.
    const int first = table->rows() > 1 ? 1 : 0;
    Qt::Alignment result;
    for (int r = first; r < table->rows(); r++) {
        const QTextTableCell cell = table->cellAt(r, column);
        const Qt::Alignment a = cell.firstCursorPosition().blockFormat().alignment() &
                                (Qt::AlignRight | Qt::AlignHCenter);
        if (r == first)
            result = a;
        else if (a != result)
            return Qt::AlignLeft;
    }
    return result == Qt::AlignRight || result == Qt::AlignHCenter ? result : Qt::AlignLeft;
}

QString writeMarkdown(const Document &document)
{
    return Writer(document).write();
}

namespace {

// Qt only makes the text of a heading bold and large if nothing else is said about it.
void applyHeadingStyle(const QTextBlock &block)
{
    const QTextBlockFormat old = block.blockFormat();
    const QTextBlockFormat style = styleBlockFormat(styleOf(old), old.headingLevel());
    QTextBlockFormat format = old;
    format.setTopMargin(style.topMargin());
    format.setBottomMargin(style.bottomMargin());
    QTextCursor cursor(block);
    cursor.setBlockFormat(format);
    cursor.setBlockCharFormat(styleCharFormat(style));
    cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    cursor.mergeCharFormat(styleCharFormat(style));
}

// Finds the lines of code between fences, from the first line of a text to the last.
class Fences
{
public:
    // Whether this line is code or a fence.
    bool isCode(const QString &line)
    {
        static const QRegularExpression fence(QStringLiteral("^[ \\t>]*(`{3,}|~{3,})(.*)$"));
        const auto match = fence.match(line);
        const QString marks = match.captured(1), rest = match.captured(2);
        if (m_open.isEmpty()) {
            // With another mark behind it this is code inside of a line.
            if (marks.startsWith(QLatin1Char('`')) && rest.contains(QLatin1Char('`')))
                return false;
            m_open = marks;
            m_indent = line.lastIndexOf(QLatin1Char('>'), match.capturedStart(1)) < 0 &&
                               line.lastIndexOf(QLatin1Char('\t'), match.capturedStart(1)) < 0
                           ? int(match.capturedStart(1))
                           : -1;
            return !marks.isEmpty();
        }
        if (marks.startsWith(m_open) && rest.trimmed().isEmpty())
            m_open.clear();
        return true;
    }
    // How many spaces stand before the text of the line that isCode() has just seen; -1 if it is not
    // between fences, or unknown.
    int indent() const { return m_open.isEmpty() ? -1 : m_indent; }

private:
    QString m_open;
    int m_indent = -1;
};

struct NumberedItem {
    int number;
    bool first; // nothing before it belongs to the same list
};

// The numbered items as they stand in the text. Qt does not tell the numbers. `listSteps` is the sum
// of the items in front of each item, in lists of any kind.
QList<NumberedItem> numberedItems(const QString &text, qint64 &listSteps)
{
    static const QRegularExpression item(
        QStringLiteral("^([ \\t>]*)(?:(\\d{1,9})([.)])|([-+*]))(?=\\s|$)"));
    struct Level {
        int text;  // the column where the text of the item begins
        QChar kind; // of its mark: another one begins another list
        int count;  // of the items up to here
    };
    QList<NumberedItem> items;
    QList<Level> levels;
    Fences fences;
    bool blankBefore = true;

    for (const QString &line : text.split(QLatin1Char('\n'))) {
        const bool blank = line.trimmed().isEmpty();
        const bool indented = line.startsWith(QLatin1Char(' ')) || line.startsWith(QLatin1Char('\t'));
        if (fences.isCode(line)) {
            if (!indented)
                levels.clear();
        } else if (!blank) {
            const auto match = item.match(line);
            const bool numbered = match.capturedLength(2) > 0;
            const int number = match.captured(2).toInt();
            const int column = int(match.capturedLength(1));
            // Inside of a paragraph only "1." begins a list, and four spaces are code.
            if (match.hasMatch() &&
                (!levels.isEmpty() || !numbered ||
                 ((blankBefore || number == 1) && !line.startsWith(QLatin1String("    "))))) {
                Level before{0, QChar(), 0};
                while (!levels.isEmpty() && column < levels.last().text)
                    before = levels.takeLast();
                const QChar kind = match.captured(numbered ? 3 : 4).at(0);
                if (numbered)
                    items << NumberedItem{number, before.kind != kind};
                levels << Level{int(match.capturedLength()) + 1, kind,
                                before.kind == kind ? before.count + 1 : 1};
                listSteps += levels.last().count;
            } else if (blankBefore && !indented) {
                levels.clear();
            }
        }
        blankBefore = blank;
    }
    return items;
}

// A list that goes on behind another paragraph is a new list for Qt, which begins with 1.
void applyListNumbers(const QList<NumberedItem> &items, Document &document)
{
    if (std::none_of(items.begin(), items.end(),
                     [](const NumberedItem &i) { return i.first && i.number != 1; }))
        return;
    QList<QTextBlock> blocks;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
        if (block.textList() && isNumbered(block.textList()->format().style()))
            blocks << block;
    bool lost = blocks.size() != items.size();
    for (int i = 0; i < blocks.size() && !lost; i++) {
        QTextList *list = blocks[i].textList();
        if (items[i].number != 1 && list->itemNumber(blocks[i]) == 0)
            lost = !continueList(list, items[i].number);
    }
    if (lost)
        document.file.lose(QT_TRANSLATE_NOOP("WordProc", "lists that do not start with 1"));
}

// Stand for the two kinds of line breaks while Qt reads the text, which would begin a new paragraph
// instead. For the rules about bold and italic text both are spaces, as the end of a line is.
struct BreakMarks {
    QChar spaces, backslash;
};

// Two spaces that the text does not contain; null if it contains all of them.
BreakMarks breakMarksFor(const QString &text)
{
    BreakMarks marks;
    for (const ushort c : {0x2000, 0x2001, 0x2002, 0x2003, 0x2004, 0x2005, 0x2006, 0x2007, 0x2008,
                           0x2009, 0x200a, 0x205f, 0x1680, 0x3000}) {
        if (text.contains(QChar(c)))
            continue;
        if (!marks.spaces.isNull()) {
            marks.backslash = QChar(c);
            return marks;
        }
        marks.spaces = QChar(c);
    }
    return BreakMarks();
}

// How many marks of quotations a line begins with; `rest` is what stands behind them.
int quoteDepth(const QString &line, QString &rest)
{
    int depth = 0, at = 0;
    for (;;) {
        int next = at;
        while (next < line.size() && next - at < 4 && line[next] == QLatin1Char(' '))
            next++;
        if (next - at > 3 || next == line.size() || line[next] != QLatin1Char('>'))
            break;
        depth++;
        at = next + 1;
        if (at < line.size() && line[at] == QLatin1Char(' '))
            at++;
    }
    rest = line.mid(at);
    return depth;
}

QString withBreakMarks(const QString &text, const BreakMarks &marks)
{
    static const QRegularExpression block(QStringLiteral(
        "^\\s*(#{1,6}(\\s|$)|[>|]|=+\\s*$|~{3}|`{3}|<[A-Za-z/!?](?![A-Za-z0-9+.-]*[:@])|"
        "[-+*](\\s|$)|-+\\s*$|[-*_\\s]{3,}$|\\d{1,9}[.)](\\s|$)|$)"));
    static const QRegularExpression belowHeader(QStringLiteral(
        "^[ \\t>]*\\|?[ \\t]*:?-+:?[ \\t]*(\\|[ \\t]*:?-*:?[ \\t]*)*$"));
    const QStringList lines = text.split(QLatin1Char('\n'));
    Fences fences;
    QString out, line = lines.first(), rest, nextRest;
    // Code, headings and tables keep their lines.
    bool table = false, keeps = false, joined = false;
    int depth = quoteDepth(line, rest);

    out.reserve(text.size());
    for (int i = 0; i < lines.size(); i++) {
        if (!joined) { // otherwise this line is a part of the one before
            const bool blank = rest.trimmed().isEmpty();
            table = table && !blank;
            keeps = fences.isCode(line) || blank || rest.startsWith(QLatin1String("    ")) ||
                    rest.startsWith(QLatin1Char('#')) || rest.startsWith(QLatin1Char('|'));
        }
        if (i + 1 == lines.size()) {
            out += line;
            break;
        }
        QString next = lines[i + 1];
        const int nextDepth = quoteDepth(next, nextRest);
        table = table || (line.contains(QLatin1Char('|')) && next.contains(QLatin1Char('-')) &&
                          belowHeader.match(next).hasMatch());
        int slashes = 0;
        while (slashes < line.size() && line[line.size() - 1 - slashes] == QLatin1Char('\\'))
            slashes++;
        const bool backslash = slashes % 2 == 1;
        joined = (backslash || line.endsWith(QLatin1String("  "))) && !keeps && !table &&
                 depth == nextDepth && !block.match(nextRest).hasMatch();
        if (joined) {
            int end = int(line.size()) - backslash, start = 0;
            while (end > 0 && line[end - 1] == QLatin1Char(' '))
                end--;
            while (start < nextRest.size() && nextRest[start].isSpace())
                start++;
            out += QStringView(line).left(end);
            out += backslash ? marks.backslash : marks.spaces;
            next = nextRest.mid(start);
        } else {
            out += line;
            out += QLatin1Char('\n');
        }
        line = next;
        rest = nextRest;
        depth = nextDepth;
    }
    return out;
}

void applyBreakMarks(QTextDocument &document, const BreakMarks &marks)
{
    struct Place {
        int position;
        QString text;
        QTextCharFormat format;
    };
    QList<Place> places;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            const QString text = fragment.text();
            for (int i = 0; i < text.size(); i++) {
                if (text[i] != marks.spaces && text[i] != marks.backslash)
                    continue;
                // Inside of code there are no breaks: the end of the line is a space.
                const QString instead = !isCode(fragment.charFormat())
                                            ? QString(QChar(QChar::LineSeparator))
                                        : text[i] == marks.backslash ? QStringLiteral("\\ ")
                                                                     : QStringLiteral(" ");
                places << Place{fragment.position() + i, instead, fragment.charFormat()};
            }
        }
    }
    // From the end, so that the other places stay where they are.
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    for (auto place = places.crbegin(); place != places.crend(); ++place) {
        cursor.setPosition(place->position);
        cursor.setPosition(place->position + 1, QTextCursor::KeepAnchor);
        cursor.insertText(place->text, place->format);
    }
    cursor.endEditBlock();
}

// Whether quotations and lists stand inside of each other deeper than any text needs.
bool isNestedTooDeeply(const QString &text)
{
    constexpr int most = 100;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        int depth = 0, spaces = 0, i = 0;
        QChar first;
        bool rule = true; // nothing but one kind of mark
        for (; i < line.size(); i++) {
            if (line[i].isSpace()) {
                spaces++;
                continue;
            }
            int digits = 0;
            while (digits < 9 && i + digits < line.size() && line[i + digits].isDigit())
                digits++;
            const QChar mark = i + digits < line.size() ? line[i + digits] : QChar();
            const bool ends = i + digits + 1 >= line.size() || line[i + digits + 1].isSpace();
            const bool item = digits > 0 ? mark == QLatin1Char('.') || mark == QLatin1Char(')')
                                         : mark == QLatin1Char('-') || mark == QLatin1Char('*') ||
                                               mark == QLatin1Char('+');
            if (!(item && ends) && mark != QLatin1Char('>'))
                break;
            if (first.isNull())
                first = mark;
            rule = rule && mark == first && (mark == QLatin1Char('-') || mark == QLatin1Char('*'));
            depth++;
            i += digits;
        }
        // A mark behind many spaces belongs to a list inside of many others.
        if (depth > 0 && !(rule && i == line.size()) && qMax(depth, spaces / 2) > most)
            return true;
    }
    return false;
}

// Qt makes a picture for each piece of its text: several for a text with a "\\", and none without any
// text. So the text is taken out before, and a number between two marks stands in its place. Another
// mark in front of the picture gets the link around it, which Qt does not give to the picture.
const QChar pictureBegin(0xe001), pictureEnd(0xe002), pictureLink(0xe003);

QString withPictureMarks(const QString &text, QStringList &texts)
{
    static const QRegularExpression picture(
        QStringLiteral("(?<!\\\\)!\\[((?:[^\\[\\]\\\\]|\\\\.|\\[(?:[^\\[\\]\\\\]|\\\\.)*+\\])*+)\\](?=\\(|\\[[^\\]])"),
        QRegularExpression::DotMatchesEverythingOption);
    if (text.contains(pictureBegin) || text.contains(pictureEnd) || text.contains(pictureLink))
        return text;
    QString out;
    int done = 0;
    for (auto it = picture.globalMatch(text); it.hasNext();) {
        const auto match = it.next();
        out += QStringView(text).mid(done, match.capturedStart() - done);
        out += QString(pictureLink) + QStringLiteral("![") + pictureBegin +
               QString::number(texts.size()) + pictureEnd;
        texts << match.captured(1);
        done = int(match.capturedEnd(1));
    }
    return out + text.mid(done);
}

void applyPictureMarks(QTextDocument &document, const QStringList &texts)
{
    static const QRegularExpression mark(
        QStringLiteral("%1(\\d+)%2|%3").arg(pictureBegin).arg(pictureEnd).arg(pictureLink));
    static const QRegularExpression special(QStringLiteral("[\\\\&*_`~<>\\[\\]]"));
    struct Place {
        int start, end;
        QString text;
        QTextCharFormat format;
    };
    QList<Place> places;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        QTextCharFormat link;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            QTextCharFormat format = fragment.charFormat();
            const auto match = mark.match(format.stringProperty(QTextFormat::ImageAltText));
            if (format.isImageFormat() && match.hasMatch()) {
                QString text = texts.value(match.captured(1).toInt());
                if (text.contains(special)) {
                    QTextDocument plain;
                    parseMarkdown(QStringLiteral("x ") + text, plain);
                    text = plain.toPlainText().mid(2).remove(QChar(QChar::ObjectReplacementCharacter));
                }
                format.setProperty(QTextFormat::ImageAltText, text.simplified());
                if (link.isAnchor()) {
                    format.setAnchor(true);
                    format.setAnchorHref(link.anchorHref());
                    format.setToolTip(link.toolTip());
                }
                places << Place{fragment.position(), fragment.position() + fragment.length(),
                                QString(), format};
                continue;
            }
            // Where no picture was meant, the text comes back.
            for (auto m = mark.globalMatch(fragment.text()); m.hasNext();) {
                const auto found = m.next();
                places << Place{fragment.position() + int(found.capturedStart()),
                                fragment.position() + int(found.capturedEnd()),
                                found.captured(1).isEmpty() ? QString()
                                                            : texts.value(found.captured(1).toInt()),
                                format};
            }
            link = fragment.text().endsWith(pictureLink) ? format : QTextCharFormat();
        }
    }
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    for (auto place = places.crbegin(); place != places.crend(); ++place) {
        cursor.setPosition(place->start);
        cursor.setPosition(place->end, QTextCursor::KeepAnchor);
        if (place->format.isImageFormat())
            cursor.setCharFormat(place->format);
        else if (place->text.isEmpty())
            cursor.removeSelectedText();
        else
            cursor.insertText(place->text, place->format);
    }
    cursor.endEditBlock();
}

// A "|" in the code of a table is written with a backslash, which Qt shows.
void removeBackslashes(QTextTable *table)
{
    QTextCursor cursor(table->document());
    for (int p = table->lastPosition(); p >= table->firstPosition();) {
        const QTextBlock block = table->document()->findBlock(p);
        const QString text = block.text();
        for (auto i = text.lastIndexOf(QLatin1String("\\|")); i >= 0;
             i = i > 0 ? text.lastIndexOf(QLatin1String("\\|"), i - 1) : -1) {
            cursor.setPosition(block.position() + int(i));
            cursor.setPosition(block.position() + int(i) + 1, QTextCursor::KeepAnchor);
            if (isCode(cursor.charFormat()))
                cursor.removeSelectedText();
        }
        p = block.position() - 1;
    }
}

// The first stands in the items without a text. Qt drops them, or takes the paragraph before for the
// item. The second stands for the tabs that lines of code begin with, which would become spaces.
const QChar emptyMark(0xe004), tabMark(0xe005);

QString withLineMarks(const QString &text)
{
    static const QRegularExpression item(
        QStringLiteral("^([ \\t>]*)([-+*]|\\d{1,9}[.)])([ \\t]+(?=\\S)|[ \\t]*$)"));
    static const QRegularExpression blank(QStringLiteral("^[ \\t>]*$"));
    if (text.contains(emptyMark) || text.contains(tabMark))
        return text;
    QStringList lines = text.split(QLatin1Char('\n'));
    Fences fences;
    int column = -1; // where the text of the last item begins; -1 outside of lists
    bool blankBefore = true, codeBefore = false;
    for (int i = 0; i < lines.size(); i++) {
        QString &line = lines[i];
        const bool isBlank = blank.match(line).hasMatch(), fenced = fences.isCode(line);
        bool blankBehind = false;
        // Code without fences is a line that begins with a tab or four spaces.
        const bool indented = !fenced && !isBlank && column < 0 && (blankBefore || codeBefore) &&
                              (line.startsWith(QLatin1Char('\t')) ||
                               line.startsWith(QLatin1String("    ")));
        const int code = !indented ? fences.indent() : line.startsWith(QLatin1Char('\t')) ? 1 : 4;
        if (code >= 0 && line.left(code).trimmed().isEmpty() &&
            (indented || !line.left(code).contains(QLatin1Char('\t'))))
            for (int at = code; at < line.size() && line[at].isSpace(); at++)
                if (line[at] == QLatin1Char('\t'))
                    line[at] = tabMark;
        codeBefore = indented || (codeBefore && isBlank);
        if (!fenced && !isBlank) {
            const auto match = item.match(line);
            const int at = int(match.capturedLength(1));
            if (match.hasMatch()) {
                // Otherwise it belongs to the paragraph, or makes a heading of it.
                const bool begins = blankBefore ? column >= 0 || at < 4 : at < column;
                const bool empty = match.capturedLength() == line.size();
                if (begins || !empty)
                    column = int(empty ? match.capturedEnd(2) + 1 : match.capturedEnd());
                if (begins && empty) {
                    // The text can stand in the next line. Everything else there must not become a
                    // part of the text that is put here.
                    const QString next = lines.value(i + 1);
                    const auto below = item.match(next);
                    const bool isItem = below.hasMatch();
                    if (isItem || blank.match(next).hasMatch() || !next.left(column).trimmed().isEmpty()) {
                        line = line.left(match.capturedEnd(2)) + QLatin1Char(' ') + emptyMark;
                        blankBehind = !isItem || below.capturedLength(1) >= column;
                    }
                }
                if (blankBehind)
                    line += QLatin1Char('\n');
            } else if (blankBefore && !line.startsWith(QLatin1Char(' ')) &&
                       !line.startsWith(QLatin1Char('\t'))) {
                column = -1;
            }
        }
        blankBefore = isBlank || blankBehind;
    }
    return lines.join(QLatin1Char('\n'));
}

void removeLineMarks(QTextDocument &document)
{
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QString text = block.text();
        for (auto i = text.indexOf(tabMark); i >= 0; i = text.indexOf(tabMark, i + 1)) {
            cursor.setPosition(block.position() + int(i));
            cursor.setPosition(block.position() + int(i) + 1, QTextCursor::KeepAnchor);
            cursor.insertText(QStringLiteral("\t"), cursor.charFormat());
        }
        for (auto i = text.lastIndexOf(emptyMark); i >= 0;
             i = i > 0 ? text.lastIndexOf(emptyMark, i - 1) : -1) {
            // With the space that was put in front of it, or the one that the end of the line has become.
            const bool space = i > 0 ? text[i - 1] == QLatin1Char(' ')
                                     : i + 1 < text.size() && text[i + 1] == QLatin1Char(' ');
            const int start = block.position() + int(i) - (space && i > 0);
            cursor.setPosition(start);
            cursor.setPosition(start + 1 + space, QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
        }
    }
    cursor.endEditBlock();
}

// Behind a list, the first cell of a table gets an empty paragraph from Qt.
void removeEmptyStart(const QTextTable *table)
{
    QTextCursor cursor = table->cellAt(0, 0).firstCursorPosition();
    const QTextBlock block = cursor.block();
    if (block.length() > 1 || block.position() == table->cellAt(0, 0).lastPosition())
        return;
    const QTextBlockFormat format = block.blockFormat();
    QTextCharFormat bold;
    bold.setFontWeight(QFont::Bold);
    cursor.deleteChar();
    cursor.setBlockFormat(format);
    cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    cursor.mergeCharFormat(bold);
}

// Stands in what Qt would take for ordinary text or drop, so that it can be found again: behind the
// "<" of HTML and behind the "]" of a footnote.
const QChar sourceMark(0xe000);

QString withSourceMarks(const QString &text)
{
    static const QRegularExpression tag(
        QStringLiteral("(?<!\\\\)(?<!\\]\\()(?<!\\]: )<(?=/?[A-Za-z][A-Za-z0-9-]*(\\s|/?>)|!--)"));
    static const QRegularExpression note(QStringLiteral("(?<!\\\\)(\\[\\^[^\\]\\s]+\\])"));
    if (text.contains(sourceMark))
        return text;
    return QString(text)
        .replace(tag, QStringLiteral("<") + sourceMark)
        .replace(note, QStringLiteral("\\1") + sourceMark);
}

// Takes the marks away. What they belong to gets a property, so that it is written as it was read.
void applySourceMarks(QTextDocument &document)
{
    struct Place {
        int mark;       // in the document as it is now
        int start, end; // of the text without the marks from this one on
    };
    QList<Place> places;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QString text = block.text();
        if (!text.contains(sourceMark))
            continue;
        const QString clean = QString(text).remove(sourceMark);
        bool comments = true; // whether one can end behind this place
        int before = 0;       // the marks in front of it
        for (auto i = text.indexOf(sourceMark); i >= 0; i = text.indexOf(sourceMark, i + 1)) {
            const int at = int(i) - before; // in the clean text, of the character behind the mark
            Place place = {block.position() + int(i), 0, 0};
            if (at > 0 && clean[at - 1] == QLatin1Char(']')) {
                place.start = int(clean.lastIndexOf(QLatin1Char('['), at - 1));
                place.end = at;
            } else if (at > 0 && clean[at] == QLatin1Char('!')) {
                const int end = comments ? int(clean.indexOf(QLatin1String("-->"), at)) : -1;
                comments = end >= 0;
                place.start = at - 1;
                place.end = end + 3;
            } else if (at > 0) {
                place.start = at - 1;
                place.end = int(clean.indexOf(QLatin1Char('>'), at)) + 1;
            }
            const int offset = block.position() + before;
            place.start += offset;
            place.end += offset;
            places << place;
            before++;
        }
    }
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    for (auto place = places.crbegin(); place != places.crend(); ++place) {
        cursor.setPosition(place->mark);
        cursor.setPosition(place->mark + 1, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        if (place->end <= place->start)
            continue;
        cursor.setPosition(place->start);
        cursor.setPosition(place->start + 1, QTextCursor::KeepAnchor);
        // All of it looks like the first character: an address inside of HTML is no link.
        QTextCharFormat format = cursor.charFormat();
        if (isCode(format))
            continue;
        format.setProperty(sourceProperty, true);
        cursor.setPosition(place->start);
        cursor.setPosition(place->end, QTextCursor::KeepAnchor);
        cursor.setCharFormat(format);
    }
    cursor.endEditBlock();
}

// Says what Qt does not tell at all.
void noteLosses(const QString &text, Document &document)
{
    static const QRegularExpression name(QStringLiteral("\\[([^\\[\\]\\n]+)\\]"));
    static const QRegularExpression target(QStringLiteral("^ {0,3}\\[([^\\[\\]\\n^][^\\[\\]\\n]*)\\]:"),
                                           QRegularExpression::MultilineOption);
    static const QRegularExpression lines(QStringLiteral("(?<!\\\\)<(pre|script|style|textarea)\\b"),
                                          QRegularExpression::CaseInsensitiveOption);
    if (text.contains(target)) {
        QHash<QString, int> used;
        for (auto it = name.globalMatch(text); it.hasNext();)
            used[it.next().captured(1).simplified().toCaseFolded()]++;
        for (auto it = target.globalMatch(text); it.hasNext();)
            if (used.value(it.next().captured(1).simplified().toCaseFolded()) < 2)
                document.file.lose(QT_TRANSLATE_NOOP("WordProc", "addresses that no link uses"));
    }
    if (!text.contains(lines))
        return;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it)
            if (!isCode(it.fragment().charFormat()) && it.fragment().text().contains(lines))
                document.file.lose(QT_TRANSLATE_NOOP("WordProc", "lines of HTML code"));
}

} // namespace

QString readMarkdown(const QString &text, Document &document)
{
    if (isNestedTooDeeply(text))
        return i18n("its parts are nested too deeply");
    qint64 listSteps = 0;
    const QList<NumberedItem> items = numberedItems(text, listSteps);
    if (listSteps > maxListSteps)
        return i18n("it is too large");
    document.setUndoRedoEnabled(false);
    // HTML inside of the text is shown as it is written. It never becomes a part of the document.
    QStringList pictures;
    const QString marked = withSourceMarks(withPictureMarks(withLineMarks(text), pictures));
    const BreakMarks marks = breakMarksFor(text);
    const bool breaks = !marks.backslash.isNull();
    parseMarkdown(breaks ? withBreakMarks(marked, marks) : marked, document);
    if (!pictures.isEmpty())
        applyPictureMarks(document, pictures);
    removeLineMarks(document);
    if (breaks)
        applyBreakMarks(document, marks);
    if (marked != text)
        applySourceMarks(document);
    noteLosses(text, document);
    applyListNumbers(items, document);
    normalise(document);
    removeBlocksBehindTables(document);
    adoptPictures(document, true);
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
        if (block.blockFormat().headingLevel() > 0 && !block.textList())
            applyHeadingStyle(block);
    for (QTextFrame *frame : document.rootFrame()->childFrames()) {
        if (auto *table = qobject_cast<QTextTable *>(frame)) {
            QTextTableFormat format = table->format();
            format.setHeaderRowCount(1); // Markdown has no tables without one
            format.setBorder(1);
            format.setBorderBrush(QColor(0x80, 0x80, 0x80));
            format.setBorderCollapse(true);
            format.setCellSpacing(0);
            format.setCellPadding(4);
            table->setFormat(format);
            removeBackslashes(table);
            removeEmptyStart(table);
        }
    }
    cursor.endEditBlock();
    return QString();
}

} // namespace wordproc
