#include "search.h"

#include "encoding.h"
#include "i18n.h"

#include <QTextBlock>

namespace wordproc {

namespace {

bool isWordCharacter(uint c)
{
    return QChar::isLetterOrNumber(c) || QChar::isMark(c) || c == '_';
}

uint codePointBefore(const QString &text, int at)
{
    if (at <= 0)
        return 0;
    if (at > 1 && text[at - 1].isLowSurrogate() && text[at - 2].isHighSurrogate())
        return QChar::surrogateToUcs4(text[at - 2], text[at - 1]);
    return text[at - 1].unicode();
}

uint codePointAt(const QString &text, int at)
{
    if (at >= text.size())
        return 0;
    if (at + 1 < text.size() && text[at].isHighSurrogate() && text[at + 1].isLowSurrogate())
        return QChar::surrogateToUcs4(text[at], text[at + 1]);
    return text[at].unicode();
}

// The same length, so that every place stays where it is.
QString withoutHalves(QString text)
{
    for (int i = 0; i < text.size(); i++) {
        if (codePointAt(text, i) > 0xffff)
            i++;
        else if (text.at(i).isSurrogate())
            text[i] = QChar(QChar::ReplacementCharacter);
    }
    return text;
}

bool isWholeWord(const QString &text, int start, int end)
{
    return !(isWordCharacter(codePointBefore(text, start)) &&
             isWordCharacter(codePointAt(text, start))) &&
           !(isWordCharacter(codePointBefore(text, end)) && isWordCharacter(codePointAt(text, end)));
}

} // namespace

Searcher::Searcher(const Query &query)
    : m_wholeWords(query.wholeWords), m_isExpression(query.regularExpression)
{
    QRegularExpression::PatternOptions options = QRegularExpression::UseUnicodePropertiesOption;
    if (!query.caseSensitive)
        options |= QRegularExpression::CaseInsensitiveOption;
    QString pattern = query.text;
    if (!query.regularExpression) {
        pattern = QRegularExpression::escape(query.text);
        // A space that keeps two words in one line looks like every other space.
        pattern.replace(QLatin1String("\\ "), QStringLiteral("[ \\x{a0}\\x{202f}]"));
    }
    m_expression.setPattern(pattern);
    m_expression.setPatternOptions(options);
    if (query.text.isEmpty())
        m_error = i18n("There is nothing to search for.");
    else if (!m_expression.isValid())
        m_error = i18n("The expression is wrong at character %1: %2")
                      .arg(m_expression.patternErrorOffset() + 1)
                      .arg(m_expression.errorString());
}

QList<Match> Searcher::inText(QString text, int from, bool onlyFirst) const
{
    QList<Match> matches;
    int at = from;

    // The expression would go through the complete rest of the text for each match, to look for halves
    // of characters. Once is enough.
    if (!text.isValidUtf16())
        text = withoutHalves(text);
    while (at <= text.size()) {
        const QRegularExpressionMatch found =
            m_expression.match(text, at, QRegularExpression::NormalMatch,
                               QRegularExpression::DontCheckSubjectStringMatchOption);
        if (!found.isValid()) // it gives up after very many steps
            m_error = i18n("The expression needs too many steps.");
        if (!found.hasMatch())
            break;
        const int start = int(found.capturedStart()), end = int(found.capturedEnd());
        if (start == end || (m_wholeWords && !isWholeWord(text, start, end))) {
            // Not between the halves of a character outside of the basic plane.
            at = start + 1;
            if (at < text.size() && text.at(at).isLowSurrogate() && text.at(at - 1).isHighSurrogate())
                at++;
            continue;
        }
        matches << Match{start, end, found.capturedTexts()};
        if (onlyFirst)
            break;
        at = end;
    }
    return matches;
}

std::optional<Match> Searcher::next(const QTextDocument &document, int from) const
{
    if (!m_error.isEmpty())
        return std::nullopt;
    for (QTextBlock block = document.findBlock(from); block.isValid(); block = block.next()) {
        const QList<Match> found =
            inText(block.text(), qMax(0, from - block.position()), true);
        if (!found.isEmpty()) {
            Match match = found.first();
            match.start += block.position();
            match.end += block.position();
            return match;
        }
    }
    return std::nullopt;
}

std::optional<Match> Searcher::previous(const QTextDocument &document, int before) const
{
    if (!m_error.isEmpty())
        return std::nullopt;
    for (QTextBlock block = document.findBlock(before); block.isValid(); block = block.previous()) {
        const QList<Match> found = inText(block.text(), 0, false);
        for (auto it = found.crbegin(); it != found.crend(); ++it) {
            if (it->end + block.position() > before)
                continue;
            Match match = *it;
            match.start += block.position();
            match.end += block.position();
            return match;
        }
    }
    return std::nullopt;
}

QList<Match> Searcher::all(const QTextDocument &document, Range part) const
{
    const int start = part.start, end = part.end < 0 ? document.characterCount() : part.end;
    QList<Match> matches;
    if (!m_error.isEmpty())
        return matches;
    for (QTextBlock block = document.findBlock(start); block.isValid() && block.position() < end;
         block = block.next()) {
        for (Match match : inText(block.text(), qMax(0, start - block.position()), false)) {
            match.start += block.position();
            match.end += block.position();
            if (match.end <= end)
                matches << match;
        }
        if (!m_error.isEmpty())
            return {};
    }
    return matches;
}

QString Searcher::replacement(const Match &match, const QString &text) const
{
    if (!m_isExpression)
        return text;
    QString out;
    for (int i = 0; i < text.size(); i++) {
        if (text[i] != QLatin1Char('\\') || i + 1 == text.size()) {
            out += text[i];
            continue;
        }
        const QChar c = text[++i];
        if (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
            out += match.captured.value(c.digitValue());
        else if (c == QLatin1Char('n'))
            out += QLatin1Char('\n');
        else if (c == QLatin1Char('t'))
            out += QLatin1Char('\t');
        else
            out += c;
    }
    return out;
}

void replaceMatch(QTextCursor &cursor, const Searcher &searcher, const Match &match,
                  const QString &text)
{
    cursor.beginEditBlock();
    // The format of the first character: the one behind this position.
    cursor.setPosition(match.start + 1);
    const QTextCharFormat format = cursor.charFormat();
    cursor.setPosition(match.start);
    cursor.setPosition(match.end, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    if (!format.isImageFormat())
        cursor.insertText(withoutControls(searcher.replacement(match, text)), format);
    else
        cursor.insertText(withoutControls(searcher.replacement(match, text)));
    cursor.endEditBlock();
}

int replaceAll(QTextDocument &document, const Searcher &searcher, const QString &text,
               const QList<Range> &parts)
{
    QList<Match> matches;
    for (const Range &part : parts)
        matches += searcher.all(document, part);
    if (matches.isEmpty() || !searcher.error().isEmpty())
        return 0;
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    // From the end, so that the other matches stay where they are.
    for (auto it = matches.crbegin(); it != matches.crend(); ++it)
        replaceMatch(cursor, searcher, *it, text);
    cursor.endEditBlock();
    return int(matches.size());
}

int countWords(const QString &text)
{
    int words = 0;
    bool inside = false;
    for (int i = 0; i < text.size(); i++) {
        const uint c = codePointAt(text, i);
        const bool number = i > 0 && i + 1 < text.size() && text[i - 1].isDigit() &&
                            text[i + 1].isDigit() && (c == '.' || c == ',');
        const bool word = isWordCharacter(c) || number ||
                          (inside && (c == '\'' || c == 0x2019 || c == '-'));
        words += word && !inside;
        inside = word;
        if (c > 0xffff)
            i++;
    }
    return words;
}

} // namespace wordproc
