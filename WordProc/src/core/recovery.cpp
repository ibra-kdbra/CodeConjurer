#include "recovery.h"

#include "i18n.h"
#include "odt.h"
#include "storage.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUuid>

#include <utility>

namespace wordproc {

namespace {

const auto privateRights = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;

const QStringList copies = {QStringLiteral("*.odt"), QStringLiteral("*.md")};

QString lockName(const QString &directory)
{
    return directory + QStringLiteral("/lock");
}

// Whether a lock says nothing about its owner, because the computer stopped while it was written.
bool isDamagedLock(const QLockFile &lock, const QString &file)
{
    qint64 process = 0;
    QString host, program;
    const QFileInfo info(file);
    return info.isFile() && !lock.getLockInfo(&process, &host, &program) &&
           qAbs(info.lastModified().secsTo(QDateTime::currentDateTime())) > 10;
}

// With the unfinished files of a program that was stopped while it was writing.
void removeDirectory(const QString &path)
{
    QDir directory(path);
    for (const QString &file :
         directory.entryList({QStringLiteral("*.odt.*"), QStringLiteral("*.md.*"),
                              QStringLiteral("*.json.*")}, QDir::Files))
        directory.remove(file);
    QDir().rmdir(path);
}

// Markdown knows things that OpenDocument does not, for example names of pictures. The copy is read
// again, because nothing may be missing in it.
bool isKeptByMarkdown(const Document &document, const QByteArray &data)
{
    if (!lossesIn(document, Format::Markdown).isEmpty())
        return false;
    const Loaded again = loadData(data, QStringLiteral("copy.md"));
    const auto letters = [](const QTextDocument &d) {
        QString text;
        for (const QChar c : plainText(d))
            if (!c.isSpace())
                text += c;
        return text;
    };
    return again.document && letters(*again.document) == letters(document);
}

} // namespace

QString Recovery::usualDirectory()
{
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return data.isEmpty() ? QString() : data + QStringLiteral("/WordProc/recovery");
}

Recovery::Recovery(const QString &directory) : m_base(directory) {}

Recovery::~Recovery()
{
    m_lock.reset();
    m_taken.clear();
    // Only succeeds if nothing is left in it.
    if (!m_own.isEmpty())
        QDir().rmdir(m_own);
}

QString Recovery::keep(int id, const Document &document, const QString &name)
{
    if (m_base.isEmpty())
        return i18n("there is no directory for it");
    if (m_own.isEmpty()) {
        const QString own =
            m_base + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!QDir().mkpath(own))
            return i18n("the directory %1 cannot be made").arg(own);
        QFile::setPermissions(m_base, privateRights);
        QFile::setPermissions(own, privateRights);
        m_lock.reset(new QLockFile(lockName(own)));
        m_lock->setStaleLockTime(0); // however long the program runs, the lock is valid
        if (!m_lock->tryLock(0)) {
            m_lock.reset();
            removeDirectory(own); // the next attempt makes another one
            return i18n("the directory %1 cannot be used").arg(own);
        }
        m_own = own;
    }
    const QString base = m_own + QLatin1Char('/') + QString::number(id);
    QJsonObject about;
    about.insert(QStringLiteral("path"), document.file.path);
    about.insert(QStringLiteral("format"), formatKey(document.file.format));
    about.insert(QStringLiteral("name"), name);
    about.insert(QStringLiteral("lineEnd"), int(document.file.lineEnd));
    about.insert(QStringLiteral("byteOrderMark"), document.file.byteOrderMark);
    about.insert(QStringLiteral("fingerprint"),
                 QString::fromLatin1(document.file.fingerprint.toHex()));
    about.insert(QStringLiteral("frontMatter"), document.file.frontMatter);
    about.insert(QStringLiteral("lostParts"),
                 QJsonArray::fromStringList(document.file.lostParts));
    // The text first: a description without a text would be useless.
    QString extension = QStringLiteral(".odt"), other = QStringLiteral(".md");
    QByteArray data;
    if (document.file.format == Format::Markdown)
        data = serialise(document, Format::Markdown);
    if (document.file.format == Format::Markdown && isKeptByMarkdown(document, data))
        std::swap(extension, other);
    else
        data = writeOdt(document);
    const QString error = writeFile(base + extension, data);
    if (!error.isEmpty())
        return error;
    QFile::remove(base + other);
    return writeFile(base + QStringLiteral(".json"), QJsonDocument(about).toJson());
}

void Recovery::forget(int id)
{
    if (m_own.isEmpty())
        return;
    const QString base = m_own + QLatin1Char('/') + QString::number(id);
    for (const char *extension : {".json", ".odt", ".md"})
        QFile::remove(base + QLatin1String(extension));
}

QList<RecoveredDocument> Recovery::findLeftovers()
{
    QList<RecoveredDocument> found;
    if (m_base.isEmpty())
        return found;
    const QFileInfoList directories =
        QDir(m_base).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const QFileInfo &directory : directories) {
        const QString path = directory.absoluteFilePath();
        if (path == m_own)
            continue;
        // The lock is only free if the program that held it is gone.
        auto lock = std::make_shared<QLockFile>(lockName(path));
        lock->setStaleLockTime(0);
        if (!lock->tryLock(0) && !(isDamagedLock(*lock, lockName(path)) &&
                                   QFile::remove(lockName(path)) && lock->tryLock(0)))
            continue;
        bool any = false;
        for (const QFileInfo &file :
             QDir(path).entryInfoList(copies, QDir::Files, QDir::Name)) {
            RecoveredDocument r;
            r.copy = file.absoluteFilePath();
            r.time = file.lastModified();
            QFile description(path + QLatin1Char('/') + file.completeBaseName() +
                              QStringLiteral(".json"));
            QJsonObject about;
            if (description.open(QIODevice::ReadOnly))
                about = QJsonDocument::fromJson(description.readAll()).object();
            r.path = about.value(QStringLiteral("path")).toString();
            r.name = about.value(QStringLiteral("name")).toString(file.completeBaseName());
            r.format = formatFromKey(about.value(QStringLiteral("format")).toString())
                           .value_or(Format::Odt);
            found << r;
            any = true;
        }
        if (any) {
            m_taken.insert(path, lock);
        } else {
            lock->unlock();
            removeDirectory(path);
        }
    }
    return found;
}

std::unique_ptr<Document> Recovery::open(const RecoveredDocument &leftover, QString *error)
{
    Loaded loaded = loadFile(leftover.copy, leftover.path.isEmpty()
                                                ? QString()
                                                : QFileInfo(leftover.path).absolutePath());
    if (!loaded.document) {
        *error = loaded.error;
        return nullptr;
    }
    QFile description(QFileInfo(leftover.copy).absolutePath() + QLatin1Char('/') +
                      QFileInfo(leftover.copy).completeBaseName() + QStringLiteral(".json"));
    QJsonObject about;
    if (description.open(QIODevice::ReadOnly))
        about = QJsonDocument::fromJson(description.readAll()).object();
    FileInfo &file = loaded.document->file;
    file.path = leftover.path;
    file.format = leftover.format;
    file.lineEnd = LineEnd(qBound(0, about.value(QStringLiteral("lineEnd")).toInt(), 2));
    file.byteOrderMark = about.value(QStringLiteral("byteOrderMark")).toBool();
    // Of the file that the copy was made from, so that a file that is newer now is noticed.
    file.fingerprint = QByteArray::fromHex(
        about.value(QStringLiteral("fingerprint")).toString().toLatin1());
    file.frontMatter = about.value(QStringLiteral("frontMatter")).toString();
    file.lostParts.clear();
    for (const QJsonValue part : about.value(QStringLiteral("lostParts")).toArray())
        file.lostParts << part.toString();
    loaded.document->setModified(true);
    return std::move(loaded.document);
}

void Recovery::discard(const RecoveredDocument &leftover)
{
    const QFileInfo file(leftover.copy);
    QFile::remove(file.absolutePath() + QLatin1Char('/') + file.completeBaseName() +
                  QStringLiteral(".json"));
    QFile::remove(leftover.copy);
    if (!QDir(file.absolutePath()).entryList(copies, QDir::Files).isEmpty())
        return;
    m_taken.remove(file.absolutePath()); // unlocks it
    removeDirectory(file.absolutePath());
}

} // namespace wordproc
