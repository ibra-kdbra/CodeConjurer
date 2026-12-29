// Markdown (CommonMark with tables, struck text and task lists).
#pragma once

#include "document.h"

class QTextTable;

namespace wordproc {

// With line feeds; the caller chooses line ends and encoding.
QString writeMarkdown(const Document &document);
QString readMarkdown(const QString &text, Document &document);

// How a column of a table is aligned in Markdown, which knows only whole columns: left unless all
// cells below the header are centred or all are at the right.
Qt::Alignment markdownAlignment(const QTextTable *table, int column);

} // namespace wordproc
