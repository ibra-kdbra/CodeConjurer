// From bytes to characters, for files that do not say clearly how they are encoded.
#pragma once

#include <QByteArray>
#include <QString>

namespace wordproc {

struct DecodedText {
    QString text;
    QString encoding;        // for example "UTF-8"
    bool byteOrderMark = false;
    QString unknownEncoding; // the file names an encoding that is not known here
    bool damaged = false;    // some bytes mean nothing in this encoding
};

// Byte order mark, then UTF-8 if it is valid or has only some damage, otherwise Windows-1252.
DecodedText decodeText(const QByteArray &data);
// Byte order mark, then what the file declares, then as above.
DecodedText decodeHtml(const QByteArray &data);

enum class LineEnd { Lf, CrLf, Cr };
QString lineEndText(LineEnd end);
// Turns all line ends into LF and returns the one that was used most.
LineEnd unifyLineEnds(QString &text);

// Without the characters that neither XML nor HTML can contain. This also takes away those that
// QTextDocument uses for the borders of tables.
QString withoutControls(const QString &text);

} // namespace wordproc
