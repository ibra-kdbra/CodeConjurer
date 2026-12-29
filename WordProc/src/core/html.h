// Web pages.
#pragma once

#include "document.h"

namespace wordproc {

// A complete page in UTF-8, with its pictures inside.
QByteArray writeHtml(const Document &document);

// Fills an empty document. Returns an empty text, or the reason why it cannot be read.
QString readHtml(const QString &html, Document &document);

// What Qt makes of HTML and Markdown, in the form that the rest of the program expects: real sizes
// in points, one colour for links, no colours that come from the screen.
void normalise(QTextDocument &document);

// Reads the pictures that the text names from the directory of the file. Those that cannot be found
// or that are only on the network are removed, or stay in the text as names.
void adoptPictures(Document &document, bool keepNames);

// Qt makes an empty paragraph behind each table, also if text follows.
void removeBlocksBehindTables(QTextDocument &document);

// Tables, lists and sections inside of each other, and elements of every kind.
constexpr int maxHtmlDepth = 60, maxHtmlElements = 5000;
constexpr qint64 maxHtmlSteps = 1000 * 1000 * 1000;
constexpr int maxHtmlTags = 2 * 1000 * 1000;

} // namespace wordproc
