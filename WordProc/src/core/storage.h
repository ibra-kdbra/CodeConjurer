// Reading and writing files: which format, what gets lost, and never a damaged file.
#pragma once

#include "document.h"

#include <functional>
#include <memory>

namespace wordproc {

// --- Reading ---

struct Loaded {
    std::unique_ptr<Document> document; // empty after an error
    QString error;                      // the reason, without the name of the file
    QStringList notes;                  // for the user, for example that an encoding is unknown
    bool isUnknownText = false;         // text with an unknown extension: ask before it is opened
};

// The largest file that is opened.
constexpr qint64 maxFileSize = 200 * 1000 * 1000;

// Pictures that the text names are looked for in `directory`, usually that of the file.
Loaded loadFile(const QString &path, const QString &directory = QString());
Loaded loadData(const QByteArray &data, const QString &path);

// --- Writing ---

// What of this document the format cannot keep, in words for the user; empty if it keeps all.
QStringList lossesIn(const Document &document, Format format);

// The content of a file in this format. PDF is made by pages.h.
QByteArray serialise(const Document &document, Format format);

// Replaces the file in one step: after an error the old one is untouched. Rights and symbolic links
// are kept. Returns the reason of an error, or nothing.
QString writeFile(const QString &path, const QByteArray &data);

// Writes in document.file.format to document.file.path and marks the document as unchanged.
QString saveDocument(Document &document);
// Writes a copy; the document keeps its name and its state.
QString exportDocument(const Document &document, const QString &path, Format format);

// A value for the content of a file; empty if there is no such file. Tells whether another program
// has changed it.
QByteArray fingerprint(const QByteArray &data);
QByteArray fileFingerprint(const QString &path);
bool wasChangedByOthers(const Document &document);

// The same text for every spelling of a path and for symbolic links.
QString pathIdentity(const QString &path);

// For the tests: called before each step of writing ("open", "write", "flush", "replace"); if it
// returns true, the step fails as if the disk were full.
extern std::function<bool(const char *step)> failWriting;

} // namespace wordproc
