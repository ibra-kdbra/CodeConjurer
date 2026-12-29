// Finding and replacing text.
#pragma once

#include "editing.h"

#include <QRegularExpression>
#include <QString>
#include <QTextCursor>
#include <QTextDocument>

#include <optional>

namespace wordproc {

struct Query {
    QString text;
    bool caseSensitive = false;
    bool wholeWords = false;
    bool regularExpression = false;

    bool operator==(const Query &o) const
    {
        return text == o.text && caseSensitive == o.caseSensitive && wholeWords == o.wholeWords &&
               regularExpression == o.regularExpression;
    }
};

struct Match {
    int start = 0, end = 0;
    QStringList captured; // for \1 in the replacement
};

// Matches lie inside of one paragraph, are never empty and do not overlap.
class Searcher
{
public:
    explicit Searcher(const Query &query);

    // The reason why the expression cannot be used; empty if it can. Some show it only when they are
    // used, so ask again if nothing was found.
    QString error() const { return m_error; }

    // The first match that starts at this position or later, and the last one that ends there or
    // before.
    std::optional<Match> next(const QTextDocument &document, int from) const;
    std::optional<Match> previous(const QTextDocument &document, int before) const;
    // All matches in a part of the document; an `end` of -1 is the end of the document.
    QList<Match> all(const QTextDocument &document, Range part = {0, -1}) const;

    // The text that replaces a match. Only an expression knows \1 to \9, \0, \n, \t and \\.
    QString replacement(const Match &match, const QString &text) const;

private:
    QList<Match> inText(QString text, int from, bool onlyFirst) const;

    QRegularExpression m_expression;
    bool m_wholeWords, m_isExpression;
    mutable QString m_error;
};

// Both keep the format of the text that is replaced. Replacing all is one step to undo and returns
// the number of replacements.
void replaceMatch(QTextCursor &cursor, const Searcher &searcher, const Match &match,
                  const QString &text);
int replaceAll(QTextDocument &document, const Searcher &searcher, const QString &text,
               const QList<Range> &parts = {{0, -1}});

// Words as a reader counts them: rows of letters and digits.
int countWords(const QString &text);

} // namespace wordproc
