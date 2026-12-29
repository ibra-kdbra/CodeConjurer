// Pictures from files that may be damaged or hostile.
#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>

namespace wordproc {

// An empty picture if the data is not a picture or if it would need too much memory (more than
// 50 million pixels). `type` gets the usual extension, for example "png".
QImage decodePicture(const QByteArray &data, QString *type = nullptr);

QString pictureMimeType(const QString &type);

} // namespace wordproc
