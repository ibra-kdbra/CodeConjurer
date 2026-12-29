// Markdown: a text comes back as it was, whatever it consists of. Marks of others that WordProc does
// not know stay as they are.
#include "editing.h"
#include "storage.h"
#include "support.h"

#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QTextTable>

using namespace wordproc;

namespace {

const auto fileName = QStringLiteral("/nowhere/a.md");

QString writtenAgain(const QByteArray &data)
{
    const Loaded loaded = loadData(data, fileName);
    return loaded.document ? QString::fromUtf8(serialise(*loaded.document, Format::Markdown))
                           : QStringLiteral("error: ") + loaded.error;
}

// The paragraphs with their place in lists; Markdown does not keep how many spaces there are.
QString content(const QTextDocument &document)
{
    QStringList lines;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QTextList *list = block.textList();
        const QString text = block.text().simplified();
        if (text.isEmpty() && !list)
            continue;
        QString line = text;
        if (list)
            line.prepend(QStringLiteral("%1 %2 ").arg(list->format().indent())
                             .arg(isNumbered(list->format().style())
                                      ? QString::number(list->itemNumber(block))
                                      : QStringLiteral("-")));
        lines << QString(block.blockFormat().headingLevel(), QLatin1Char('#')) + line;
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace

class MarkdownTests : public QObject
{
    Q_OBJECT
private slots:
    void whatMarkdownKnowsIsKept()
    {
        const std::unique_ptr<Document> document = sampleDocument();
        const QByteArray data = serialise(*document, Format::Markdown);
        const Loaded loaded = loadData(data, fileName);
        QVERIFY2(loaded.document, qPrintable(loaded.error));
        QCOMPARE(serialise(*loaded.document, Format::Markdown), data);
        const Document &read = *loaded.document;
        QCOMPARE(paragraphState(cursorAt(read, QStringLiteral("The title"))).style, ParagraphStyle::Heading1);
        QVERIFY(characterState(cursorAt(read, QStringLiteral("bold"))).bold);
        QVERIFY(characterState(cursorAt(read, QStringLiteral("italic"))).italic);
        QVERIFY(characterState(cursorAt(read, QStringLiteral("struck"))).strikeOut);
        QVERIFY(paragraphState(cursorAt(read, QStringLiteral("one a"))).bullets);
        QVERIFY(paragraphState(cursorAt(read, QStringLiteral("third"))).numbers);
        QVERIFY(cursorAt(read, QStringLiteral("cell 3")).currentTable());
        QCOMPARE(characterState(cursorAt(read, QStringLiteral("this page"))).link,
                 QStringLiteral("https://example.org/a?b=1&c=\"2\""));
        QVERIFY(!lossesIn(*document, Format::Markdown).isEmpty());
    }

    void signsStayWhatTheyAre()
    {
        for (const char *text : {"* not a list", "# not a heading", "1. not a number", "a_b_c *d* `e`",
                                 "<b>no tag</b> &amp; \\ [x](y)", "- - -", "> no quote",
                                 "+ plus", "a | b", "~~no~~", "***", "https://example.org/a_b_"}) {
            Document document;
            QTextCursor(&document).insertText(QString::fromLatin1(text));
            const Loaded loaded = loadData(serialise(document, Format::Markdown), fileName);
            QVERIFY(loaded.document);
            QCOMPARE(plainText(*loaded.document), QString::fromLatin1(text));
        }
    }

    // Written as WordProc writes it, so that nothing changes when it is read and written.
    void filesStayAsTheyAre_data()
    {
        QTest::addColumn<QString>("text");
        const auto row = [](const char *name, const char *text) {
            QTest::newRow(name) << QString::fromUtf8(text);
        };
        row("empty", "");
        row("marks before a break", "**bold**\\\nnext *line*\\\n~~last~~\n");
        row("break before marks and code", "a\\\n~~b~~\\\n`c`\\\n<https://example.org>\n");
        row("format beside code in a table", "| a | b |\n| --- | --- |\n| **c** `x\\|y` | d |\n");
        row("link in bold text", "**a [b](<https://example.org>) c** d\n");
        row("marks inside of marks", "a **b*c*d** e ***f*** `g`\n");
        row("signs beside marks", "x(**y**) **a!** b\n");
        row("sign before a link", "a\\![b](<https://example.org>)\n");
        row("picture", "![alt \\[x\\] & y](<pic.png> \"the title\")\n");
        row("picture without a text", "a ![](<pic.png>) b\n");
        row("picture twice", "![one](<pic.png>) ![two](<pic.png>)\n");
        row("picture with a link", "[![one](<pic.png>)](<https://example.org>)\n");
        row("link with a title", "[link](<https://example.org/> \"say \\\"hi\\\"\")\n");
        row("short address", "<https://example.org/a_b>\n");
        row("address that is no link", "[https\\://a.example](<https://b.example>)\n");
        row("paragraphs of an item", "1. one\n\n   second\n\n2. two\n");
        row("lists in lists", "- a\n  - b\n    1. c\n    2. d\n- e\n");
        row("numbered list first", "1. a\n   - b\n     1. c\n");
        row("empty items", "-\n- a\n-\n");
        row("two lists", "- a\n\n+ b\n\n1. c\n\n1) d\n");
        row("boxes", "- [ ] open\n- [x] done\n");
        row("code", "```python\nif a < b:\n\tprint(\"*\")\n```\n\n```\nother\n```\n");
        row("fences in code", "````\n```\ninside\n```\n````\n");
        row("code in an item", "- a\n\n  ```\n  code\n    more\n  ```\n\n- b\n");
        row("quotation", "> one\n>\n> two\n\nbetween\n\n> > deep\n");
        row("quotation in an item", "- a\n\n  > quoted\n\n- b\n");
        row("HTML", "text <kbd>Ctrl</kbd> more <!-- note -->\n");
        row("footnote", "note[^1] here\n\n[^1]: The note\n");
        row("data at the start", "---\ntitle: x\ntags: [a, b]\n---\n\n# Head\n");
        row("alignment of columns", "| a | b | c |\n| --- | :---: | ---: |\n| 1 | 2 | 3 |\n");
        row("bar in a table", "| a\\|b | `x\\|y` |\n| --- | --- |\n| 1 | 2 |\n");
        row("table behind a list", "- a\n\n| b |\n| --- |\n| c |\n");
        row("rule", "a\n\n- - -\n\nb\n");
        row("tab", "a\tb\n");
        row("no lists", "\\- a\n\n1\\. b\n\n\\+ c\n");
        row("entities", "\\&amp; \\&copy;\n");
        row("words of other scripts", "\u4f60\u597d **\u4e16\u754c** \U0001f600\n");
    }
    void filesStayAsTheyAre()
    {
        QFETCH(QString, text);
        const Loaded loaded = loadData(text.toUtf8(), fileName);
        QVERIFY2(loaded.document, qPrintable(loaded.error));
        QCOMPARE(QString::fromUtf8(serialise(*loaded.document, Format::Markdown)), text);
        QCOMPARE(loaded.document->file.lostParts, QStringList());
        QVERIFY(!loaded.document->isUndoAvailable());
    }

    // Written differently by others, but with the same meaning.
    void otherWaysToWrite_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("written");
        const auto row = [](const char *name, const char *text, const char *written) {
            QTest::newRow(name) << QString::fromUtf8(text) << QString::fromUtf8(written);
        };
        row("break with spaces", "a  \nb\n", "a\\\nb\n");
        row("one paragraph in lines", "a\nb\n", "a b\n");
        row("underlined heading", "Head\n====\n\nSub\n---\n", "# Head\n\n## Sub\n");
        row("address elsewhere", "[a][b]\n\n[b]: https://example.org\n", "[a](<https://example.org>)\n");
        row("code by spaces", "a\n\n\tall:\n\t\tcc\n", "a\n\n```\nall:\n\tcc\n```\n");
        row("text below the mark", "1.\n   a\n2. b\n", "1. a\n2. b\n");
        row("long rule", "a\n\n" "----------------------------------------------------------------------"
            "----------------------------------------------------------------------\n\nb\n", "a\n\n- - -\n\nb\n");
        row("underscores", "_a_ __b__ ___c___\n", "*a* **b *c***\n");
    }
    void otherWaysToWrite()
    {
        QFETCH(QString, text);
        QFETCH(QString, written);
        QCOMPARE(writtenAgain(text.toUtf8()), written);
        QCOMPARE(writtenAgain(written.toUtf8()), written);
    }

    void whatCannotBeKeptIsNamed()
    {
        const auto lost = [](const char *text) {
            return loadData(text, fileName).document->file.lostParts.size();
        };
        QCOMPARE(int(lost("3. a\n4. b\n")), 1);
        QCOMPARE(int(lost("a\n\n[b]: https://example.org\n")), 1);
        QCOMPARE(int(lost("[b]\n\n[b]: https://example.org\n")), 0);
    }

    void picturesAreNamesOfFiles()
    {
        QTemporaryDir directory;
        const QString name = directory.filePath(QStringLiteral("a.md"));
        writeAll(directory.filePath(QStringLiteral("pic.png")), samplePicture());
        writeAll(name, "![alt](<pic.png>)\n");
        const Loaded loaded = loadFile(name);
        QVERIFY(loaded.document);
        // The picture itself is read, so that another format can hold it; here its name is enough.
        QVERIFY(lossesIn(*loaded.document, Format::Markdown).isEmpty());
        QVERIFY(lossesIn(*loaded.document, Format::Odt).isEmpty());
        QCOMPARE(serialise(*loaded.document, Format::Markdown), readAll(name));
        const Loaded odt = loadData(serialise(*loaded.document, Format::Odt), QStringLiteral("/nowhere/a.odt"));
        QVERIFY(describe(*odt.document).contains(QStringLiteral("picture")));
        // One that is not there keeps its name too, but another format would lose it.
        const Loaded missing = loadData("![alt](<gone.png>)\n", fileName);
        QCOMPARE(serialise(*missing.document, Format::Markdown), QByteArray("![alt](<gone.png>)\n"));
        QVERIFY(lossesIn(*missing.document, Format::Markdown).isEmpty());
        QCOMPARE(int(lossesIn(*missing.document, Format::Odt).size()), 1);
        // A picture without a file cannot be written.
        Document inserted;
        QTextImageFormat image;
        image.setName(inserted.addPicture(samplePicture()));
        QTextCursor(&inserted).insertImage(image);
        QVERIFY(!lossesIn(inserted, Format::Markdown).isEmpty());
    }

    void dataAtTheStartIsOnlyData()
    {
        const Loaded loaded = loadData("---\ntitle: x\n---\n\ntext\n", fileName);
        QCOMPARE(plainText(*loaded.document), QStringLiteral("text"));
        QVERIFY(!lossesIn(*loaded.document, Format::Odt).isEmpty());
        QVERIFY(lossesIn(*loaded.document, Format::Markdown).isEmpty());
        // Between two rules there can be a text.
        QCOMPARE(plainText(*loadData("---\n\nSome text\n\n---\n", fileName).document).trimmed(),
                 QStringLiteral("Some text"));
    }

    // Documents of all kinds of paragraphs, with the signs that mean something in Markdown.
    void anyTextComesBack()
    {
        const QStringList words = QString::fromUtf8(
            "word * a_b 1. - # x<y &amp; \\ ` [z] (q) ! ~~ \u00e9 a|b 2) + = http: <b> *** __ end. "
            "\U0001f600 > -- | ww. m@").split(QLatin1Char(' ')) << QStringLiteral("\t") << QStringLiteral("  ");
        for (int seed = 0; seed < 300; seed++) {
            QRandomGenerator random{quint32(seed)};
            const auto below = [&](int n) { return int(random.bounded(n)); };
            Document document;
            QTextCursor cursor(&document);
            const auto fill = [&] {
                const bool heading = cursor.blockFormat().headingLevel() > 0;
                for (int pieces = 1 + below(5); pieces > 0; pieces--) {
                    QTextCharFormat f = styleCharFormat(cursor.blockFormat());
                    if (below(6) == 0)
                        f.merge(linkFormat(QStringLiteral("https://example.org/%1").arg(below(3))));
                    if (!heading && below(4) == 0)
                        f.setFontWeight(QFont::Bold);
                    if (below(4) == 0)
                        f.setFontItalic(true);
                    if (below(6) == 0)
                        f.setFontStrikeOut(true);
                    QString text;
                    for (int i = 1 + below(3); i > 0; i--) {
                        text += words[below(int(words.size()))];
                        if (below(2))
                            text += QLatin1Char(' ');
                    }
                    cursor.insertText(text, f);
                }
            };
            const int paragraphs = 1 + below(8);
            for (int i = 0, level = 0; i < paragraphs; i++) {
                if (i > 0)
                    cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
                const int kind = below(5);
                if (kind == 0) {
                    setParagraphStyle(cursor, below(2) ? ParagraphStyle::Heading1 : ParagraphStyle::Heading3);
                    fill();
                } else if (kind == 1) {
                    QTextTable *table = insertTable(cursor, 1 + below(3), 1 + below(3));
                    for (int cell = 0; cell < table->rows() * table->columns(); cell++) {
                        cursor = table->cellAt(cell / table->columns(), cell % table->columns()).firstCursorPosition();
                        fill();
                    }
                    cursor.setPosition(table->lastPosition() + 1);
                } else if (kind < 4) {
                    for (int items = 1 + below(4), first = items; items > 0; items--) {
                        if (items != first)
                            cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
                        toggleList(cursor, below(2));
                        level = items == first ? 0 : qMin(below(3), level + 1);
                        changeIndent(cursor, level);
                        if (below(5))
                            fill();
                    }
                } else {
                    fill();
                }
            }
            const QByteArray data = serialise(document, Format::Markdown);
            const Loaded loaded = loadData(data, fileName);
            QVERIFY(loaded.document);
            QVERIFY2(content(*loaded.document) == content(document),
                     qPrintable(QStringLiteral("%1:\n%2\n---\n%3\n---\n%4")
                                    .arg(seed).arg(content(document), content(*loaded.document),
                                                   QString::fromUtf8(data))));
        }
    }

    void largeAndHostileFiles()
    {
        QElapsedTimer timer;
        timer.start();
        QVERIFY(loadData(QByteArray("**bold** ").repeated(20000), fileName).document);
        QVERIFY(loadData(QByteArray("a  \n").repeated(20000), fileName).document);
        QVERIFY(loadData(QByteArray("# a\n\n").repeated(20000), fileName).document);
        QVERIFY(loadData(QByteArray("![a](b.png) ").repeated(5000), fileName).document);
        QVERIFY(loadData(QByteArray("<a\n").repeated(20000), fileName).document);
        QVERIFY(loadData(QByteArray("[").repeated(5000), fileName).document);
        QVERIFY(!loadData(QByteArray("1. a\n").repeated(40000), fileName).document);
        QVERIFY(!loadData(QByteArray("> ").repeated(20000) + "x", fileName).document);
        QVERIFY(!loadData(QByteArray(maxParagraphs + 10, '\n'), fileName).document);
        // A few seconds; checks with a sanitizer are slower.
        QVERIFY2(timer.elapsed() < 60000, qPrintable(QString::number(timer.elapsed())));
    }
};

WORDPROC_TESTS(MarkdownTests)
#include "test_markdown.moc"
