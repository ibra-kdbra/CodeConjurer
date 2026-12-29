#include "picture.h"

#include <QBuffer>
#include <QImageReader>

namespace wordproc {

QImage decodePicture(const QByteArray &data, QString *type)
{
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QSize size = reader.size();
    QString format = QString::fromLatin1(reader.format()).toLower();

    if (size.isEmpty() || qint64(size.width()) * size.height() > 50 * 1000 * 1000)
        return QImage();
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    if (format == QLatin1String("jpeg"))
        format = QStringLiteral("jpg");
    if (type)
        *type = format;
    return image;
}

QString pictureMimeType(const QString &type)
{
    return type == QLatin1String("jpg")   ? QStringLiteral("image/jpeg")
           : type == QLatin1String("svg") ? QStringLiteral("image/svg+xml")
                                          : QStringLiteral("image/") + type;
}

} // namespace wordproc
