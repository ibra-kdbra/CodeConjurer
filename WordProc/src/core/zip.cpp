#include "zip.h"

#include <zlib.h>

namespace wordproc {

namespace {

// 1 January 1980, 00:00: the same document gives the same file.
constexpr quint32 fixedTime = 0x00210000;
constexpr int maxEntries = 20000;

void put(QByteArray &out, quint32 value, int bytes)
{
    for (int i = 0; i < bytes; i++)
        out.append(char(value >> (8 * i) & 0xff));
}

quint32 checksum(const QByteArray &data)
{
    return quint32(crc32(crc32(0, nullptr, 0), reinterpret_cast<const Bytef *>(data.constData()),
                         uInt(data.size())));
}

} // namespace

quint32 ZipReader::number(qint64 at, int bytes) const
{
    quint32 value = 0;

    if (at < 0 || at + bytes > m_data.size())
        return 0;
    for (int i = 0; i < bytes; i++)
        value |= quint32(uchar(m_data[int(at) + i])) << (8 * i);
    return value;
}

ZipReader::ZipReader(const QByteArray &data) : m_data(data)
{
    // The directory is found from the end of the file; a remark of up to 65535 bytes may follow.
    const qint64 size = data.size();
    qint64 end = -1;

    for (qint64 at = size - 22; at >= 0 && at >= size - 22 - 65535; at--)
        if (number(at, 4) == 0x06054b50) {
            end = at;
            break;
        }
    if (end < 0)
        return;
    const quint32 count = number(end + 10, 2);
    qint64 at = number(end + 16, 4);
    if (count > maxEntries)
        return;
    for (quint32 i = 0; i < count; i++) {
        if (at + 46 > size || number(at, 4) != 0x02014b50)
            return;
        const quint32 flags = number(at + 8, 2), nameLength = number(at + 28, 2);
        const Entry entry = {quint16(number(at + 10, 2)), number(at + 16, 4), number(at + 20, 4),
                             number(at + 24, 4), number(at + 42, 4)};
        if (at + 46 + nameLength > size)
            return;
        // An entry that is encrypted cannot be read; it counts as damaged.
        const QString name = QString::fromUtf8(data.mid(int(at) + 46, int(nameLength)));
        if (!(flags & 1) && !m_entries.contains(name))
            m_entries.insert(name, entry);
        at += 46 + nameLength + number(at + 30, 2) + number(at + 32, 2);
    }
    m_valid = true;
}

QByteArray ZipReader::read(const QString &name, qint64 limit, bool *ok) const
{
    if (ok)
        *ok = false;
    const auto found = m_entries.constFind(name);
    if (found == m_entries.constEnd() || number(found->offset, 4) != 0x04034b50)
        return QByteArray();
    const qint64 start =
        qint64(found->offset) + 30 + number(qint64(found->offset) + 26, 2) +
        number(qint64(found->offset) + 28, 2);
    if (start + found->packed > m_data.size() || found->size > limit)
        return QByteArray();

    QByteArray result;
    if (found->method == 0) {
        result = m_data.mid(int(start), int(found->packed));
    } else if (found->method == 8) {
        // The directory may lie about the size: never unpack more than it says.
        z_stream stream = {};
        result.resize(int(found->size));
        stream.next_in =
            reinterpret_cast<Bytef *>(const_cast<char *>(m_data.constData())) + start;
        stream.avail_in = found->packed;
        stream.next_out = reinterpret_cast<Bytef *>(result.data());
        stream.avail_out = uInt(result.size());
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
            return QByteArray();
        const int status = inflate(&stream, Z_FINISH);
        inflateEnd(&stream);
        // With an empty entry zlib has no room to write to and reports that instead of the end.
        if ((status != Z_STREAM_END && found->size) || stream.total_out != found->size)
            return QByteArray();
    } else {
        return QByteArray();
    }
    if (checksum(result) != found->crc)
        return QByteArray();
    if (ok)
        *ok = true;
    return result;
}

void ZipWriter::add(const QString &name, const QByteArray &content, bool compress)
{
    const QByteArray utf8 = name.toUtf8();
    const quint32 offset = quint32(m_data.size()), crc = checksum(content);
    QByteArray packed = content, common;

    if (compress && !content.isEmpty()) {
        z_stream stream = {};
        QByteArray buffer;
        if (deflateInit2(&stream, 6, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK) {
            buffer.resize(int(deflateBound(&stream, uLong(content.size()))));
            stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(content.constData()));
            stream.avail_in = uInt(content.size());
            stream.next_out = reinterpret_cast<Bytef *>(buffer.data());
            stream.avail_out = uInt(buffer.size());
            const int status = deflate(&stream, Z_FINISH);
            buffer.resize(int(stream.total_out));
            deflateEnd(&stream);
            if (status == Z_STREAM_END && buffer.size() < content.size())
                packed = buffer;
        }
    }
    put(common, 20, 2);     // version needed
    put(common, 0x0800, 2); // names are UTF-8
    put(common, packed.size() < content.size() ? 8 : 0, 2);
    put(common, fixedTime, 4);
    put(common, crc, 4);
    put(common, quint32(packed.size()), 4);
    put(common, quint32(content.size()), 4);
    put(common, quint32(utf8.size()), 2);
    put(common, 0, 2); // no extra field

    put(m_data, 0x04034b50, 4);
    m_data += common + utf8 + packed;

    put(m_directory, 0x02014b50, 4);
    put(m_directory, 20, 2);
    m_directory += common;
    put(m_directory, 0, 2); // remark
    put(m_directory, 0, 2); // disk
    put(m_directory, 0, 2); // attributes
    put(m_directory, 0, 4);
    put(m_directory, offset, 4);
    m_directory += utf8;
    m_count++;
}

QByteArray ZipWriter::finish()
{
    const quint32 start = quint32(m_data.size());

    m_data += m_directory;
    put(m_data, 0x06054b50, 4);
    put(m_data, 0, 4);
    put(m_data, quint32(m_count), 2);
    put(m_data, quint32(m_count), 2);
    put(m_data, quint32(m_directory.size()), 4);
    put(m_data, start, 4);
    put(m_data, 0, 2);
    return m_data;
}

} // namespace wordproc
