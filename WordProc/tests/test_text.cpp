// Editing, searching, names, languages and pages: everything that needs neither files nor windows.
#include "editing.h"
#include "encoding.h"
#include "format.h"
#include "i18n.h"
#include "names.h"
#include "pages.h"
#include "search.h"
#include "support.h"

#include <QDirIterator>
#include <QElapsedTimer>
#include <QPainter>
#include <QRegularExpression>
#include <QTextTable>

using namespace wordproc;

namespace {

QTextCursor selection(QTextDocument &document, int start, int end)
{
    QTextCursor cursor(&document);
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    return cursor;
}

QStringList matches(const QString &text, const QString &search, bool caseSensitive = false,
                    bool words = false, bool expression = false)
{
    QTextDocument document(text);
    QStringList found;
    for (const Match &m : Searcher({search, caseSensitive, words, expression}).all(document))
        found << selection(document, m.start, m.end).selectedText();
    return found;
}

QString replaced(const QString &text, const QString &search, const QString &by, int *count = nullptr,
                 bool expression = false)
{
    QTextDocument document(text);
    const int n = replaceAll(document, Searcher({search, false, false, expression}), by);
    if (count)
        *count = n;
    return document.toPlainText();
}

// Texts of the program as they are written in its source.
QSet<QString> sourceTexts()
{
    static const QString literal = QString::fromLatin1(R"("(?:[^"\\]|\\.)*"(?:\s*"(?:[^"\\]|\\.)*")*)");
    static const QRegularExpression call(
        QString::fromLatin1(R"((?:\bi18n\(\s*|QT_TRANSLATE_NOOP\(\s*"WordProc"\s*,\s*)()") + literal +
        QLatin1Char(')'));
    static const QRegularExpression piece(QString::fromLatin1(R"x("((?:[^"\\]|\\.)*)")x"));
    QSet<QString> texts;
    QDirIterator it(QStringLiteral(WORDPROC_SOURCES), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString source = QString::fromUtf8(readAll(it.next()));
        auto calls = call.globalMatch(source);
        while (calls.hasNext()) {
            QString text;
            auto pieces = piece.globalMatch(calls.next().captured(1));
            while (pieces.hasNext())
                text += pieces.next().captured(1);
            text.replace(QStringLiteral("\\\""), QStringLiteral("\""));
            text.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
            if (!text.isEmpty())
                texts << text;
        }
    }
    return texts;
}

QStringList placeholders(const QString &text)
{
    static const QRegularExpression expression(QStringLiteral("%(n|[0-9]+)"));
    QStringList found;
    auto it = expression.globalMatch(text);
    while (it.hasNext())
        found << it.next().captured();
    found.sort();
    return found;
}

} // namespace

class TextTests : public QObject
{
    Q_OBJECT
private slots:
    // --- Characters and paragraphs ---

    void charactersOfASelection()
    {
        Document document;
        QTextCursor cursor(&document);
        cursor.insertText(QStringLiteral("hello world"));
        document.setUnchanged();
        cursor = selection(document, 0, 5);
        QTextCharFormat bold;
        bold.setFontWeight(QFont::Bold);
        mergeCharacterFormat(cursor, bold);
        QVERIFY(characterState(cursor).bold);
        QVERIFY(!characterState(selection(document, 6, 11)).bold);
        document.undo();
        QVERIFY(!characterState(selection(document, 0, 5)).bold);
        QVERIFY(!document.isChanged()); // back at the saved state
    }

    void differentSizesAreShownAsNone()
    {
        Document document;
        QTextCursor cursor(&document);
        QTextCharFormat big;
        big.setFontPointSize(30);
        setFontFamilies(big, {QStringLiteral("Some Font")});
        cursor.insertText(QStringLiteral("Big"), big);
        cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
        cursor.insertText(QStringLiteral("small"), QTextCharFormat());
        const CharacterState both = characterState(selection(document, 1, 9));
        QCOMPARE(both.size, 0.0);
        QCOMPARE(both.family, QString());
        QCOMPARE(characterState(selection(document, 0, 3)).size, 30.0);
        QCOMPARE(characterState(selection(document, 4, 9)).size, 12.0);
        QCOMPARE(characterState(selection(document, 4, 9)).family, defaultFont().family());
    }

    void clearingFormatsKeepsTheStyle()
    {
        Document document;
        QTextCursor cursor(&document);
        cursor.insertText(QStringLiteral("A heading"));
        setParagraphStyle(cursor, ParagraphStyle::Heading1);
        const CharacterState heading = characterState(selection(document, 0, 9));
        QVERIFY(heading.bold && heading.size > 12);
        cursor = selection(document, 2, 9);
        QTextCharFormat format;
        format.setFontItalic(true);
        format.setFontPointSize(8);
        format.setForeground(QColor(Qt::red));
        mergeCharacterFormat(cursor, format);
        clearCharacterFormat(cursor);
        const CharacterState cleared = characterState(selection(document, 2, 9));
        QCOMPARE(cleared.size, heading.size);
        QVERIFY(cleared.bold && !cleared.italic && !cleared.color.isValid());
    }

    void stylesChangeWholeParagraphsAndComeBack()
    {
        Document document;
        QTextCursor cursor(&document);
        cursor.insertText(QStringLiteral("one\ntwo\nthree"));
        for (const auto style : {ParagraphStyle::Title, ParagraphStyle::Heading1,
                                 ParagraphStyle::Heading2, ParagraphStyle::Heading3}) {
            const QString before = describe(document);
            setParagraphStyle(selection(document, 1, 5), style);
            document.undo();
            QCOMPARE(describe(document), before);
            document.redo();
            QCOMPARE(paragraphState(selection(document, 0, 0)).style, style);
            QCOMPARE(paragraphState(selection(document, 4, 4)).style, style);
            QCOMPARE(paragraphState(selection(document, 9, 9)).style, ParagraphStyle::Text);
        }
        setParagraphStyle(selection(document, 0, 13), ParagraphStyle::Text);
        const CharacterState state = characterState(selection(document, 0, 13));
        QCOMPARE(state.size, 12.0);
        QVERIFY(!state.bold);
    }

    void listsLevelsAndSteps()
    {
        Document document;
        QTextCursor cursor(&document);
        cursor.insertText(QStringLiteral("a\nb\nc"));
        toggleList(selection(document, 0, 5), true);
        QCOMPARE(document.findBlockByNumber(2).textList()->itemText(document.findBlockByNumber(2)),
                 QStringLiteral("3."));
        changeIndent(selection(document, 2, 2), 1);
        QCOMPARE(document.findBlockByNumber(1).textList()->format().indent(), 2);
        QCOMPARE(document.findBlockByNumber(2).textList(), document.findBlockByNumber(0).textList());
        changeIndent(selection(document, 2, 2), -1);
        QCOMPARE(document.findBlockByNumber(1).textList(), document.findBlockByNumber(0).textList());
        toggleList(selection(document, 0, 5), false);
        QVERIFY(paragraphState(selection(document, 0, 5)).bullets);
        toggleList(selection(document, 0, 5), false);
        QVERIFY(!document.firstBlock().textList());
        QCOMPARE(document.firstBlock().blockFormat().leftMargin(), 0.0);
        changeIndent(selection(document, 0, 0), 1);
        QVERIFY(qAbs(document.firstBlock().blockFormat().leftMargin() - pixelsPerCm) < 0.01);
        changeIndent(selection(document, 0, 0), -5);
        QCOMPARE(document.firstBlock().blockFormat().leftMargin(), 0.0);
    }

    void lineSpacingFollows()
    {
        Document document;
        QTextCursor cursor(&document);
        cursor.insertText(QStringLiteral("a\nb"));
        for (const double factor : {1.15, 1.5, 2.0, 1.0}) {
            setLineSpacing(selection(document, 0, 3), factor);
            QCOMPARE(paragraphState(selection(document, 2, 2)).lineSpacing, factor);
        }
    }

    void links()
    {
        Document document;
        QTextCursor cursor(&document);
        cursor.insertText(QStringLiteral("See here."));
        cursor = selection(document, 4, 8);
        setLink(cursor, QStringLiteral("https://example.org/"));
        QCOMPARE(characterState(selection(document, 4, 8)).link, QStringLiteral("https://example.org/"));
        QCOMPARE(characterState(selection(document, 0, 3)).link, QString());
        cursor = selection(document, 4, 8);
        setLink(cursor, QString());
        const CharacterState state = characterState(selection(document, 4, 8));
        QVERIFY(state.link.isEmpty() && !state.underline && !state.color.isValid());
        QCOMPARE(document.toPlainText(), QStringLiteral("See here."));
        QVERIFY(isSafeLink(QStringLiteral("mailto:a@example.org")));
        QVERIFY(!isSafeLink(QStringLiteral("javascript:alert(1)")));
        QVERIFY(!isSafeLink(QStringLiteral(" JavaScript:alert(1)")));
    }

    void pageBreaks()
    {
        Document document;
        QTextCursor cursor(&document);
        cursor.insertText(QStringLiteral("first"));
        QCOMPARE(Pages(document).count(), 1);
        insertPageBreak(cursor);
        cursor.insertText(QStringLiteral("second"));
        QCOMPARE(Pages(document).count(), 2);
    }

    void copyingKeepsEverythingAndIsIndependent()
    {
        const std::unique_ptr<Document> document = sampleDocument();
        const QString before = describe(*document);
        const std::unique_ptr<Document> copy = document->copy();
        QCOMPARE(describe(*copy), before);
        QVERIFY(copy->pageSetup() == document->pageSetup());
        QTextCursor(copy.get()).insertText(QStringLiteral("x"));
        QCOMPARE(describe(*document), before);
        const QTextCursor cursor = cursorAt(*document, QStringLiteral("bold"));
        QCOMPARE(document->copy(&cursor)->toPlainText(), QStringLiteral("bold"));
    }

    // --- Search ---

    void searchTable()
    {
        const QString text = QStringLiteral("Art, artist, ART");
        QCOMPARE(matches(text, QStringLiteral("art")).size(), 3);
        QCOMPARE(matches(text, QStringLiteral("art"), true).size(), 1);
        QCOMPARE(matches(text, QStringLiteral("art"), false, true).size(), 2);
        int count = 0;
        QCOMPARE(replaced(QStringLiteral("aaaa"), QStringLiteral("aa"), QStringLiteral("a"), &count),
                 QStringLiteral("aa"));
        QCOMPARE(count, 2);
        const QString street = QString::fromUtf8("Stra\xc3\x9f" "e, stra\xc3\x9f" "e");
        QCOMPARE(matches(street, QStringLiteral("STRASSE")).size(), 0);
        QCOMPARE(matches(street, QString::fromUtf8("STRA\xc3\x9f" "E")).size(), 2);
        QCOMPARE(matches(QString::fromUtf8("\xc3\x84pfel"), QString::fromUtf8("\xc3\xa4PFEL")).size(), 1);
    }

    void searchIsLiteralUnlessItIsAnExpression()
    {
        QCOMPARE(matches(QStringLiteral("a.b axb"), QStringLiteral("a.b")),
                 QStringList(QStringLiteral("a.b")));
        QCOMPARE(matches(QStringLiteral("a.b axb"), QStringLiteral("a.b"), false, false, true).size(), 2);
        QVERIFY(!Searcher({QStringLiteral("(a"), false, false, true}).error().isEmpty());
        QVERIFY(Searcher({QStringLiteral("(a"), false, false, false}).error().isEmpty());
        QVERIFY(!Searcher({QString(), false, false, false}).error().isEmpty());
        // Expressions that try endlessly many ways give up, and say so.
        const QTextDocument slow(QString(5000, QLatin1Char('a')));
        const Searcher endless({QStringLiteral("(a|aa)+[bc]"), false, false, true});
        QVERIFY(endless.error().isEmpty());
        QCOMPARE(int(endless.all(slow).size()), 0);
        QVERIFY(!endless.error().isEmpty());
        // Matches without any characters are none.
        QCOMPARE(matches(QStringLiteral("abc"), QStringLiteral("x*"), false, false, true).size(), 0);
        QCOMPARE(matches(QStringLiteral("abc"), QStringLiteral("$"), false, false, true).size(), 0);
    }

    void replacingWithAnExpression()
    {
        QCOMPARE(replaced(QStringLiteral("2024-05-17"), QString::fromLatin1(R"((\d+)-(\d+)-(\d+))"),
                          QString::fromLatin1(R"(\3.\2.\1)"), nullptr, true),
                 QStringLiteral("17.05.2024"));
        QCOMPARE(replaced(QStringLiteral("a"), QStringLiteral("a"), QString::fromLatin1(R"(\1\\)")),
                 QString::fromLatin1(R"(\1\\)"));
    }

    void replacingKeepsFormatsAndIsOneStep()
    {
        Document document;
        QTextCursor cursor(&document);
        QTextCharFormat bold;
        bold.setFontWeight(QFont::Bold);
        cursor.insertText(QStringLiteral("red "), bold);
        cursor.insertText(QStringLiteral("red red"), QTextCharFormat());
        const QString before = describe(document);
        QCOMPARE(replaceAll(document, Searcher({QStringLiteral("red"), false, false, false}),
                            QStringLiteral("reddish")), 3);
        QCOMPARE(document.toPlainText(), QStringLiteral("reddish reddish reddish"));
        QVERIFY(characterState(selection(document, 0, 7)).bold);
        QVERIFY(!characterState(selection(document, 8, 15)).bold);
        document.undo();
        QCOMPARE(describe(document), before);
        // Only between two positions.
        QCOMPARE(replaceAll(document, Searcher({QStringLiteral("red"), false, false, false}),
                            QStringLiteral("x"), {{4, 11}}), 2);
        QCOMPARE(document.toPlainText(), QStringLiteral("red x x"));
    }

    void replacingStopsWithoutAChange()
    {
        QTextDocument document(QStringLiteral("aab\n") + QString(5000, QLatin1Char('a')));
        const QString before = document.toPlainText();
        const Searcher searcher({QStringLiteral("(a|aa)+[bc]"), false, false, true});
        QCOMPARE(replaceAll(document, searcher, QStringLiteral("x")), 0);
        QVERIFY(!searcher.error().isEmpty());
        QCOMPARE(document.toPlainText(), before);
    }

    void manyMatchesInOneParagraphAreFast()
    {
        QTextDocument document(QStringLiteral("a ").repeated(100000));
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(int(Searcher({QStringLiteral("a"), false, true, false}).all(document).size()), 100000);
        // Usually a tenth of a second; checks with a sanitizer are slower.
        QVERIFY2(timer.elapsed() < 10000, qPrintable(QString::number(timer.elapsed())));
    }

    // A selection of cells is a rectangle; the cells between the first and the last do not belong to it.
    void selectionsOfCells()
    {
        Document document;
        QTextCursor cursor(&document);
        QTextTable *table = insertTable(cursor, 3, 3);
        for (int i = 0; i < 9; i++)
            table->cellAt(i / 3, i % 3).firstCursorPosition().insertText(QStringLiteral("x%1").arg(i));
        cursor = table->cellAt(0, 0).firstCursorPosition();
        cursor.setPosition(table->cellAt(1, 1).lastPosition(), QTextCursor::KeepAnchor);
        const auto rows = [&] {
            QStringList texts;
            for (int i = 0; i < 9; i++) {
                const QTextTableCell cell = table->cellAt(i / 3, i % 3);
                const QTextCursor text = cell.firstCursorPosition();
                texts << text.block().text() + (characterState(selection(document, text.position(), cell.lastPosition())).bold
                                                    ? QStringLiteral("*") : QString());
            }
            return texts.join(QLatin1Char(' '));
        };
        QCOMPARE(int(selectedRanges(cursor).size()), 4);
        QCOMPARE(countWords(selectedText(cursor)), 4);
        QCOMPARE(replaceAll(document, Searcher({QStringLiteral("x"), false, false, false}),
                            QStringLiteral("y"), selectedRanges(cursor)), 4);
        QCOMPARE(rows(), QStringLiteral("y0 y1 x2 y3 y4 x5 x6 x7 x8"));
        QTextCharFormat bold;
        bold.setFontWeight(QFont::Bold);
        mergeCharacterFormat(cursor, bold);
        QCOMPARE(rows(), QStringLiteral("y0* y1* x2 y3* y4* x5 x6 x7 x8"));
        clearCharacterFormat(cursor);
        QCOMPARE(rows(), QStringLiteral("y0 y1 x2 y3 y4 x5 x6 x7 x8"));
        setParagraphStyle(cursor, ParagraphStyle::Heading2);
        QCOMPARE(paragraphState(cursorAt(document, QStringLiteral("y4"))).style, ParagraphStyle::Heading2);
        QCOMPARE(paragraphState(cursorAt(document, QStringLiteral("x2"))).style, ParagraphStyle::Text);
        toggleList(cursor, false);
        QVERIFY(paragraphState(cursorAt(document, QStringLiteral("y3"))).bullets);
        QVERIFY(!paragraphState(cursorAt(document, QStringLiteral("x2"))).bullets);
    }

    void nextAndPrevious()
    {
        QTextDocument document(QStringLiteral("ab ab\nab"));
        const Searcher searcher({QStringLiteral("ab"), false, false, false});
        QCOMPARE(searcher.next(document, 0)->start, 0);
        QCOMPARE(searcher.next(document, 1)->start, 3);
        QCOMPARE(searcher.next(document, 5)->start, 6);
        QVERIFY(!searcher.next(document, 7));
        QCOMPARE(searcher.previous(document, 8)->start, 6);
        QCOMPARE(searcher.previous(document, 6)->start, 3);
        QCOMPARE(searcher.previous(document, 3)->start, 0);
        QVERIFY(!searcher.previous(document, 1));
        QVERIFY(!Searcher({QStringLiteral("b\na"), false, false, false}).next(document, 0));
    }

    void words()
    {
        QCOMPARE(countWords(QString()), 0);
        QCOMPARE(countWords(QStringLiteral(" - ")), 0);
        QCOMPARE(countWords(QStringLiteral("One, two\nthree")), 3);
        QCOMPARE(countWords(QString::fromUtf8("don't se\xc3\xb1or 3.5 e-mail")), 4);
        QCOMPARE(countWords(QStringLiteral("end.Start 1,2.")), 3);
    }

    // --- Names ---

    void namesOfFiles_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<int>("format");
        QTest::addColumn<QString>("file");
        const auto row = [](const char *typed, Format format, const char *file) {
            QTest::newRow(typed) << QString::fromLatin1(typed) << int(format) << QString::fromLatin1(file);
        };
        row("letter", Format::Odt, "letter.odt");
        row("letter.ODT", Format::Odt, "letter.ODT");
        row("page.htm", Format::Html, "page.htm");
        row("v1.2", Format::Odt, "v1.2.odt");
        row("notes.txt", Format::Html, "notes.txt.html");
        row("page.html", Format::Html, "page.html");
        row("a.markdown", Format::Markdown, "a.markdown");
        row("/x.odt/letter", Format::Odt, "/x.odt/letter.odt");
        row(".odt", Format::Odt, ".odt.odt");
        row("end.", Format::Text, "end..txt");
    }
    void namesOfFiles()
    {
        QFETCH(QString, typed);
        QFETCH(int, format);
        QTEST(withExtension(typed, Format(format)), "file");
    }

    void namesOfExports()
    {
        QCOMPARE(exportName(QStringLiteral("/a/page.html"), Format::Html), QStringLiteral("/a/page.html"));
        QCOMPARE(exportName(QStringLiteral("/a/letter.odt"), Format::Pdf), QStringLiteral("/a/letter.pdf"));
        QCOMPARE(exportName(QStringLiteral("/a/v1.2"), Format::Pdf), QStringLiteral("/a/v1.2.pdf"));
        QCOMPARE(formatKey(Format::Odt), QStringLiteral("odt"));
        QVERIFY(formatFilter(Format::Html).contains(QStringLiteral("*.html *.htm")));
    }

    void shownNames()
    {
        QCOMPARE(forMenu(shownName(QStringLiteral("R&D.txt"))), QStringLiteral("R&&D.txt"));
        QCOMPARE(shownName(QStringLiteral("a\nb")), QStringLiteral("a") + QChar(0xfffd) + QStringLiteral("b"));
        QCOMPARE(shownName(QStringLiteral("a") + QChar(0x202e) + QStringLiteral("txt.exe")),
                 QStringLiteral("a") + QChar(0xfffd) + QStringLiteral("txt.exe"));
        const QString longName = QString(300, QLatin1Char('x')) + QStringLiteral(".odt");
        const QString shown = shownName(longName);
        QVERIFY(shown.size() <= 60 && shown.endsWith(QStringLiteral(".odt")) && shown.contains(QChar(0x2026)));
        QCOMPARE(shownPath(longName), longName);
        // No half characters.
        QString faces;
        for (int i = 0; i < 100; i++)
            faces += QString::fromUtf8("\xf0\x9f\x98\x80");
        QVERIFY(QString::fromUtf8(shownName(faces).toUtf8()) == shownName(faces));
        QVERIFY(!shownName(faces).contains(QChar(0xfffd)));
        QCOMPARE(forTitle(QStringLiteral("a[*].txt")), QStringLiteral("a[*][*].txt"));
    }

    // --- Languages ---

    void languagesAreComplete_data()
    {
        QTest::addColumn<QString>("code");
        for (const QString &code : languageCodes())
            QTest::newRow(qPrintable(code)) << code;
    }
    void languagesAreComplete()
    {
        QFETCH(QString, code);
        Translation translation;
        QVERIFY(translation.load(code));
        QCOMPARE(translation.language(), code);
        const QSet<QString> texts = sourceTexts();
        QVERIFY2(texts.size() > 200, "the texts in the source were not found");
        const QHash<QString, QStringList> &entries = translation.entries();
        for (const QString &text : texts) {
            const bool number = text.contains(QStringLiteral("%n"));
            if (code == QLatin1String("en") && !number)
                continue;
            QVERIFY2(entries.contains(text), qPrintable(text));
            const QStringList forms = entries.value(text);
            QCOMPARE(int(forms.size()), number ? 2 : 1);
            for (const QString &form : forms) {
                QVERIFY2(!form.trimmed().isEmpty(), qPrintable(text));
                QVERIFY2(placeholders(form) == placeholders(text), qPrintable(form));
                QVERIFY2(form.endsWith(QStringLiteral("...")) == text.endsWith(QStringLiteral("...")),
                         qPrintable(form));
                QVERIFY2(!form.contains(QLatin1Char('&')), qPrintable(form));
            }
        }
        for (auto it = entries.begin(); it != entries.end(); ++it)
            QVERIFY2(texts.contains(it.key()), qPrintable(QStringLiteral("not used: ") + it.key()));
        // Nothing unfinished.
        QFile file(QStringLiteral(":/translations/%1.ts").arg(code));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("unfinished"));
        QVERIFY(!languageName(code).isEmpty());
    }

    void numbersAndUnknownLanguages()
    {
        Translation translation;
        QVERIFY(!translation.load(QStringLiteral("xx")));
        QVERIFY(!translation.load(QStringLiteral("../de")));
        const auto text = [&](const char *code, int n) {
            translation.load(QString::fromLatin1(code));
            QCoreApplication::installTranslator(&translation);
            const QString result = i18n("%n word(s)", n);
            QCoreApplication::removeTranslator(&translation);
            return result;
        };
        QCOMPARE(text("en", 1), QStringLiteral("1 word"));
        QCOMPARE(text("en", 0), QStringLiteral("0 words"));
        QCOMPARE(text("de", 2), QString::fromUtf8("2 W\xc3\xb6rter"));
        QCOMPARE(text("fr", 0), QStringLiteral("0 mot"));
        QCOMPARE(text("fr", 2), QStringLiteral("2 mots"));
    }

    // --- Pages ---

    void pagesFindPositions()
    {
        Document document;
        QTextCursor cursor(&document);
        for (int i = 1; i <= 200; i++)
            cursor.insertText(QStringLiteral("Line %1\n").arg(i));
        const QString before = describe(document);
        document.setUnchanged();
        const Pages pages(document);
        QVERIFY(pages.count() > 2);
        QCOMPARE(pages.firstPosition(1), 0);
        QCOMPARE(pages.pageOf(0), 1);
        for (int page = 2; page <= pages.count(); page++) {
            const int position = pages.firstPosition(page);
            QCOMPARE(pages.pageOf(position), page);
            QCOMPARE(pages.pageOf(position - 1), page - 1);
        }
        QCOMPARE(describe(document), before);
        QVERIFY(!document.isChanged());
    }

    void pageSetupIsUsed()
    {
        // The area with ink on the page, in millimetres.
        const auto ink = [](const Document &document) {
            const Pages pages(document);
            const double scale = 96, unit = 25.4 / scale;
            QImage image((pages.setup().paper / unit).toSize(), QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter painter(&image);
            pages.paint(painter, 1, scale);
            painter.end();
            QRect area;
            for (int y = 0; y < image.height(); y++)
                for (int x = 0; x < image.width(); x++)
                    if (qGray(image.pixel(x, y)) < 128)
                        area |= QRect(x, y, 1, 1);
            return QRectF(area.x() * unit, area.y() * unit, area.width() * unit, area.height() * unit);
        };
        Document document;
        QTextCursor cursor(&document);
        cursor.insertText(QStringLiteral("HHHHHHHH ").repeated(60));
        PageSetup page;
        page.paper = QSizeF(210, 297);
        page.margins = QMarginsF(30, 40, 50, 20);
        document.setPageSetup(page);
        QVERIFY(document.isChanged());
        const QRectF portrait = ink(document);
        QVERIFY2(qAbs(portrait.left() - 30) < 1, qPrintable(QString::number(portrait.left())));
        QVERIFY2(portrait.top() > 40 && portrait.top() < 43, qPrintable(QString::number(portrait.top())));
        QVERIFY2(portrait.right() < 160.5 && portrait.right() > 130, qPrintable(QString::number(portrait.right())));
        page.paper.transpose();
        document.setPageSetup(page);
        QVERIFY(ink(document).right() > 200);
        // An indented paragraph is moved by the real length.
        QTextBlockFormat format;
        format.setLeftMargin(2 * pixelsPerCm);
        cursor.mergeBlockFormat(format);
        QVERIFY(qAbs(ink(document).left() - 50) < 1);
        // Margins that leave no place are corrected.
        page.margins = QMarginsF(300, 300, 300, 300);
        document.setPageSetup(page);
        const PageSetup used = document.pageSetup();
        QVERIFY(used.margins.left() + used.margins.right() < used.paper.width());
        QVERIFY(Pages(document).count() < 1000);
    }

    void pageNumbers()
    {
        Document document;
        PageSetup page = PageSetup::usual();
        const auto pixels = [&] {
            const Pages pages(document);
            QImage image(400, 600, QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter painter(&image);
            pages.paint(painter, 1, 45);
            painter.end();
            int n = 0;
            for (int y = 0; y < image.height(); y++)
                for (int x = 0; x < image.width(); x++)
                    n += qGray(image.pixel(x, y)) < 200;
            return n;
        };
        QCOMPARE(pixels(), 0);
        page.pageNumbers = true;
        document.setPageSetup(page);
        QVERIFY(pixels() > 0);
    }
};

WORDPROC_TESTS(TextTests)
#include "test_text.moc"
