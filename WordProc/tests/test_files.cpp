// Files on the disk: a document is never lost and never damaged, whatever goes wrong. Also the
// copies for recovery and the settings.
#include "editing.h"
#include "i18n.h"
#include "recovery.h"
#include "settings.h"
#include "storage.h"
#include "support.h"

#include <cerrno>
#include <csignal>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace wordproc;

namespace {

std::unique_ptr<Document> documentWith(const QString &text, const QString &path,
                                       Format format = Format::Text)
{
    auto document = std::make_unique<Document>();
    document->file.path = path;
    document->file.format = format;
    document->startEditing();
    QTextCursor(document.get()).insertText(text);
    return document;
}

// Runs something in a child process, because rights and limits cannot be given back.
int inChild(const std::function<bool()> &action)
{
    const pid_t child = fork();
    if (child == 0)
        _exit(action() ? 0 : 1);
    int status = -1;
    waitpid(child, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

mode_t modeOf(const QString &path)
{
    struct stat s = {};
    stat(QFile::encodeName(path).constData(), &s);
    return s.st_mode & 07777;
}

} // namespace

class FileTests : public QObject
{
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_directory;
    QString path(const QString &name) const { return m_directory->filePath(name); }
    QStringList files() const
    {
        return QDir(m_directory->path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    }

private slots:
    void init() { m_directory.reset(new QTemporaryDir); }
    void cleanup() { failWriting = nullptr; }

    // --- Reading ---

    void whatCannotBeRead()
    {
        const auto error = [](const QString &path) {
            const Loaded loaded = loadFile(path);
            return loaded.document ? QString() : loaded.error;
        };
        QVERIFY(error(path(QStringLiteral("nothing"))).contains(QStringLiteral("No such file")));
        QCOMPARE(error(m_directory->path()), QStringLiteral("this is a directory"));
        const QString pipe = path(QStringLiteral("pipe"));
        QCOMPARE(mkfifo(QFile::encodeName(pipe).constData(), 0600), 0);
        QCOMPARE(error(pipe), QStringLiteral("this is not a regular file"));
        QCOMPARE(error(QStringLiteral("/dev/zero")), QStringLiteral("this is not a regular file"));
        QFile sparse(path(QStringLiteral("large.txt")));
        QVERIFY(sparse.open(QIODevice::WriteOnly) && sparse.resize(maxFileSize + 1));
        QCOMPARE(error(sparse.fileName()), QStringLiteral("the file is too large"));
        const QString closed = path(QStringLiteral("closed.txt"));
        writeAll(closed, "x");
        chmod(QFile::encodeName(closed).constData(), 0);
        QCOMPARE(inChild([&] {
                     return (getuid() != 0 || setuid(65534) == 0) && !loadFile(closed).document;
                 }), 0);
    }

    void openingChangesNothing()
    {
        const QString name = path(QStringLiteral("a.txt"));
        writeAll(name, "one\r\ntwo");
        const Loaded loaded = loadFile(name);
        QVERIFY(loaded.document);
        QVERIFY(!loaded.document->isChanged());
        QVERIFY(!loaded.document->isUndoAvailable());
        QCOMPARE(readAll(name), QByteArray("one\r\ntwo"));
        QVERIFY(!wasChangedByOthers(*loaded.document));
    }

    // --- Writing ---

    void savingAndUndo()
    {
        const auto document = documentWith(QStringLiteral("text"), path(QStringLiteral("a.odt")), Format::Odt);
        QVERIFY(document->isChanged());
        QCOMPARE(saveDocument(*document), QString());
        QVERIFY(!document->isChanged());
        QTextCursor(document.get()).insertText(QStringLiteral("more "));
        QVERIFY(document->isChanged());
        document->undo();
        QVERIFY(!document->isChanged());
        QVERIFY(!wasChangedByOthers(*document));
        QCOMPARE(files(), QStringList(QStringLiteral("a.odt")));
        const Loaded loaded = loadFile(path(QStringLiteral("a.odt")));
        QCOMPARE(loaded.document->toPlainText(), QStringLiteral("text"));
    }

    void emptyTextsCanBeSaved()
    {
        for (const Format format : {Format::Text, Format::Markdown, Format::Html, Format::Odt}) {
            const QString name = path(QStringLiteral("a.") + formatKey(format));
            const auto document = documentWith(QString(), name, format);
            QCOMPARE(saveDocument(*document), QString());
            QVERIFY(QFileInfo(name).isFile());
            QCOMPARE(plainText(*loadFile(name).document), QString());
        }
    }

    void failuresLeaveTheOldFile_data()
    {
        QTest::addColumn<QByteArray>("step");
        for (const char *step : {"open", "write", "flush", "replace"})
            QTest::newRow(step) << QByteArray(step);
    }
    void failuresLeaveTheOldFile()
    {
        QFETCH(QByteArray, step);
        const QString name = path(QStringLiteral("a.txt"));
        writeAll(name, "old");
        Loaded loaded = loadFile(name);
        QTextCursor(loaded.document.get()).insertText(QStringLiteral("new "));
        failWriting = [&](const char *now) { return step == now; };
        const QString error = saveDocument(*loaded.document);
        QVERIFY2(error.contains(QStringLiteral("No space")), qPrintable(error));
        QCOMPARE(readAll(name), QByteArray("old"));
        QCOMPARE(files(), QStringList(QStringLiteral("a.txt")));
        QVERIFY(loaded.document->isChanged());
        failWriting = nullptr;
        QCOMPARE(saveDocument(*loaded.document), QString());
        QCOMPARE(readAll(name), QByteArray("new old"));
    }

    void limitOfTheSystem()
    {
        const QString name = path(QStringLiteral("a.txt"));
        writeAll(name, "old");
        const auto document = documentWith(QString(200000, QLatin1Char('x')), name);
        document->file.fingerprint = fingerprint("old");
        QCOMPARE(inChild([&] {
                     signal(SIGXFSZ, SIG_IGN);
                     const rlimit limit = {50000, 50000};
                     setrlimit(RLIMIT_FSIZE, &limit);
                     return !saveDocument(*document).isEmpty() && document->isChanged();
                 }), 0);
        QCOMPARE(readAll(name), QByteArray("old"));
        QCOMPARE(files(), QStringList(QStringLiteral("a.txt")));
    }

    void fullDevice()
    {
        QCOMPARE(writeFile(QStringLiteral("/dev/full"), "x"), QStringLiteral("this is not a regular file"));
    }

    void rightsAreKept()
    {
        const QString name = path(QStringLiteral("a.txt"));
        for (const mode_t mode : {0600, 0640, 0755}) {
            writeAll(name, "old");
            chmod(QFile::encodeName(name).constData(), mode);
            QCOMPARE(writeFile(name, "new"), QString());
            QCOMPARE(int(modeOf(name)), int(mode));
        }
        // A new file gets the rights that the user has chosen for all new files.
        const mode_t mask = umask(027);
        QCOMPARE(writeFile(path(QStringLiteral("b.txt")), "x"), QString());
        umask(mask);
        QCOMPARE(int(modeOf(path(QStringLiteral("b.txt")))), 0640);
    }

    void protectedFilesAndDirectories()
    {
        const QString name = path(QStringLiteral("a.txt"));
        writeAll(name, "old");
        chmod(QFile::encodeName(name).constData(), 0444);
        chmod(QFile::encodeName(m_directory->path()).constData(), 0777);
        const QString closed = path(QStringLiteral("closed"));
        QVERIFY(QDir().mkdir(closed));
        chmod(QFile::encodeName(closed).constData(), 0555);
        QCOMPARE(inChild([&] {
                     if (getuid() == 0 && setuid(65534) != 0)
                         return false;
                     return !writeFile(name, "new").isEmpty() &&
                            !writeFile(closed + QStringLiteral("/b.txt"), "new").isEmpty();
                 }), 0);
        QCOMPARE(readAll(name), QByteArray("old"));
        QVERIFY(QDir(closed).isEmpty());
        QCOMPARE(int(files().size()), 2);
        QVERIFY(!writeFile(path(QStringLiteral("no/such/a.txt")), "x").isEmpty());
        QCOMPARE(writeFile(closed, "x"), QStringLiteral("this is a directory"));
    }

    void linksStayLinks()
    {
        const QString name = path(QStringLiteral("a.txt")), link = path(QStringLiteral("link.txt"));
        writeAll(name, "old");
        QVERIFY(QFile::link(QStringLiteral("a.txt"), link));
        Loaded loaded = loadFile(link);
        QTextCursor(loaded.document.get()).insertText(QStringLiteral("new "));
        QCOMPARE(saveDocument(*loaded.document), QString());
        QVERIFY(QFileInfo(link).isSymLink());
        QVERIFY(!QFileInfo(name).isSymLink());
        QCOMPARE(readAll(name), QByteArray("new old"));
        QCOMPARE(pathIdentity(link), pathIdentity(name));
        QCOMPARE(pathIdentity(m_directory->path() + QStringLiteral("/x/../a.txt")), pathIdentity(name));
        const QString directory = path(QStringLiteral("dir"));
        QVERIFY(QFile::link(m_directory->path(), directory));
        QCOMPARE(pathIdentity(directory + QStringLiteral("/not yet")), pathIdentity(path(QStringLiteral("not yet"))));
    }

    void changesOfOthersAreNoticed()
    {
        const QString name = path(QStringLiteral("a.txt"));
        writeAll(name, "old");
        Loaded loaded = loadFile(name);
        writeAll(name, "odd"); // the same length, perhaps in the same second
        QVERIFY(wasChangedByOthers(*loaded.document));
        QCOMPARE(saveDocument(*loaded.document), QString());
        QVERIFY(!wasChangedByOthers(*loaded.document));
        QVERIFY(QFile::remove(name));
        QVERIFY(!wasChangedByOthers(*loaded.document));
        // One that cannot be read any more could be anything.
        writeAll(name, "other");
        chmod(QFile::encodeName(name).constData(), 0);
        chmod(QFile::encodeName(m_directory->path()).constData(), 0755);
        QCOMPARE(inChild([&] {
                     return (getuid() != 0 || setuid(65534) == 0) && wasChangedByOthers(*loaded.document);
                 }), 0);
    }

    void exportingLeavesTheDocumentAlone()
    {
        const auto document = documentWith(QStringLiteral("text"), path(QStringLiteral("a.txt")));
        for (Format format : allFormats()) {
            const QString target = path(QStringLiteral("b.") + formatKey(format));
            QCOMPARE(exportDocument(*document, target, format), QString());
            QVERIFY(QFileInfo(target).size() > 0);
            QVERIFY(document->isChanged());
            QCOMPARE(document->file.path, path(QStringLiteral("a.txt")));
        }
        QVERIFY(!QFileInfo::exists(path(QStringLiteral("a.txt"))));
    }

    // --- Recovery ---

    void copiesAfterACrash()
    {
        const QString base = path(QStringLiteral("recovery"));
        auto document = documentWith(QStringLiteral("unsaved"), path(QStringLiteral("letter.txt")));
        document->file.lineEnd = LineEnd::CrLf;
        document->file.lostParts << QStringLiteral("fields");
        // The first program ends without cleaning up.
        QCOMPARE(inChild([&] {
                     Recovery recovery(base);
                     if (!recovery.keep(3, *document, QStringLiteral("letter.txt")).isEmpty())
                         return false;
                     _exit(0);
                 }), 0);
        Recovery recovery(base);
        QList<RecoveredDocument> found = recovery.findLeftovers();
        QCOMPARE(int(found.size()), 1);
        QCOMPARE(found[0].name, QStringLiteral("letter.txt"));
        QCOMPARE(found[0].path, path(QStringLiteral("letter.txt")));
        // A third program does not offer the same copies.
        QVERIFY(Recovery(base).findLeftovers().isEmpty());
        QString error;
        const std::unique_ptr<Document> again = recovery.open(found[0], &error);
        QVERIFY2(again, qPrintable(error));
        QCOMPARE(again->toPlainText(), QStringLiteral("unsaved"));
        QVERIFY(again->isChanged() && again->file.format == Format::Text);
        QVERIFY(again->file.lineEnd == LineEnd::CrLf);
        QCOMPARE(again->file.lostParts, document->file.lostParts);
        recovery.discard(found[0]);
        QVERIFY(recovery.findLeftovers().isEmpty());
        QVERIFY(QDir(base).isEmpty());
    }

    void copiesOfMarkdownLoseNothing()
    {
        const QString base = path(QStringLiteral("recovery")), name = path(QStringLiteral("a.md"));
        writeAll(path(QStringLiteral("pic.png")), samplePicture());
        writeAll(name, "---\ntitle: x\n---\n\n![alt](<pic.png>) <kbd>A</kbd>\n\n[^1]: note\n");
        for (const bool coloured : {false, true}) {
            Loaded loaded = loadFile(name);
            QTextCursor cursor(loaded.document.get());
            QTextCharFormat format;
            if (coloured) // Markdown cannot keep this, so that the copy is an OpenDocument file
                format.setForeground(Qt::red);
            cursor.insertText(QStringLiteral("new "), format);
            const QByteArray wanted = serialise(*loaded.document, Format::Markdown);
            QCOMPARE(inChild([&] {
                         Recovery recovery(base);
                         if (!recovery.keep(1, *loaded.document, QStringLiteral("a.md")).isEmpty())
                             return false;
                         _exit(0);
                     }), 0);
            Recovery recovery(base);
            const QList<RecoveredDocument> found = recovery.findLeftovers();
            QCOMPARE(int(found.size()), 1);
            QCOMPARE(found[0].copy.endsWith(QStringLiteral(".odt")), coloured);
            QString error;
            const auto again = recovery.open(found[0], &error);
            QVERIFY2(again, qPrintable(error));
            QCOMPARE(again->file.format, Format::Markdown);
            QCOMPARE(again->file.frontMatter, loaded.document->file.frontMatter);
            if (!coloured)
                QCOMPARE(serialise(*again, Format::Markdown), wanted);
            recovery.discard(found[0]);
            QVERIFY(QDir(base).isEmpty());
        }
    }

    void unfinishedCopiesAreRemoved()
    {
        const QString base = path(QStringLiteral("recovery")), old = base + QStringLiteral("/old");
        QVERIFY(QDir().mkpath(old));
        // Stopped while the first copy was written.
        writeAll(old + QStringLiteral("/1.odt.abcdef"), "half");
        Recovery recovery(base);
        QVERIFY(recovery.findLeftovers().isEmpty());
        QVERIFY(QDir(base).isEmpty());
        // Something of another kind is not touched.
        QVERIFY(QDir().mkpath(old));
        writeAll(old + QStringLiteral("/letter.txt"), "text");
        QVERIFY(recovery.findLeftovers().isEmpty());
        QCOMPARE(readAll(old + QStringLiteral("/letter.txt")), QByteArray("text"));
    }

    void damagedLocksHoldNothing()
    {
        const QString base = path(QStringLiteral("recovery")), old = base + QStringLiteral("/old");
        QVERIFY(QDir().mkpath(old));
        writeAll(old + QStringLiteral("/1.odt"), serialise(*documentWith(QStringLiteral("text"), QString()), Format::Odt));
        writeAll(old + QStringLiteral("/lock"), "");
        Recovery recovery(base);
        QVERIFY(recovery.findLeftovers().isEmpty()); // perhaps it is just being written
        QFile lock(old + QStringLiteral("/lock"));
        QVERIFY(lock.open(QIODevice::ReadWrite));
        QVERIFY(lock.setFileTime(QDateTime::currentDateTime().addSecs(-60), QFileDevice::FileModificationTime));
        lock.close();
        QCOMPARE(int(recovery.findLeftovers().size()), 1);
    }

    void copiesOfARunningProgramAreNotOffered()
    {
        const QString base = path(QStringLiteral("recovery"));
        const auto document = documentWith(QStringLiteral("unsaved"), QString());
        {
            Recovery running(base);
            QCOMPARE(running.keep(1, *document, QStringLiteral("a")), QString());
            QCOMPARE(int(modeOf(base)), 0700);
            QVERIFY(Recovery(base).findLeftovers().isEmpty());
            QVERIFY(running.findLeftovers().isEmpty());
            running.forget(1);
        }
        QVERIFY(QDir(base).isEmpty()); // a proper end leaves nothing
    }

    void recoveryWithoutADirectory()
    {
        const auto document = documentWith(QStringLiteral("unsaved"), QString());
        QVERIFY(!Recovery(QString()).keep(1, *document, QStringLiteral("a")).isEmpty());
        writeAll(path(QStringLiteral("file")), "x");
        Recovery recovery(path(QStringLiteral("file")));
        QVERIFY(!recovery.keep(1, *document, QStringLiteral("a")).isEmpty());
        QVERIFY(recovery.findLeftovers().isEmpty());
        // Damaged descriptions do not hide a text.
        const QString old = path(QStringLiteral("recovery/x"));
        QVERIFY(QDir().mkpath(old));
        writeAll(old + QStringLiteral("/1.odt"), serialise(*document, Format::Odt));
        writeAll(old + QStringLiteral("/1.json"), "{]");
        Recovery other(path(QStringLiteral("recovery")));
        const QList<RecoveredDocument> found = other.findLeftovers();
        QCOMPARE(int(found.size()), 1);
        QString error;
        QCOMPARE(other.open(found[0], &error)->toPlainText(), QStringLiteral("unsaved"));
    }

    // --- Settings ---

    void settingsAreStored()
    {
        const QString file = path(QStringLiteral("s.ini"));
        {
            Settings settings(file);
            QCOMPARE(settings.language(), QString());
            QVERIFY(settings.mode() == Settings::Mode::System);
            settings.setLanguage(QStringLiteral("nl"));
            settings.setMode(Settings::Mode::Dark);
            settings.setTheme(QStringLiteral("Fusion"));
            settings.setGeometry("geometry");
            for (int i = 0; i < 15; i++)
                settings.addRecentFile(QStringLiteral("/tmp/%1").arg(i));
            settings.addRecentFile(QStringLiteral("/tmp/12"));
            QVERIFY(settings.store());
        }
        Settings settings(file);
        QCOMPARE(settings.language(), QStringLiteral("nl"));
        QVERIFY(settings.mode() == Settings::Mode::Dark);
        QCOMPARE(settings.theme(), QStringLiteral("Fusion"));
        QCOMPARE(settings.geometry(), QByteArray("geometry"));
        QCOMPARE(int(settings.recentFiles().size()), 10);
        QCOMPARE(settings.recentFiles().first(), QStringLiteral("/tmp/12"));
        QCOMPARE(int(settings.recentFiles().count(QStringLiteral("/tmp/12"))), 1);
        settings.clearRecentFiles();
        QVERIFY(settings.recentFiles().isEmpty());
        QVERIFY(Settings().file().endsWith(QStringLiteral("/WordProc/WordProc.ini")));
    }

    void damagedSettings()
    {
        const QString file = path(QStringLiteral("s.ini"));
        for (const QByteArray &data : {QByteArray("[[[\n===\n\xff\xfe\0"), QByteArray(5000, '\xff'),
                                       QByteArray("[interface]\nlanguage=klingon\ncolours=7\ntheme=@Invalid()\n"
                                                  "[window]\ngeometry=12\n[files]\nrecent=@Variant(\\0\\0)\n")}) {
            writeAll(file, data);
            Settings settings(file);
            QCOMPARE(settings.language(), QString());
            QVERIFY(settings.mode() == Settings::Mode::System);
            QCOMPARE(settings.theme(), QString());
            settings.recentFiles();
        }
        // The directory cannot be made.
        writeAll(path(QStringLiteral("file")), "x");
        Settings nowhere(path(QStringLiteral("file/s.ini")));
        nowhere.setLanguage(QStringLiteral("de"));
        QVERIFY(!nowhere.store());
        QCOMPARE(nowhere.language(), QStringLiteral("de")); // but for this run it counts
    }
};

WORDPROC_TESTS(FileTests)
#include "test_files.moc"
