// Every format is written and read again (for Markdown see test_markdown.cpp); and files that others
// have made, also damaged and hostile ones.
#include "editing.h"
#include "encoding.h"
#include "html.h"
#include "markdown.h"
#include "odt.h"
#include "pages.h"
#include "storage.h"
#include "support.h"
#include "zip.h"

#include <QElapsedTimer>
#include <QTextTable>
#include <QXmlStreamReader>

using namespace wordproc;

namespace {

const auto textName = QStringLiteral("/nowhere/a.txt");
const auto htmlName = QStringLiteral("/nowhere/a.html");
const auto odtName = QStringLiteral("/nowhere/a.odt");
const auto markdownName = QStringLiteral("/nowhere/a.md");

QString textOf(const QByteArray &data, const QString &name = textName)
{
    const Loaded loaded = loadData(data, name);
    return loaded.document ? plainText(*loaded.document) : QStringLiteral("error: ") + loaded.error;
}

QString errorOf(const QByteArray &data, const QString &name)
{
    const Loaded loaded = loadData(data, name);
    return loaded.document ? QString() : loaded.error;
}

// An ODT file with this text and these styles.
QByteArray odt(const QByteArray &body, const QByteArray &styles = QByteArray(),
               const QByteArray &prolog = QByteArray())
{
    ZipWriter zip;
    zip.add(QStringLiteral("mimetype"), "application/vnd.oasis.opendocument.text", false);
    zip.add(QStringLiteral("content.xml"),
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>" + prolog +
                "<office:document-content xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
                "xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\" "
                "xmlns:table=\"urn:oasis:names:tc:opendocument:xmlns:table:1.0\" "
                "xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" "
                "xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\" "
                "xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\" "
                "xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
                "xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\">"
                "<office:automatic-styles>" + styles + "</office:automatic-styles><office:body><office:text>" +
                body + "</office:text></office:body></office:document-content>");
    return zip.finish();
}

} // namespace

class FormatTests : public QObject
{
    Q_OBJECT
private slots:
    // --- Round trips ---

    void odtKeepsEverything()
    {
        const std::unique_ptr<Document> document = sampleDocument();
        const QByteArray data = serialise(*document, Format::Odt);
        const Loaded loaded = loadData(data, odtName);
        QVERIFY2(loaded.document, qPrintable(loaded.error));
        QCOMPARE(describe(*loaded.document), describe(*document));
        QVERIFY(loaded.document->pageSetup() == document->pageSetup());
        QCOMPARE(loaded.document->metaInformation(QTextDocument::DocumentTitle),
                 document->metaInformation(QTextDocument::DocumentTitle));
        QVERIFY(loaded.document->file.lostParts.isEmpty());
        QVERIFY(!loaded.document->isChanged() && !loaded.document->isUndoAvailable());
        QCOMPARE(serialise(*loaded.document, Format::Odt), data); // and nothing moves with time
        QVERIFY(lossesIn(*document, Format::Odt).isEmpty());
    }

    void linksKeepTheirLook()
    {
        for (const Format format : {Format::Odt, Format::Html}) {
            Document document;
            QTextCursor cursor(&document);
            for (int i = 0; i < 8; i++) {
                QTextCharFormat f = linkFormat(QStringLiteral("https://example.org/%1").arg(i));
                if (i & 1)
                    f.clearProperty(QTextFormat::TextUnderlineStyle);
                if (i & 2)
                    f.setForeground(QColor(200, 10, 20));
                if (i & 4)
                    f.setFontStrikeOut(true);
                cursor.insertText(QStringLiteral("link"), f);
            }
            const Loaded loaded = loadData(serialise(document, format),
                                           format == Format::Odt ? odtName : htmlName);
            QVERIFY2(loaded.document, qPrintable(loaded.error));
            QCOMPARE(describe(*loaded.document), describe(document));
        }
        Document document;
        QTextCharFormat f = linkFormat(QStringLiteral("https://example.org/"));
        f.clearForeground();
        QTextCursor(&document).insertText(QStringLiteral("link"), f);
        const Loaded loaded = loadData(serialise(document, Format::Odt), odtName);
        QCOMPARE(describe(*loaded.document), describe(document));
    }

    void partsOfTitlesKeepTheirSize()
    {
        for (const Format format : {Format::Odt, Format::Html}) {
            Document document;
            QTextCursor cursor(&document);
            cursor.insertText(QStringLiteral("One two link"));
            setParagraphStyle(cursor, ParagraphStyle::Title);
            QTextCharFormat italic;
            italic.setFontItalic(true);
            cursorAt(document, QStringLiteral("two")).mergeCharFormat(italic);
            QTextCursor link = cursorAt(document, QStringLiteral("link"));
            setLink(link, QStringLiteral("https://example.org/"));
            const Loaded loaded = loadData(serialise(document, format),
                                           format == Format::Odt ? odtName : htmlName);
            QVERIFY2(loaded.document, qPrintable(loaded.error));
            QCOMPARE(describe(*loaded.document), describe(document));
        }
    }

    void listsGoOnBehindOtherText()
    {
        Document document;
        QTextCursor cursor(&document);
        cursor.insertText(QStringLiteral("one\ntwo\nbetween\nthree\nfour"));
        cursor.select(QTextCursor::Document);
        toggleList(cursor, true);
        toggleList(cursorAt(document, QStringLiteral("between")), true);
        for (const Format format : {Format::Odt, Format::Html, Format::Markdown}) {
            // Paragraphs of Markdown have a space between them.
            const QStringList without(format == Format::Markdown ? QStringLiteral("paragraph") : QString());
            QByteArray data = serialise(document, format);
            for (int i = 0; i < 2; i++) {
                const Loaded loaded = loadData(data, QStringLiteral("/x/a.") + formatExtensions(format).first());
                QVERIFY2(loaded.document, qPrintable(loaded.error));
                QCOMPARE(describe(*loaded.document, without), describe(document, without));
                QVERIFY(loaded.document->file.lostParts.isEmpty());
                data = serialise(*loaded.document, format);
            }
        }
        QVERIFY(serialise(document, Format::Html).contains("<ol start=\"3\" "));
        QVERIFY(serialise(document, Format::Markdown).contains("\n3. three\n4. four\n"));
    }

    void numbersOfListsOfOthers()
    {
        const auto items = [](const char *text, const char *name, bool lost) {
            const Loaded loaded = loadData(text, QLatin1String(name));
            QStringList out;
            for (QTextBlock b = loaded.document->begin(); b.isValid(); b = b.next())
                if (b.textList() && isNumbered(b.textList()->format().style()))
                    out << b.textList()->itemText(b) + b.text();
            if (loaded.document->file.lostParts.isEmpty() == lost)
                out << QStringLiteral("lost: ") + loaded.document->file.lostParts.join(QLatin1Char(','));
            return out.join(QLatin1Char(' '));
        };
        // Markdown: code and years at the start of a line are no items.
        QCOMPARE(items("1. a\n\n```\n9. no\n```\n\n2. b\n3. c\n", "/x/a.md", false), QStringLiteral("1.a 2.b 3.c"));
        QCOMPARE(items("It was in\n1984. Yes.\n\n1. a\n   - x\n2. b\n\ntext\n\n3. c\n", "/x/a.md", false),
                 QStringLiteral("1.a 2.b 3.c"));
        QCOMPARE(items("5. a\n6. b\n", "/x/a.md", true), QStringLiteral("1.a 2.b"));
        QCOMPARE(items("7. a\n9. b\n", "/x/a.md", true), QStringLiteral("1.a 2.b"));
        QCOMPARE(items("1. a\n1. b\n1. c\n", "/x/a.md", false), QStringLiteral("1.a 2.b 3.c"));
        // HTML.
        QCOMPARE(items("<ol><li>a<li>b</ol><p>x</p><ol class=x start='3'><li><p><b>c</b></p></li><li>d</ol>",
                       "/x/a.html", false), QStringLiteral("1.a 2.b 3.c 4.d"));
        QCOMPARE(items("<ol><li>a</ol><p>x</p><ol><li>b<li>c</ol><p>x</p><ol start=2><li>d</ol>",
                       "/x/a.html", false), QStringLiteral("1.a 1.b 2.c 2.d"));
        QCOMPARE(items("<ol start=1><li>a</ol><p>x</p><ol start=1><li>b</ol>", "/x/a.html", false), QStringLiteral("1.a 1.b"));
        QCOMPARE(items("<ol start=5><li>a<li>b</ol>", "/x/a.html", true), QStringLiteral("1.a 2.b"));
    }

    void everyCellKeepsItsFormat()
    {
        for (const Format format : {Format::Odt, Format::Html}) {
            for (int rows = 1; rows <= 7; rows++) {
                Document document;
                QTextCursor cursor(&document);
                QTextTable *table = insertTable(cursor, rows, 2);
                for (int i = 0; i < 2 * rows; i++) {
                    QTextTableCell cell = table->cellAt(i / 2, i % 2);
                    cursor = cell.firstCursorPosition();
                    setLineSpacing(cursor, 1.5);
                    QTextBlockFormat right;
                    right.setAlignment(Qt::AlignRight);
                    cursor.mergeBlockFormat(right);
                    if (i % 3 == 0)
                        toggleList(cursor, i % 2 == 0);
                    if (i % 4 != 1)
                        cursor.insertText(QString::number(i));
                    else if (i > 4) // an empty heading in which small text is typed next
                        cursor.mergeBlockFormat(styleBlockFormat(ParagraphStyle::Heading2));
                    QTextCharFormat back = cell.format();
                    back.setBackground(QColor(200, 255, 10 * i));
                    cell.setFormat(back);
                }
                const Loaded loaded = loadData(serialise(document, format),
                                               format == Format::Odt ? odtName : htmlName);
                QVERIFY2(loaded.document, qPrintable(loaded.error));
                QCOMPARE(describe(*loaded.document), describe(document));
            }
        }
    }

    void tablesInsideOfTablesStay()
    {
        for (const Format format : {Format::Odt, Format::Html}) {
            Document document;
            QTextCursor cursor(&document);
            cursor = insertTable(cursor, 2, 2)->cellAt(0, 1).firstCursorPosition();
            cursor.insertText(QStringLiteral("before"));
            cursor.insertBlock();
            QTextTable *inner = insertTable(cursor, 1, 2);
            inner->cellAt(0, 0).firstCursorPosition().insertText(QStringLiteral("deep"));
            cursor = QTextCursor(&document);
            cursor.setPosition(inner->lastPosition() + 1);
            cursor.insertText(QStringLiteral("behind"));
            QByteArray data = serialise(document, format);
            for (int i = 0; i < 3; i++) {
                const Loaded loaded = loadData(data, format == Format::Odt ? odtName : htmlName);
                QVERIFY2(loaded.document, qPrintable(loaded.error));
                QCOMPARE(describe(*loaded.document), describe(document));
                data = serialise(*loaded.document, format);
            }
        }
    }

    void emptyParagraphsBeforeTablesStay()
    {
        for (const Format format : {Format::Odt, Format::Html}) {
            Document document;
            QTextCursor cursor(&document);
            cursor.insertText(QStringLiteral("text"));
            cursor.insertBlock();
            cursor.insertBlock();
            cursor.insertBlock(); // this one is not shown
            insertTable(cursor, 1, 2);
            cursor.movePosition(QTextCursor::End);
            insertTable(cursor, 2, 1);
            QByteArray data = serialise(document, format);
            for (int i = 0; i < 3; i++) {
                const Loaded loaded = loadData(data, format == Format::Odt ? odtName : htmlName);
                QVERIFY2(loaded.document, qPrintable(loaded.error));
                QCOMPARE(describe(*loaded.document), describe(document));
                data = serialise(*loaded.document, format);
            }
        }
    }

    void htmlKeepsEverythingButThePage()
    {
        const std::unique_ptr<Document> document = sampleDocument();
        const QByteArray data = serialise(*document, Format::Html);
        const Loaded loaded = loadData(data, htmlName);
        QVERIFY2(loaded.document, qPrintable(loaded.error));
        // Lengths in HTML are whole pixels.
        const QString was = describe(*document).replace(QStringLiteral("m20/"), QStringLiteral("m20.1/"));
        QCOMPARE(describe(*loaded.document)
                     .replace(QStringLiteral("m20/"), QStringLiteral("m20.1/"))
                     .replace(QStringLiteral("%22"), QStringLiteral("\"")),
                 was);
        QCOMPARE(serialise(*loaded.document, Format::Html), data);
        QCOMPARE(int(lossesIn(*document, Format::Html).size()), 1);

        QVERIFY(data.contains("<meta charset=\"utf-8\""));
        QVERIFY(!data.contains("qt-") && !data.contains("qrichtext"));
        QVERIFY(data.contains("data:image/png;base64,"));
        QVERIFY(data.contains("&lt;tag&gt; &amp; "));
    }

    void htmlIsAcceptedByAValidator()
    {
        if (!hasProgram(QStringLiteral("tidy")))
            QSKIP("tidy is not installed");
        QTemporaryDir directory;
        const QString path = directory.filePath(QStringLiteral("a.html"));
        writeAll(path, serialise(*sampleDocument(), Format::Html));
        int status = -1;
        const QByteArray output = outputOf(QStringLiteral("tidy"), {QStringLiteral("-errors"), QStringLiteral("-quiet"), path}, &status);
        QVERIFY2(status == 0, output.constData());
    }

    void plainTextIsOnlyText()
    {
        const std::unique_ptr<Document> document = sampleDocument();
        const QString text = QString::fromUtf8(serialise(*document, Format::Text));
        QVERIFY(text.startsWith(QStringLiteral("The title\nFirst heading\n")));
        QVERIFY(text.contains(QStringLiteral("cell 1")));
        QVERIFY(!text.contains(QChar(QChar::ObjectReplacementCharacter)));
        QVERIFY(lossesIn(*document, Format::Text).size() > 5);
        Document plain;
        QTextCursor(&plain).insertText(QStringLiteral("a\nb"));
        QVERIFY(lossesIn(plain, Format::Text).isEmpty());
    }

    void pdfHasTextFontsAndATitle()
    {
        const std::unique_ptr<Document> document = sampleDocument();
        const QString before = describe(*document);
        const QByteArray data = serialise(*document, Format::Pdf);
        QVERIFY(data.startsWith("%PDF-"));
        QCOMPARE(describe(*document), before);
        if (!hasProgram(QStringLiteral("pdftotext")) || !hasProgram(QStringLiteral("pdfinfo")) ||
            !hasProgram(QStringLiteral("pdffonts")))
            QSKIP("the tools of poppler are not installed");
        QTemporaryDir directory;
        const QString path = directory.filePath(QStringLiteral("a.pdf"));
        writeAll(path, data);
        const QString text = QString::fromUtf8(outputOf(QStringLiteral("pdftotext"), {path, QStringLiteral("-")}));
        QVERIFY2(text.contains(QStringLiteral("The title")) && text.contains(QStringLiteral("The end")), qPrintable(text));
        const QByteArray info = outputOf(QStringLiteral("pdfinfo"), {path});
        QVERIFY2(info.contains("Sample <1> & \"2\""), info.constData());
        const QRegularExpression pages(QStringLiteral("Pages: +(\\d+)"));
        QCOMPARE(pages.match(QString::fromUtf8(info)).captured(1).toInt(), Pages(*document).count());
        QVERIFY2(info.contains("595") && info.contains("420"), info.constData());
        // name type encoding emb sub uni: every font is part of the file.
        const QList<QByteArray> fonts = outputOf(QStringLiteral("pdffonts"), {path}).trimmed().split('\n');
        QVERIFY(fonts.size() > 2);
        for (int i = 2; i < fonts.size(); i++)
            QVERIFY2(QString::fromUtf8(fonts[i].simplified())
                         .contains(QRegularExpression(QStringLiteral(" yes (yes|no) yes "))),
                     fonts[i].constData());
    }

    // --- OpenDocument ---

    void odtIsWellFormed()
    {
        const QByteArray data = serialise(*sampleDocument(), Format::Odt);
        QCOMPARE(data.mid(30, 8), QByteArray("mimetype"));
        QCOMPARE(data.mid(38, 39), QByteArray("application/vnd.oasis.opendocument.text"));
        QCOMPARE(data.mid(8, 2), QByteArray("\0\0", 2)); // not compressed
        const ZipReader zip(data);
        QVERIFY(zip.isValid());
        const QByteArray manifest = zip.read(QStringLiteral("META-INF/manifest.xml"), 1000000);
        for (const QString &name : zip.names()) {
            if (name != QLatin1String("mimetype") && !name.startsWith(QLatin1String("META-INF/")))
                QVERIFY2(manifest.contains('"' + name.toUtf8() + '"'), qPrintable(name));
            if (!name.endsWith(QLatin1String(".xml")))
                continue;
            QXmlStreamReader xml(zip.read(name, 10000000));
            while (!xml.atEnd())
                xml.readNext();
            QVERIFY2(!xml.hasError(), qPrintable(name + xml.errorString()));
        }
    }

    void otherZipProgramsReadIt()
    {
        if (!hasProgram(QStringLiteral("unzip")))
            QSKIP("unzip is not installed");
        QTemporaryDir directory;
        const QString path = directory.filePath(QStringLiteral("a.odt"));
        writeAll(path, serialise(*sampleDocument(), Format::Odt));
        int status = -1;
        const QByteArray output = outputOf(QStringLiteral("unzip"), {QStringLiteral("-t"), path}, &status);
        QVERIFY2(status == 0 && output.contains("No errors"), output.constData());
    }

    void libreOfficeReadsAndWritesIt()
    {
        if (!hasProgram(QStringLiteral("soffice")))
            QSKIP("LibreOffice is not installed");
        QTemporaryDir directory;
        const std::unique_ptr<Document> document = sampleDocument();
        writeAll(directory.filePath(QStringLiteral("a.odt")), serialise(*document, Format::Odt));
        const auto convert = [&](const QString &format, const QString &file) {
            return outputOf(QStringLiteral("soffice"),
                            {QStringLiteral("-env:UserInstallation=file://") + directory.filePath(QStringLiteral("profile")),
                             QStringLiteral("--headless"), QStringLiteral("--convert-to"), format, file},
                            nullptr, directory.path());
        };
        QDir(directory.path()).mkdir(QStringLiteral("b"));
        const QByteArray output = convert(QStringLiteral("txt:Text (encoded):UTF8"), QStringLiteral("a.odt"));
        QString text = QString::fromUtf8(readAll(directory.filePath(QStringLiteral("a.txt"))));
        if (text.startsWith(QChar(0xfeff)))
            text.remove(0, 1);
        const auto words = [](QString t) {
            // LibreOffice writes signs for list items and merged cells in another order of lines.
            static const QRegularExpression list(QStringLiteral("(?m)^\\s*(•|◦|▪|[0-9a-z]+\\.) "));
            return t.remove(list).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        };
        QVERIFY2(!text.isEmpty(), output.constData());
        QCOMPARE(words(text), words(plainText(*document)));

        // What LibreOffice makes of it looks the same here.
        writeAll(directory.filePath(QStringLiteral("b/c.odt")), serialise(*document, Format::Odt));
        convert(QStringLiteral("fodt"), QStringLiteral("b/c.odt"));
        convert(QStringLiteral("odt"), QStringLiteral("c.fodt"));
        const Loaded loaded = loadFile(directory.filePath(QStringLiteral("c.odt")));
        QVERIFY2(loaded.document, qPrintable(loaded.error));
        const QStringList written = {QStringLiteral("color")}; // it writes black where nothing is said
        QCOMPARE(describe(*loaded.document, written).replace(QStringLiteral("%22"), QStringLiteral("\"")).split(QLatin1Char('\n')),
                 describe(*document, written).split(QLatin1Char('\n')));
        QVERIFY(loaded.document->pageSetup().pageNumbers);
    }

    void odtOfOtherPrograms()
    {
        const Loaded loaded = loadData(
            odt("<text:p text:style-name=\"P1\">a<text:s text:c=\"3\"/>b<text:tab/>c<text:line-break/>d"
                "<text:span text:style-name=\"T1\">bold</text:span></text:p>"
                "<text:list><text:list-item><text:p>one</text:p><text:list><text:list-item>"
                "<text:p>deep</text:p></text:list-item></text:list></text:list-item></text:list>"
                "<text:h text:outline-level=\"5\">five</text:h>",
                "<style:style style:name=\"P1\" style:family=\"paragraph\"><style:paragraph-properties "
                "fo:text-align=\"end\"/></style:style><style:style style:name=\"T1\" style:family=\"text\">"
                "<style:text-properties fo:font-weight=\"bold\" fo:font-size=\"20pt\"/></style:style>"),
            odtName);
        QVERIFY2(loaded.document, qPrintable(loaded.error));
        const Document &d = *loaded.document;
        QCOMPARE(d.firstBlock().text(), QStringLiteral("a   b\tc") + QChar(QChar::LineSeparator) + QStringLiteral("dbold"));
        QCOMPARE(paragraphState(cursorAt(d, QStringLiteral("a "))).alignment, Qt::Alignment(Qt::AlignRight));
        QCOMPARE(characterState(cursorAt(d, QStringLiteral("bold"))).size, 20.0);
        QCOMPARE(cursorAt(d, QStringLiteral("deep")).currentList()->format().indent(), 2);
        QCOMPARE(paragraphState(cursorAt(d, QStringLiteral("five"))).style, ParagraphStyle::OtherHeading);
        QVERIFY(d.file.lostParts.isEmpty());
    }

    void odtStylesInsideOfOthers()
    {
        // Other programs give the paragraph "automatic" as its colour and a font by its name.
        const Loaded loaded = loadData(
            odt("<text:p text:style-name=\"P1\">auto <text:span text:style-name=\"T1\">red"
                "</text:span> <text:span text:style-name=\"T2\">again</text:span> "
                "<text:a xlink:href=\"https://example.org/\">link <text:span "
                "text:style-name=\"T1\">other</text:span></text:a></text:p>",
                "<style:style style:name=\"P1\" style:family=\"paragraph\"><style:text-properties "
                "style:use-window-font-color=\"true\" style:font-name=\"Some Font\" "
                "fo:font-size=\"20pt\"/></style:style>"
                "<style:style style:name=\"T1\" style:family=\"text\"><style:text-properties "
                "fo:color=\"#ff0000\" fo:font-family=\"Other Font\" fo:font-size=\"50%\"/></style:style>"
                "<style:style style:name=\"T2\" style:family=\"text\" style:parent-style-name=\"T1\">"
                "<style:text-properties style:use-window-font-color=\"true\" fo:font-size=\"50%\"/>"
                "</style:style>"),
            odtName);
        QVERIFY2(loaded.document, qPrintable(loaded.error));
        const auto letters = [&](const char *text) {
            QTextCursor cursor = cursorAt(*loaded.document, QLatin1String(text));
            cursor.setPosition(cursor.selectionStart() + 1);
            return cursor.charFormat();
        };
        QVERIFY(letters("auto").foreground().style() == Qt::NoBrush);
        QCOMPARE(letters("red").foreground().color(), QColor(255, 0, 0));
        QCOMPARE(fontFamily(letters("red")), QStringLiteral("Other Font"));
        QCOMPARE(fontSize(letters("red")), 10.0);
        QVERIFY(letters("again").foreground().style() == Qt::NoBrush);
        QCOMPARE(fontSize(letters("again")), 5.0);
        QCOMPARE(letters("link").foreground().color(), linkColor());
        QVERIFY(letters("link").fontUnderline());
        QCOMPARE(letters("other").foreground().color(), QColor(255, 0, 0));
        QCOMPARE(letters("other").anchorHref(), QStringLiteral("https://example.org/"));
    }

    // What a document cannot hold is named, and what means nothing is not.
    void odtNamesEveryLoss_data()
    {
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<QByteArray>("styles");
        QTest::addColumn<QString>("lost");
        const auto style = [](const QByteArray &family, const QByteArray &properties) {
            return "<style:style style:name=\"S\" style:family=\"" + family + "\">" + properties + "</style:style>";
        };
        const auto row = [](const char *name, const QByteArray &body, const QByteArray &styles, const char *lost) {
            QTest::newRow(name) << body << styles << QString::fromLatin1(lost);
        };
        const QByteArray p = "<text:p text:style-name=\"S\">a</text:p>";
        const QByteArray span = "<text:p><text:span text:style-name=\"S\">a</text:span></text:p>";
        const char special[] = "tab stops, borders of paragraphs and other special formatting";
        row("nothing", p, style("paragraph", "<style:paragraph-properties fo:margin-left=\"1cm\"/>"), "");
        row("border", p, style("paragraph", "<style:paragraph-properties fo:border=\"1pt solid #000000\"/>"), special);
        row("no border", p, style("paragraph", "<style:paragraph-properties fo:border=\"none\"/>"), "");
        row("tab stops", p, style("paragraph", "<style:paragraph-properties><style:tab-stops><style:tab-stop "
            "style:position=\"3cm\"/></style:tab-stops></style:paragraph-properties>"), special);
        row("small capitals", span, style("text", "<style:text-properties fo:font-variant=\"small-caps\"/>"), special);
        row("other underlining", span, style("text", "<style:text-properties style:text-underline-style=\"wave\"/>"), special);
        row("underlining", span, style("text", "<style:text-properties style:text-underline-style=\"solid\"/>"), "");
        row("bookmark", "<text:p>a<text:bookmark text:name=\"b\"/></text:p>", "", "bookmarks");
        row("field", "<text:p><text:date>a</text:date></text:p>", "", "fields");
        row("link to a place", "<text:p><text:a xlink:href=\"#place\">a</text:a></text:p>", "", "");
        row("other link", "<text:p><text:a xlink:href=\"javascript:run()\">a</text:a></text:p>", "",
            "links to other kinds of addresses");
        row("columns", "<text:section text:style-name=\"S\"><text:p>a</text:p></text:section>",
            style("section", "<style:section-properties><style:columns fo:column-count=\"2\"/></style:section-properties>"),
            "columns");
        row("section", "<text:section text:name=\"s\"><text:p>a</text:p></text:section>", "", "");
        row("start of a list", "<text:list text:style-name=\"L\"><text:list-item><text:p>a</text:p></text:list-item></text:list>",
            "<text:list-style style:name=\"L\"><text:list-level-style-number text:level=\"1\" style:num-format=\"1\" "
            "text:start-value=\"4\"/></text:list-style>", "lists that do not start with 1");
        row("start of a list that is not there", "<text:p>a</text:p>",
            "<text:list-style style:name=\"L\"><text:list-level-style-number text:level=\"1\" style:num-format=\"1\" "
            "text:start-value=\"4\"/></text:list-style>", "");
        row("unknown", "<text:p>a</text:p><text:later>important</text:later>", "", "parts of an unknown kind");
        row("unknown and empty", "<text:p>a</text:p><text:later/>", "", "");
    }
    void odtNamesEveryLoss()
    {
        QFETCH(QByteArray, body);
        QFETCH(QByteArray, styles);
        QFETCH(QString, lost);
        const Loaded loaded = loadData(odt(body, styles), odtName);
        QVERIFY2(loaded.document, qPrintable(loaded.error));
        QCOMPARE(plainText(*loaded.document), QStringLiteral("a"));
        QCOMPARE(loaded.document->file.lostParts.join(QLatin1Char('|')), lost);
    }

    void odtMargins()
    {
        // One value for all sides; and black for everything is no choice.
        const Loaded loaded = loadData(
            odt("<text:p text:style-name=\"S\">a</text:p>",
                "<style:default-style style:family=\"paragraph\"><style:text-properties fo:color=\"#000000\"/></style:default-style>"
                "<style:style style:name=\"S\" style:family=\"paragraph\"><style:paragraph-properties fo:margin=\"2cm\" "
                "fo:margin-top=\"0cm\"/></style:style>"), odtName);
        const QTextBlockFormat format = loaded.document->begin().blockFormat();
        QCOMPARE(qRound(format.leftMargin()), qRound(2 * pixelsPerCm));
        QCOMPARE(qRound(format.rightMargin()), qRound(2 * pixelsPerCm));
        QCOMPARE(qRound(format.bottomMargin()), qRound(2 * pixelsPerCm));
        QCOMPARE(format.topMargin(), 0.0);
        QVERIFY(!characterState(cursorAt(*loaded.document, QStringLiteral("a"))).color.isValid());
        // LibreOffice takes a margin that is not written for zero as soon as the one opposite is.
        Document document;
        QTextCursor cursor(&document);
        setParagraphStyle(cursor, ParagraphStyle::Heading1);
        QTextBlockFormat change = cursor.blockFormat();
        change.setTopMargin(50);
        cursor.setBlockFormat(change);
        cursor.insertText(QStringLiteral("Head"));
        const ZipReader zip(serialise(document, Format::Odt));
        const QByteArray content = zip.read(QStringLiteral("content.xml"), maxFileSize);
        QVERIFY(content.contains("fo:margin-top=") && content.contains("fo:margin-bottom="));
    }

    void otherPartsOfOdt()
    {
        const Loaded loaded = loadData(
            odt("<text:p>a<draw:a xlink:href=\"https://example.org/\"><draw:frame svg:width=\"1cm\" svg:height=\"1cm\">"
                "<draw:image xlink:href=\"Pictures/x.png\"/></draw:frame></draw:a></text:p>"
                "<text:numbered-paragraph><text:p>numbered</text:p></text:numbered-paragraph>"
                "<text:section><text:section><text:p>inside</text:p></text:section></text:section>"), odtName);
        QVERIFY(loaded.document);
        QCOMPARE(plainText(*loaded.document), QStringLiteral("a\nnumbered\ninside"));
    }

    // Quotations, code, check boxes, titles of links and texts of pictures come from Markdown.
    void partsOfMarkdownInOtherFormats()
    {
        QTemporaryDir directory;
        writeAll(directory.filePath(QStringLiteral("p.png")), samplePicture());
        const Loaded loaded = loadData(
            "> quoted\n\n```c++\nint i;\n```\n\n- [x] done\n- [ ] open\n\n"
            "[link](https://example.org \"tip\")\n\n![words](p.png)\n",
            directory.filePath(QStringLiteral("a.md")));
        QVERIFY(loaded.document);
        const QByteArray wanted = serialise(*loaded.document, Format::Markdown);
        const Loaded odt = loadData(serialise(*loaded.document, Format::Odt), odtName);
        QVERIFY(odt.document);
        QByteArray again = serialise(*odt.document, Format::Markdown);
        // The picture is a part of the file now, which Markdown cannot hold.
        const int picture = int(wanted.indexOf("!["));
        QCOMPARE(QString::fromUtf8(again), QString::fromUtf8(wanted.left(picture)).trimmed() + QLatin1Char('\n'));
        const QByteArray html = serialise(*odt.document, Format::Html);
        QVERIFY(html.contains("alt=\"words\"") && html.contains("title=\"tip\""));
        const Loaded page = loadData(html, htmlName);
        again = serialise(*page.document, Format::Markdown);
        QVERIFY2(again.contains("- [x] done\n- [ ] open\n"), again.constData());
        QVERIFY2(again.contains("[link](<https://example.org> \"tip\")"), again.constData());
        QVERIFY(serialise(*page.document, Format::Html).contains("alt=\"words\""));
    }

    void picturesHaveNamesOfTheirOwn()
    {
        QTemporaryDir directory;
        writeAll(directory.filePath(QStringLiteral("picture1.png")), samplePicture());
        const Loaded loaded = loadData("![a](picture1.png)\n", directory.filePath(QStringLiteral("a.md")));
        QVERIFY(!serialise(*loaded.document, Format::Odt).isEmpty()); // reads the picture
        const QString name = loaded.document->addPicture(samplePicture(40, 40, Qt::blue));
        QCOMPARE(loaded.document->picture(name).image.width(), 40);
        QCOMPARE(loaded.document->picture(QStringLiteral("picture1.png")).image.width(), 30);
    }

    void odtNamesWhatIsLost()
    {
        const Loaded loaded = loadData(
            odt("<text:p>a<text:note text:note-class=\"footnote\"><text:note-citation>1</text:note-citation>"
                "<text:note-body><text:p>small</text:p></text:note-body></text:note>b</text:p>"
                "<text:p><office:annotation><text:p>remark</text:p></office:annotation>c</text:p>"),
            odtName);
        QVERIFY(loaded.document);
        QCOMPARE(plainText(*loaded.document), QStringLiteral("ab\nc"));
        QCOMPARE(int(loaded.document->file.lostParts.size()), 2);
    }

    // --- Text ---

    void encodings_data()
    {
        QTest::addColumn<QByteArray>("data");
        QTest::addColumn<QString>("name");
        const QByteArray utf8 = "M\xc3\xbcller", latin = "M\xfcller";
        const auto html = [](const QByteArray &head, const QByteArray &body) {
            return "<!DOCTYPE html><html><head>" + head + "</head><body><p>" + body + "</p></body></html>";
        };
        QTest::newRow("text, UTF-8") << utf8 << textName;
        QTest::newRow("text, UTF-8 with mark") << QByteArray("\xef\xbb\xbf" + utf8) << textName;
        QTest::newRow("text, Windows-1252") << latin << textName;
        QTest::newRow("text, UTF-16 LE") << QByteArray("\xff\xfeM\0\xfc\0l\0l\0e\0r\0", 14) << textName;
        QTest::newRow("text, UTF-16 BE") << QByteArray("\xfe\xff\0M\0\xfc\0l\0l\0e\0r", 14) << textName;
        QTest::newRow("html, declared Latin-1") << html("<meta charset=\"iso-8859-1\">", latin) << htmlName;
        QTest::newRow("html, declared old") << html("<meta http-equiv=\"Content-Type\" content=\"text/html; charset=windows-1252\">", latin) << htmlName;
        QTest::newRow("html, declared UTF-8") << html("<meta charset='UTF-8'>", utf8) << htmlName;
        QTest::newRow("html, nothing declared, UTF-8") << html("", utf8) << htmlName;
        QTest::newRow("html, nothing declared, Latin-1") << html("", latin) << htmlName;
        QTest::newRow("html, mark wins") << QByteArray("\xef\xbb\xbf" + html("<meta charset=\"iso-8859-1\">", utf8)) << htmlName;
        QTest::newRow("html, entity") << html("", "M&uuml;ller") << htmlName;
        QTest::newRow("markdown") << utf8 << markdownName;
    }
    void encodings()
    {
        QFETCH(QByteArray, data);
        QFETCH(QString, name);
        QCOMPARE(textOf(data, name), QString::fromUtf8("M\xc3\xbcller"));
    }

    void tablesThatMarkdownCannotHoldAreNamed()
    {
        const auto lost = [](const char *table) {
            const Loaded loaded = loadData(QByteArray("<!DOCTYPE html><table border=1>") + table + "</table>", htmlName);
            return lossesIn(*loaded.document, Format::Markdown).filter(QStringLiteral("cells")).size();
        };
        QCOMPARE(lost("<tr><td>a</td><td></td></tr><tr><td>b</td><td>c</td></tr>"), 0);
        QCOMPARE(lost("<tr><td colspan=2>a</td></tr><tr><td>b</td><td>c</td></tr>"), 1);
        QCOMPARE(lost("<tr><td rowspan=2>a</td><td>b</td></tr><tr><td>c</td></tr>"), 1);
        QCOMPARE(lost("<tr><td><p>a</p><p>b</p></td></tr>"), 1);
        QCOMPARE(lost("<tr><td><table><tr><td>a</td></tr></table></td></tr>"), 1);
    }

    void noWordOfATableGetsLostInMarkdown()
    {
        const Loaded loaded = loadData("<!DOCTYPE html><table><tr><th>one<p>two</p></th><th>three</th></tr><tr><td>four"
                                       "<table><tr><td colspan=2>five</td></tr><tr><td>six|</td><td><ul><li>seven</li></ul>"
                                       "<table><tr><td><b>eight</b></td></tr></table></td></tr></table>nine</td><td>ten</td></tr>"
                                       "</table><p>end</p>", htmlName);
        QCOMPARE(QString::fromUtf8(serialise(*loaded.document, Format::Markdown)),
                 QStringLiteral("| **one** **two** | **three** |\n| --- | --- |\n| four five six\\| seven **eight** nine | ten |\n\nend\n"));
    }

    void whatATextCannotHoldIsNamed()
    {
        const auto lost = [](const QByteArray &data, const QString &name) {
            return loadData(data, name).document->file.lostParts.join(QLatin1Char('|'));
        };
        const auto controls = QStringLiteral("control characters");
        const auto invalid = QStringLiteral("characters that are not valid in its encoding");
        const QByteArray text = QByteArray("Gr\xc3\xbc\xc3\x9f" "e, sch\xc3\xb6ner Tag. ").repeated(20);
        for (const QString &name : {textName, markdownName}) {
            QCOMPARE(lost(text, name), QString());
            QCOMPARE(lost(text + "\x01", name), controls);
            QCOMPARE(lost(text + "\x1b[0m", name), controls);
            QCOMPARE(lost(text + "\xe2\x80\xa8" "a", name), controls); // means a new line in a document
            QCOMPARE(lost(text + "\xff" "a", name), invalid);
            QCOMPARE(lost(text + "\xef\xbf\xbd", name), QString()); // was in the file already
        }
        QCOMPARE(lost("<meta charset=utf-8><p>" + text + "\xff</p>", htmlName), invalid);
        // A single wrong byte does not make another encoding of the whole text.
        QVERIFY(textOf(text + "\xff").startsWith(QString::fromUtf8("Gr\xc3\xbc\xc3\x9f" "e")));
        QCOMPARE(textOf("Gr\xfc\xdf" "e"), QString::fromUtf8("Gr\xc3\xbc\xc3\x9f" "e"));
    }

    void windows1252HasMoreThanLatin1()
    {
        QCOMPARE(textOf("\x80 \x84x\x93 \x85"), QString::fromUtf8("\xe2\x82\xac \xe2\x80\x9ex\xe2\x80\x9c \xe2\x80\xa6"));
    }

    void textFilesStayAsTheyAre_data()
    {
        QTest::addColumn<QByteArray>("data");
        QTest::newRow("unix") << QByteArray("a\nb\n");
        QTest::newRow("dos") << QByteArray("a\r\nb\r\n");
        QTest::newRow("mac") << QByteArray("a\rb");
        QTest::newRow("mark") << QByteArray("\xef\xbb\xbf" "a\r\nb");
        QTest::newRow("no end") << QByteArray("a");
        QTest::newRow("empty") << QByteArray("");
        QTest::newRow("empty lines") << QByteArray("\n\n\na\n\n");
        QTest::newRow("blanks") << QByteArray("  a  b\t\n \n");
    }
    void textFilesStayAsTheyAre()
    {
        QFETCH(QByteArray, data);
        const Loaded loaded = loadData(data, textName);
        QVERIFY(loaded.document);
        QVERIFY(!loaded.document->isChanged());
        QCOMPARE(serialise(*loaded.document, Format::Text), data);
    }

    // --- What a file is ---

    void contentDecides()
    {
        const QByteArray data = serialise(*sampleDocument(), Format::Odt);
        const Loaded named = loadData(data, QStringLiteral("/nowhere/a.txt"));
        QVERIFY(named.document);
        QVERIFY(named.document->file.format == Format::Odt);
        const Loaded page = loadData("<!DOCTYPE html><p>x", QStringLiteral("/nowhere/a.odt"));
        QVERIFY(page.document && page.document->file.format == Format::Html);
        QVERIFY(loadData("some text", QStringLiteral("/nowhere/a.conf")).isUnknownText);
        QVERIFY(loadData("some text", QStringLiteral("/nowhere/README")).isUnknownText);
        QVERIFY(!loadData("some text", textName).isUnknownText);
    }

    void binaryFilesAreRefused_data()
    {
        QTest::addColumn<QByteArray>("data");
        QTest::addColumn<QString>("word");
        QTest::newRow("doc") << QByteArray::fromHex("d0cf11e0a1b11ae1").append(QByteArray(600, '\0')) << QStringLiteral("Microsoft");
        QTest::newRow("png") << samplePicture() << QStringLiteral("picture");
        QTest::newRow("pdf") << QByteArray("%PDF-1.4\n") << QStringLiteral("PDF");
        QTest::newRow("elf") << QByteArray("\x7f" "ELF\2\1\1") << QStringLiteral("program");
        QTest::newRow("rtf") << QByteArray("{\\rtf1 x}") << QStringLiteral("RTF");
        QTest::newRow("zeros") << QByteArray(100, '\0') << QStringLiteral("binary");
        ZipWriter zip;
        zip.add(QStringLiteral("word/document.xml"), "<x/>");
        QTest::newRow("docx") << zip.finish() << QStringLiteral("docx");
        ZipWriter sheet;
        sheet.add(QStringLiteral("mimetype"), "application/vnd.oasis.opendocument.spreadsheet", false);
        QTest::newRow("ods") << sheet.finish() << QStringLiteral("not a text");
    }
    void binaryFilesAreRefused()
    {
        QFETCH(QByteArray, data);
        QFETCH(QString, word);
        for (const QString &name : {textName, odtName, htmlName, QStringLiteral("/nowhere/old.doc")}) {
            const QString error = errorOf(data, name);
            QVERIFY2(error.contains(word), qPrintable(name + QStringLiteral(": ") + error));
        }
    }

    // --- Damaged and hostile files ---

    void damagedOdt()
    {
        const QByteArray data = serialise(*sampleDocument(), Format::Odt);
        QVERIFY(!errorOf(QByteArray(), odtName).isEmpty());
        QVERIFY(!errorOf("no zip", odtName).isEmpty());
        // Cut off anywhere, and with single wrong bytes: an error or a document, never a crash.
        for (int i = 1; i < 60; i++)
            QVERIFY(!errorOf(data.left(int(data.size() * i / 60)), odtName).isEmpty());
        int refused = 0;
        for (int i = 0; i < data.size(); i += qMax(1, int(data.size() / 300))) {
            QByteArray wrong = data;
            wrong[i] = char(wrong[i] ^ 0x55);
            refused += !errorOf(wrong, odtName).isEmpty();
        }
        QVERIFY(refused > 50);
        QVERIFY(errorOf(odt("<text:p>a</text:x>"), odtName).contains(QStringLiteral("line")));
    }

    void hostileOdt()
    {
        QElapsedTimer timer;
        timer.start();
        // Entities that grow.
        const QByteArray entities =
            "<!DOCTYPE x [<!ENTITY a \"aaaaaaaaaa\"><!ENTITY b \"&a;&a;&a;&a;&a;&a;&a;&a;&a;&a;\">]>";
        QVERIFY(!errorOf(odt("<text:p>&b;</text:p>", QByteArray(), entities), odtName).isEmpty());
        // Deep nesting.
        QByteArray deep, closing;
        for (int i = 0; i < 50000; i++) {
            deep += "<text:span>";
            closing += "</text:span>";
        }
        QVERIFY(!errorOf(odt("<text:p>" + deep + "x" + closing + "</text:p>"), odtName).isEmpty());
        // Little data that becomes much.
        ZipWriter zip;
        zip.add(QStringLiteral("mimetype"), "application/vnd.oasis.opendocument.text", false);
        zip.add(QStringLiteral("content.xml"), QByteArray(210 * 1000 * 1000, ' '));
        QVERIFY(!errorOf(zip.finish(), odtName).isEmpty());
        // Numbers that ask for much.
        const Loaded many = loadData(
            odt("<text:p>a<text:s text:c=\"2000000000\"/>b</text:p><table:table><table:table-column "
                "table:number-columns-repeated=\"2000000000\"/><table:table-row "
                "table:number-rows-repeated=\"2000000000\"><table:table-cell "
                "table:number-columns-repeated=\"2000000000\" table:number-columns-spanned=\"-7\" "
                "table:number-rows-spanned=\"99999999\"/></table:table-row></table:table>"),
            odtName);
        QVERIFY(!many.document || many.document->characterCount() < 2000000);
        // Many rows with one cell, in a table of many columns.
        QByteArray rows;
        for (int i = 0; i < 90000; i++)
            rows += "<table:table-row><table:table-cell/></table:table-row>";
        QVERIFY(!errorOf(odt("<table:table><table:table-column table:number-columns-repeated=\"500\"/>" +
                             rows + "</table:table>"), odtName).isEmpty());
        // Very many items of a list, for each of which Qt counts those before.
        QVERIFY(!errorOf(odt("<text:list>" + QByteArray("<text:list-item><text:p/></text:list-item>").repeated(30000) +
                             "</text:list>"), odtName).isEmpty());
        QVERIFY2(timer.elapsed() < 60000, qPrintable(QString::number(timer.elapsed())));
    }

    void picturesOfOdtOnlyComeFromTheFile()
    {
        QTemporaryDir directory;
        writeAll(directory.filePath(QStringLiteral("secret.png")), samplePicture());
        for (const QByteArray &link : {QByteArray("../secret.png"), QByteArray("/etc/passwd"),
                                       "file://" + QFile::encodeName(directory.filePath(QStringLiteral("secret.png"))),
                                       QByteArray("http://127.0.0.1:9/x.png")}) {
            const Loaded loaded = loadData(
                odt("<text:p>a<draw:frame svg:width=\"1cm\" svg:height=\"1cm\"><draw:image xlink:href=\"" + link +
                    "\"/></draw:frame></text:p>"),
                directory.filePath(QStringLiteral("a.odt")));
            QVERIFY(loaded.document);
            QVERIFY2(!describe(*loaded.document).contains(QStringLiteral("picture")), link.constData());
            QVERIFY(!loaded.document->file.lostParts.isEmpty());
        }
    }

    void picturesOfHtmlComeFromBesideThePage()
    {
        QTemporaryDir directory;
        const QString sub = directory.filePath(QStringLiteral("page"));
        QVERIFY(QDir().mkpath(sub + QStringLiteral("/img")));
        writeAll(sub + QStringLiteral("/img/good one.png"), samplePicture(30, 20));
        writeAll(directory.filePath(QStringLiteral("outside.png")), samplePicture(31, 21));
        QVERIFY(QFile::link(directory.filePath(QStringLiteral("outside.png")), sub + QStringLiteral("/link.png")));
        const auto pictures = [&](const QByteArray &source) {
            const Loaded loaded = loadData("<p>a<img src=\"" + source + "\">b</p>", sub + QStringLiteral("/a.html"));
            const bool found = plainText(*loaded.document).contains(QChar(QChar::ObjectReplacementCharacter)) ||
                               serialise(*loaded.document, Format::Html).contains("<img");
            return found != loaded.document->file.lostParts.isEmpty() ? -1 : int(found);
        };
        QCOMPARE(pictures("img/good%20one.png"), 1);
        QCOMPARE(pictures("img/good one.png"), 1);
        QCOMPARE(pictures("../outside.png"), 0);
        QCOMPARE(pictures("link.png"), 0);
        QCOMPARE(pictures(QFile::encodeName(directory.filePath(QStringLiteral("outside.png")))), 0);
        QCOMPARE(pictures("http://127.0.0.1:9/x.png"), 0);
        QCOMPARE(pictures("/dev/zero"), 0);
        QCOMPARE(pictures("data:image/png;base64," + samplePicture().toBase64()), 1);
        // A picture is part of the document afterwards.
        const Loaded loaded = loadData("<img src='img/good one.png'>", sub + QStringLiteral("/a.html"));
        QVERIFY(QFile::remove(sub + QStringLiteral("/img/good one.png")));
        QVERIFY(serialise(*loaded.document, Format::Html).contains("data:image/png;base64,"));
    }

    void hostileHtml()
    {
        QVERIFY(!errorOf("<!DOCTYPE html>" + QByteArray("<div><table><tr><td>").repeated(5000), htmlName).isEmpty());
        QVERIFY(!errorOf("<!DOCTYPE html>" + QByteArray("<ul><li>").repeated(20000), htmlName).isEmpty());
        QVERIFY(!errorOf(QByteArray("> ").repeated(20000) + "x", markdownName).isEmpty());
        for (const char *text : {"<", "<!--", "<p", "<p style=\"", "&#xffffffff;", "&#0;", "</table></td>",
                                 "<table><tr><td colspan=999999999 rowspan=999999999>x</table>",
                                 "<p style='font-size:1e30pt;margin-left:1e30px'>x",
                                 "<img width=99999999 height=99999999 src='data:image/png;base64,'>",
                                 "<style>@import url(http://127.0.0.1:9/x);p{color:</style><p>x"}) {
            const Loaded loaded = loadData(text, htmlName);
            if (loaded.document)
                QVERIFY(!serialise(*loaded.document, Format::Odt).isEmpty());
        }
        QElapsedTimer timer;
        timer.start();
        QVERIFY(!errorOf("<!DOCTYPE html><ol>" + QByteArray("<li>a").repeated(40000), htmlName).isEmpty());
        QVERIFY(!errorOf("<!DOCTYPE html>" + QByteArray("<span>").repeated(20000), htmlName).isEmpty());
        QCOMPARE(textOf("<!DOCTYPE html><style>" + QByteArray("p b{color:red}").repeated(50000) + "</style>" +
                        QByteArray("<p>").repeated(2000) + "x", htmlName).trimmed(), QStringLiteral("x"));
        QVERIFY2(timer.elapsed() < 60000, qPrintable(QString::number(timer.elapsed())));
        // Scripts and their addresses do not get into the document.
        const Loaded script = loadData("<script>alert(1)</script><p><a href=\"javascript:alert(1)\">x</a></p>", htmlName);
        QCOMPARE(plainText(*script.document), QStringLiteral("x"));
        QVERIFY(!serialise(*script.document, Format::Html).contains("alert"));
    }

    void htmlNamesWhatIsLost()
    {
        const auto lost = [](const char *html) {
            const Loaded loaded = loadData(QByteArray("<!DOCTYPE html>") + html, htmlName);
            return loaded.document->file.lostParts.join(QLatin1Char('|'));
        };
        QCOMPARE(lost("<p>a <b>b</b> <br>c</p>"), QString());
        QCOMPARE(lost("<p>a</p><script>b()</script>"), QStringLiteral("scripts, forms and embedded objects"));
        QCOMPARE(lost("<p>a</p><!-- b -->"), QStringLiteral("comments"));
        QCOMPARE(lost("<p><a href=\"#b\">a</a></p>"), QStringLiteral("bookmarks"));
        QCOMPARE(lost("<p><a href=\"https://example.org/#b\">a</a></p>"), QString());
        QCOMPARE(lost("<meta name=\"author\" content=\"b\"><p>a</p>"),
                 QStringLiteral("document properties other than the title"));
        QCOMPARE(lost("<ol start=3><li>a</ol>"), QStringLiteral("lists that do not start with 1"));
    }

    void signsInHtml()
    {
        QCOMPARE(textOf("<!DOCTYPE html><p>1 < 2 and 3 <4 <b>fat</b></p><p>end</p>", htmlName),
                 QStringLiteral("1 < 2 and 3 <4 fat\nend"));
        // A link that is a place as well is a link as a whole.
        const Loaded loaded = loadData("<!DOCTYPE html><p><a id=\"x\" href=\"https://example.org\">whole link</a></p>", htmlName);
        QCOMPARE(characterState(cursorAt(*loaded.document, QStringLiteral("link"))).link, QStringLiteral("https://example.org"));
    }

    void htmlOfOthers()
    {
        const Loaded loaded = loadData(
            "<html><head><title>T</title></head><body>plain<h1>Head</h1><p align=center>mid <b>fat</b> "
            "<font size=5>five</font></p><ol><li>one<li>two</ol><p style=\"font-size:20px\">pixel</p></body></html>",
            htmlName);
        const Document &d = *loaded.document;
        QCOMPARE(characterState(cursorAt(d, QStringLiteral("plain"))).size, 12.0);
        QCOMPARE(characterState(cursorAt(d, QStringLiteral("pixel"))).size, 15.0);
        QVERIFY(characterState(cursorAt(d, QStringLiteral("five"))).size > 12);
        QVERIFY(characterState(cursorAt(d, QStringLiteral("fat"))).bold);
        QCOMPARE(paragraphState(cursorAt(d, QStringLiteral("Head"))).style, ParagraphStyle::Heading1);
        QCOMPARE(paragraphState(cursorAt(d, QStringLiteral("mid"))).alignment, Qt::Alignment(Qt::AlignHCenter));
        QVERIFY(paragraphState(cursorAt(d, QStringLiteral("two"))).numbers);
        QCOMPARE(d.metaInformation(QTextDocument::DocumentTitle), QStringLiteral("T"));
    }

    void largeTextIsFast()
    {
        QByteArray data;
        while (data.size() < 5 * 1000 * 1000)
            data += "This is one of many lines of text in a large file, with some more words in it.\n";
        QElapsedTimer timer;
        timer.start();
        const Loaded loaded = loadData(data, textName);
        const qint64 time = timer.elapsed();
        QVERIFY(loaded.document);
        // Usually well below one second; checks with a sanitizer are slower.
        QVERIFY2(time < 15000, qPrintable(QString::number(time)));
        QCOMPARE(int(serialise(*loaded.document, Format::Text).size()), int(data.size()));
    }
};

WORDPROC_TESTS(FormatTests)
#include "test_formats.moc"
