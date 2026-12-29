// OpenDocument text files (.odt).
#pragma once

#include "document.h"

namespace wordproc {

QByteArray writeOdt(const Document &document);

// Fills an empty document. Returns an empty text, or the reason why the file cannot be read.
// Parts that are not understood are named in document.file.lostParts.
QString readOdt(const QByteArray &data, Document &document);

// How the names of the styles for program code begin that the user sees: "Code cpp".
inline QString codeStyle()
{
    return QStringLiteral("Code ");
}

} // namespace wordproc
