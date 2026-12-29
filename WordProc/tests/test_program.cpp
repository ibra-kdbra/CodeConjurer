// The program as it is started from a shell, without a display; and its installation.
#include "storage.h"
#include "support.h"
#include "zip.h"

#include <QProcess>

using namespace wordproc;

namespace {

struct Result {
    int status;
    QByteArray output, errors;
};

Result run(const QStringList &arguments, const QString &directory = QDir::tempPath())
{
    QProcess process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.remove(QStringLiteral("DISPLAY"));
    environment.remove(QStringLiteral("WAYLAND_DISPLAY"));
    environment.remove(QStringLiteral("QT_QPA_PLATFORM"));
    environment.remove(QStringLiteral("XDG_RUNTIME_DIR"));
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(directory);
    process.start(QStringLiteral(WORDPROC_PROGRAM), arguments);
    if (!process.waitForFinished(60000)) {
        process.kill();
        process.waitForFinished();
        return {-1, QByteArray(), "the program did not end"};
    }
    return {process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1,
            process.readAllStandardOutput(), process.readAllStandardError()};
}

} // namespace

class ProgramTests : public QObject
{
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_directory;
    QString path(const char *name) const { return m_directory->filePath(QString::fromUtf8(name)); }

private slots:
    void init() { m_directory.reset(new QTemporaryDir); }

    void helpAndVersion()
    {
        const Result help = run({QStringLiteral("--help")});
        QCOMPARE(help.status, 0);
        QVERIFY(help.output.startsWith("usage: WordProc") && help.errors.isEmpty());
        const Result version = run({QStringLiteral("--version")});
        QCOMPARE(version.status, 0);
        QCOMPARE(version.output, QByteArray("WordProc " WORDPROC_VERSION "\n"));
    }

    void wrongUse_data()
    {
        QTest::addColumn<QStringList>("arguments");
        const auto row = [](const char *text) {
            QTest::newRow(text) << QString::fromLatin1(text).split(QLatin1Char(' '));
        };
        row("--convert-to doc a.txt");
        row("--convert-to odt");
        row("--convert-to");
        row("--convert-to odt a.txt b.txt");
        row("--convert-to odt --wrong a.txt");
        row("--convert-to odt --language xx a.txt");
        row("--convert-to odt a.txt --output");
        row("--wrong");
        row("--language xx a.txt");
        row("a.txt --language");
        row("--force=yes -x");
    }
    void wrongUse()
    {
        QFETCH(QStringList, arguments);
        const Result result = run(arguments);
        QCOMPARE(result.status, 2);
        QVERIFY(result.output.isEmpty());
        QVERIFY2(result.errors.startsWith("WordProc: ") && result.errors.contains("--help"), result.errors.constData());
    }

    void converting()
    {
        const QString source = path("M\xc3\xbcller & Co.html");
        writeAll(source, "<meta charset=\"utf-8\"><h1>Head</h1><p>M\xc3\xbcller <b>bold</b></p>");
        for (const char *format : {"odt", "txt", "md", "pdf"}) {
            const QString name = QString::fromLatin1(format);
            const Result result = run({QStringLiteral("--convert-to"), name, source});
            QVERIFY2(result.status == 0, result.errors.constData());
            QVERIFY(result.output.isEmpty() && result.errors.isEmpty());
            QVERIFY(QFileInfo(path("M\xc3\xbcller & Co.") + name).size() > 0);
        }
        QCOMPARE(readAll(path("M\xc3\xbcller & Co.txt")), QByteArray("Head\nM\xc3\xbcller bold"));
        QCOMPARE(readAll(path("M\xc3\xbcller & Co.md")), QByteArray("# Head\n\nM\xc3\xbcller **bold**\n"));
        const Loaded loaded = loadFile(path("M\xc3\xbcller & Co.odt"));
        QVERIFY(loaded.document);
        QCOMPARE(loaded.document->toPlainText(), QString::fromUtf8("Head\nM\xc3\xbcller bold"));
    }

    void whatTheNewFormatDoesNotKeepIsNamed()
    {
        writeAll(path("a.html"), "<!DOCTYPE html><p><u>a</u></p><table><tr><td>b<table><tr><td>c</td></tr></table></td></tr></table>");
        const Result markdown = run({QStringLiteral("--convert-to"), QStringLiteral("md"), path("a.html")});
        QCOMPARE(markdown.status, 0);
        QVERIFY2(markdown.errors.contains("the new format does not keep: underlining, ") &&
                     markdown.errors.contains("tables inside of cells") && markdown.errors.count('\n') == 1,
                 markdown.errors.constData());
        for (const char *format : {"odt", "txt"}) {
            const Result result = run({QStringLiteral("--convert-to"), QLatin1String(format), path("a.html")});
            QVERIFY2(result.status == 0 && result.errors.isEmpty(), result.errors.constData());
        }
    }

    void whatIsNotConvertedIsNamed()
    {
        writeAll(path("a.html"), "<!DOCTYPE html><p>a<img src=\"http://127.0.0.1:9/x.png\"><script>x</script></p>");
        const Result result = run({QStringLiteral("--convert-to"), QStringLiteral("txt"), path("a.html")});
        QCOMPARE(result.status, 0);
        QVERIFY(result.output.isEmpty());
        QVERIFY2(result.errors.startsWith("WordProc: ") && result.errors.contains("not converted: pictures") &&
                     result.errors.contains("scripts") && result.errors.count('\n') == 1, result.errors.constData());
        QCOMPARE(readAll(path("a.txt")), QByteArray("a"));
    }

    void existingFilesNeedForce()
    {
        writeAll(path("a.txt"), "text");
        writeAll(path("b.odt"), "old");
        const QStringList arguments = {QStringLiteral("--convert-to=odt"), QStringLiteral("--output=") + path("b.odt"), path("a.txt")};
        const Result refused = run(arguments);
        QCOMPARE(refused.status, 1);
        QVERIFY2(refused.errors.contains("b.odt: ") && refused.errors.count('\n') == 1, refused.errors.constData());
        QCOMPARE(readAll(path("b.odt")), QByteArray("old"));
        QCOMPARE(run(QStringList(arguments) << QStringLiteral("--force")).status, 0);
        QVERIFY(readAll(path("b.odt")).startsWith("PK"));
        // Never onto itself.
        QCOMPARE(run({QStringLiteral("--convert-to"), QStringLiteral("txt"), QStringLiteral("--force"), path("a.txt")}).status, 1);
        QCOMPARE(readAll(path("a.txt")), QByteArray("text"));
    }

    void errorsNameThePathAndTheReason()
    {
        const Result missing = run({QStringLiteral("--convert-to"), QStringLiteral("odt"), QStringLiteral("no.txt")}, m_directory->path());
        QCOMPARE(missing.status, 1);
        QCOMPARE(missing.errors, QByteArray("WordProc: no.txt: No such file or directory\n"));
        writeAll(path("a.txt"), "text");
        const Result target = run({QStringLiteral("--convert-to"), QStringLiteral("odt"), QStringLiteral("--output"), path("no/such.odt"), path("a.txt")});
        QCOMPARE(target.status, 1);
        QVERIFY2(target.errors.contains("no/such.odt: "), target.errors.constData());
        writeAll(path("old.doc"), QByteArray::fromHex("d0cf11e0a1b11ae1").append(QByteArray(600, '\0')));
        const Result old = run({QStringLiteral("--language"), QStringLiteral("de"), QStringLiteral("--convert-to"), QStringLiteral("odt"), path("old.doc")});
        QCOMPARE(old.status, 1);
        QVERIFY2(old.errors.contains("Microsoft Office") && old.errors.contains("Dokument"), old.errors.constData());
        // A name that looks like an option.
        writeAll(path("-x.txt"), "text");
        QCOMPARE(run({QStringLiteral("--convert-to"), QStringLiteral("md"), QStringLiteral("--"), QStringLiteral("-x.txt")}, m_directory->path()).status, 0);
        QCOMPARE(readAll(path("-x.md")), QByteArray("text\n"));
    }

    void installing()
    {
        const QString root = path("root");
        qputenv("DESTDIR", QFile::encodeName(root));
        int status = -1;
        const QByteArray output = outputOf(QStringLiteral(WORDPROC_CMAKE),
                                           {QStringLiteral("--install"), QStringLiteral(WORDPROC_BUILD),
                                            QStringLiteral("--config"), QStringLiteral(WORDPROC_CONFIG),
                                            QStringLiteral("--prefix"), QStringLiteral("/opt/wp")},
                                           &status);
        qunsetenv("DESTDIR");
        QVERIFY2(status == 0, output.constData());
        const QString prefix = root + QStringLiteral("/opt/wp");
        QVERIFY(QFileInfo(prefix + QStringLiteral("/bin/WordProc")).isExecutable());
        const QString desktop = prefix + QStringLiteral("/share/applications/wordproc.desktop");
        QVERIFY(readAll(desktop).contains("MimeType=application/vnd.oasis.opendocument.text;"));
        QVERIFY(QFileInfo::exists(prefix + QStringLiteral("/share/icons/hicolor/scalable/apps/wordproc.svg")));
        if (hasProgram(QStringLiteral("desktop-file-validate"))) {
            const QByteArray problems = outputOf(QStringLiteral("desktop-file-validate"), {desktop}, &status);
            QVERIFY2(status == 0 && problems.isEmpty(), problems.constData());
        }
    }
};

WORDPROC_TESTS(ProgramTests)
#include "test_program.moc"
