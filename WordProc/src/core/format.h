// The file formats: names, extensions, and what a file is by its content.
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace wordproc {

enum class Format { Odt, Html, Markdown, Text, Pdf };

// All formats that a document can be written in; PDF is the only one that cannot be read.
QList<Format> allFormats();
bool isReadable(Format format);

// The short name on the command line, which is also the usual extension.
QString formatKey(Format format);
std::optional<Format> formatFromKey(const QString &key);

// Name for the user, translated.
QString formatName(Format format);
// Lower case, without the dot; the first one is the usual one.
QStringList formatExtensions(Format format);
// Filter for a file dialog, for example "Web page (*.html *.htm)".
QString formatFilter(Format format);

// The format that the extension of a file name stands for.
std::optional<Format> formatFromFileName(const QString &path);
// Adds the usual extension unless the name has one that belongs to the format.
QString withExtension(const QString &path, Format format);
// The name for a copy in another format: a known extension is replaced.
QString exportName(const QString &path, Format format);

struct Content {
    enum Kind {
        Known,    // `format` tells how to read it
        PlainText, // text whose extension says nothing: may be opened as text
        Refused   // `description` says what it is
    } kind = Refused;
    Format format = Format::Text;
    QString description;
};

// Looks at the content first and at the name only where the content leaves it open.
Content examineContent(const QByteArray &data, const QString &path);

} // namespace wordproc
