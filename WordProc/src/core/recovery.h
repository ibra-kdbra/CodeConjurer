// Copies of changed documents, for the case that the program or the computer stops.
#pragma once

#include "document.h"

#include <QDateTime>
#include <QLockFile>

#include <memory>

namespace wordproc {

struct RecoveredDocument {
    QString copy;      // the file with the copy
    QString path;      // where the document came from; empty if it was never saved
    Format format = Format::Odt;
    QString name;      // for the user
    QDateTime time;
};

// Each running program has a directory of its own, which only the user can read. A lock tells
// whether the program that made it still runs.
class Recovery
{
public:
    // `directory` holds the directories of all running programs.
    explicit Recovery(const QString &directory);
    ~Recovery();
    static QString usualDirectory();

    // Writes or replaces the copy of a document. `id` is any number that stays the same for it. It is
    // an OpenDocument file, or Markdown if the document is that and would not lose anything.
    // Returns the reason of an error, or nothing.
    QString keep(int id, const Document &document, const QString &name);
    void forget(int id);

    // What programs that have ended without closing their documents have left behind.
    QList<RecoveredDocument> findLeftovers();
    // Reads a copy. The document counts as changed and has the name that it had.
    std::unique_ptr<Document> open(const RecoveredDocument &leftover, QString *error);
    // Deletes a copy after the user has decided about it.
    void discard(const RecoveredDocument &leftover);

private:
    QString m_base, m_own;
    std::unique_ptr<QLockFile> m_lock;
    // Directories of programs that have ended, so that no other one offers the same copies.
    QHash<QString, std::shared_ptr<QLockFile>> m_taken;
};

} // namespace wordproc
