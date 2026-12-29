// Just enough of the ZIP format for OpenDocument files.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

namespace wordproc {

class ZipReader
{
public:
    // Keeps a reference to `data`. Never reads outside of it, whatever it contains.
    explicit ZipReader(const QByteArray &data);

    bool isValid() const { return m_valid; }
    bool contains(const QString &name) const { return m_entries.contains(name); }
    QStringList names() const { return m_entries.keys(); }
    // The content of an entry; empty if it is damaged, missing or longer than `limit` bytes.
    // `ok` tells the difference from an entry that is empty.
    QByteArray read(const QString &name, qint64 limit, bool *ok = nullptr) const;

private:
    struct Entry {
        quint16 method;
        quint32 crc, packed, size, offset;
    };
    quint32 number(qint64 at, int bytes) const;

    QByteArray m_data;
    QHash<QString, Entry> m_entries;
    bool m_valid = false;
};

class ZipWriter
{
public:
    // `compress` is false for the entry "mimetype", which must be readable without unpacking.
    void add(const QString &name, const QByteArray &content, bool compress = true);
    QByteArray finish();

private:
    QByteArray m_data, m_directory;
    int m_count = 0;
};

} // namespace wordproc
