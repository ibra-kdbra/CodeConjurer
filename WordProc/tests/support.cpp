#include "support.h"

#include "editing.h"

#include <QApplication>
#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QTextFrame>
#include <QTextTable>

namespace wordproc {

namespace {

QString describeLetters(const QTextCharFormat &f, const QStringList &without)
{
    QStringList out;
    const auto add = [&](const char *name, const QString &value) {
        if (!without.contains(QLatin1String(name)))
            out << value;
    };
    add("font", fontFamily(f));
    add("size", QString::number(fontSize(f)));
    if (f.fontWeight() >= QFont::DemiBold)
        out << QStringLiteral("bold");
    if (f.fontItalic())
        out << QStringLiteral("italic");
    if (f.fontUnderline())
        add("underline", QStringLiteral("underline"));
    if (f.fontStrikeOut())
        out << QStringLiteral("strike");
    if (f.verticalAlignment() == QTextCharFormat::AlignSuperScript)
        add("script", QStringLiteral("super"));
    if (f.verticalAlignment() == QTextCharFormat::AlignSubScript)
        add("script", QStringLiteral("sub"));
    if (f.foreground().style() != Qt::NoBrush)
        add("color", f.foreground().color().name());
    if (f.background().style() != Qt::NoBrush)
        add("color", QStringLiteral("on ") + f.background().color().name());
    if (f.isAnchor())
        out << QStringLiteral("link ") + f.anchorHref();
    if (f.isImageFormat())
        out << QStringLiteral("picture %1x%2")
                   .arg(qRound(f.toImageFormat().width()))
                   .arg(qRound(f.toImageFormat().height()));
    out.removeAll(QString());
    return out.join(QLatin1Char(' '));
}

QString millimetres(double pixels)
{
    return QString::number(qRound(pixels / pixelsPerCm * 100) / 10.0);
}

void describeParts(QTextFrame::iterator it, const QString &indent, const QStringList &without,
                   QHash<const QTextList *, int> &lists, QStringList &out)
{
    for (; !it.atEnd(); ++it) {
        if (const auto *table = qobject_cast<const QTextTable *>(it.currentFrame())) {
            const QTextTableFormat f = table->format();
            QString widths;
            for (const QTextLength &l : f.columnWidthConstraints())
                widths += QStringLiteral(" %1").arg(qRound(l.rawValue()));
            QString line = QStringLiteral("%1TABLE %2x%3").arg(indent).arg(table->rows()).arg(table->columns());
            if (!without.contains(QLatin1String("table")))
                line += QStringLiteral(" border %1 %2 padding %3 width %4 header %5 columns%6")
                            .arg(qRound(f.border()))
                            .arg(f.borderBrush().color().name())
                            .arg(qRound(f.cellPadding()))
                            .arg(qRound(f.width().rawValue()))
                            .arg(f.headerRowCount())
                            .arg(widths);
            out << line;
            for (int r = 0; r < table->rows(); r++)
                for (int c = 0; c < table->columns(); c++) {
                    const QTextTableCell cell = table->cellAt(r, c);
                    if (cell.row() != r || cell.column() != c)
                        continue;
                    QString text = QStringLiteral("%1 CELL %2,%3 %4x%5").arg(indent).arg(r).arg(c).arg(cell.rowSpan()).arg(cell.columnSpan());
                    if (cell.format().background().style() != Qt::NoBrush &&
                        !without.contains(QLatin1String("table")))
                        text += QStringLiteral(" on ") + cell.format().background().color().name();
                    out << text;
                    describeParts(cell.begin(), indent + QStringLiteral("  "), without, lists, out);
                }
            continue;
        }
        const QTextBlock block = it.currentBlock();
        if (!block.isValid())
            continue;
        auto after = it;
        ++after;
        if (!after.atEnd() && after.currentFrame() && isHiddenBeforeTable(block))
            continue; // not shown
        const QTextBlockFormat b = block.blockFormat();
        QStringList line;
        static const char *const styles[] = {"text", "title", "h1", "h2", "h3", "h+"};
        QString style = QLatin1String(styles[int(styleOf(b))]);
        if (without.contains(QLatin1String("title")) && style == QLatin1String("title"))
            style = QStringLiteral("h1");
        line << style;
        if (!without.contains(QLatin1String("paragraph"))) {
            const int a = int(b.alignment() & Qt::AlignHorizontal_Mask);
            line << (a == Qt::AlignRight ? QStringLiteral("right") : a == Qt::AlignHCenter ? QStringLiteral("center") : a == Qt::AlignJustify ? QStringLiteral("justify") : QStringLiteral("left"));
            line << QStringLiteral("m%1/%2/%3/%4").arg(millimetres(b.leftMargin()), millimetres(b.rightMargin()), millimetres(b.topMargin()), millimetres(b.bottomMargin()));
            if (b.indent())
                line << QStringLiteral("steps %1").arg(b.indent());
            if (b.textIndent() != 0)
                line << QStringLiteral("indent ") + millimetres(b.textIndent());
            if (lineSpacing(b) != 1)
                line << QStringLiteral("spacing %1").arg(lineSpacing(b));
            if (b.background().style() != Qt::NoBrush)
                line << QStringLiteral("on ") + b.background().color().name();
            if (b.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore)
                line << QStringLiteral("page");
            if (b.layoutDirection() == Qt::RightToLeft)
                line << QStringLiteral("rtl");
        }
        if (b.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth))
            line << QStringLiteral("rule");
        if (const QTextList *list = block.textList()) {
            if (!lists.contains(list))
                lists.insert(list, int(lists.size()) + 1);
            line << QStringLiteral("list %1 style %2 level %3 item %4")
                        .arg(lists.value(list))
                        .arg(int(list->format().style()))
                        .arg(list->format().indent())
                        .arg(list->itemNumber(block) + 1);
        }
        QString text = indent + QStringLiteral("P(%1) ").arg(line.join(QLatin1Char(' ')));
        for (auto p = block.begin(); !p.atEnd(); ++p)
            text += QStringLiteral("[%1](%2)").arg(p.fragment().text(), describeLetters(p.fragment().charFormat(), without));
        if (block.length() == 1)
            text += QStringLiteral("empty (%1)").arg(describeLetters(formatOfEmpty(block), without));
        out << text.replace(QChar(QChar::LineSeparator), QLatin1Char('|'));
    }
}

} // namespace

QString describe(const QTextDocument &document, const QStringList &without)
{
    QStringList out;
    QHash<const QTextList *, int> lists;
    describeParts(document.rootFrame()->begin(), QString(), without, lists, out);
    return out.join(QLatin1Char('\n'));
}

QByteArray samplePicture(int width, int height, const QColor &color)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(color);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

std::unique_ptr<Document> sampleDocument()
{
    auto document = std::make_unique<Document>();
    QTextCursor cursor(document.get());
    QTextCharFormat plain;
    const auto styled = [&](const std::function<void(QTextCharFormat &)> &change, const char *text) {
        QTextCharFormat f = plain;
        change(f);
        cursor.insertText(QString::fromUtf8(text), f);
    };
    const auto block = [&](ParagraphStyle style = ParagraphStyle::Text) {
        const QTextBlockFormat b = styleBlockFormat(style);
        plain = styleCharFormat(b);
        cursor.insertBlock(b, plain);
        cursor.setCharFormat(plain);
        if (cursor.currentList())
            cursor.currentList()->remove(cursor.block());
    };

    document->setMetaInformation(QTextDocument::DocumentTitle, QStringLiteral("Sample <1> & \"2\""));
    cursor.setBlockFormat(styleBlockFormat(ParagraphStyle::Title));
    plain = styleCharFormat(cursor.blockFormat());
    cursor.insertText(QStringLiteral("The title"), plain);
    block(ParagraphStyle::Heading1);
    cursor.insertText(QStringLiteral("First "), plain);
    styled([](QTextCharFormat &f) { f.clearProperty(QTextFormat::FontWeight); f.setFontItalic(true); }, "heading");
    block();
    cursor.insertText(QStringLiteral("Plain, "), plain);
    styled([](QTextCharFormat &f) { f.setFontWeight(QFont::Bold); }, "bold");
    styled([](QTextCharFormat &f) { f.setFontItalic(true); }, " italic");
    styled([](QTextCharFormat &f) { f.setFontUnderline(true); }, " underlined");
    styled([](QTextCharFormat &f) { f.setFontStrikeOut(true); }, " struck");
    styled([](QTextCharFormat &f) { f.setFontUnderline(true); f.setFontStrikeOut(true); }, " both");
    styled([](QTextCharFormat &f) { f.setVerticalAlignment(QTextCharFormat::AlignSuperScript); }, "up");
    styled([](QTextCharFormat &f) { f.setVerticalAlignment(QTextCharFormat::AlignSubScript); }, "down");
    styled([](QTextCharFormat &f) { f.setForeground(QColor(200, 30, 40)); }, " red");
    styled([](QTextCharFormat &f) { f.setBackground(QColor(255, 255, 0)); }, " marked");
    styled([](QTextCharFormat &f) { f.setFontPointSize(36.5); }, " large");
    styled([](QTextCharFormat &f) { setFontFamilies(f, {QStringLiteral("Liberation Serif")}); }, " serif");
    block();
    cursor.insertText(QString::fromUtf8("  Two  spaces,\ta tab, <tag> & \"quotes\" \xc3\xa4\xc3\xb6\xc3\xbc \xe6\xbc\xa2\xe5\xad\x97 \xf0\x9f\x98\x80 "), plain);
    cursor.insertText(QString(QChar(QChar::LineSeparator)) + QStringLiteral("second line "), plain);
    for (const auto alignment : {Qt::AlignRight, Qt::AlignHCenter, Qt::AlignJustify}) {
        block();
        QTextBlockFormat f;
        f.setAlignment(alignment);
        f.setLeftMargin(2 * pixelsPerCm);
        f.setLineHeight(alignment == Qt::AlignJustify ? 150 : 115, QTextBlockFormat::ProportionalHeight);
        cursor.mergeBlockFormat(f);
        cursor.insertText(QStringLiteral("Aligned text"), plain);
    }
    block();
    block(); // two empty paragraphs
    QTextCharFormat large;
    large.setFontPointSize(30);
    cursor.setBlockCharFormat(large);
    block();
    cursor.insertText(QStringLiteral("See "), plain);
    setLink(cursor, QStringLiteral("https://example.org/a?b=1&c=\"2\""), QStringLiteral("this page"));
    cursor.insertText(QStringLiteral("."), plain);

    const auto item = [&](const char *text, bool numbered, int level) {
        block();
        cursor.insertText(QString::fromUtf8(text), plain);
        toggleList(cursor, numbered);
        for (int i = 1; i < level; i++)
            changeIndent(cursor, 1);
    };
    item("one", false, 1);
    item("one a", false, 2);
    item("one b", false, 2);
    item("two", false, 1);
    block();
    cursor.insertText(QStringLiteral("Between the lists"), plain);
    item("first", true, 1);
    item("second", true, 1);
    item("deep", true, 3);
    item("third", true, 1);
    block();
    cursor.insertText(QStringLiteral("A picture: "), plain);
    QTextImageFormat image;
    image.setName(document->addPicture(samplePicture()));
    image.setWidth(60);
    image.setHeight(40);
    cursor.insertImage(image);
    block();
    QTextTable *table = insertTable(cursor, 3, 3);
    table->mergeCells(0, 0, 1, 2);
    table->mergeCells(1, 2, 2, 1);
    int n = 0;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            if (table->cellAt(r, c).row() == r && table->cellAt(r, c).column() == c) {
                QTextCharFormat f;
                f.setFontItalic(true);
                n++;
                table->cellAt(r, c).firstCursorPosition().insertText(
                    QStringLiteral("cell %1").arg(n), n % 2 ? QTextCharFormat() : f);
            }
    cursor = QTextCursor(document.get());
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(QStringLiteral("The end"), QTextCharFormat());
    PageSetup page;
    page.paper = QSizeF(210, 148);
    page.margins = QMarginsF(10, 15, 20, 25);
    page.pageNumbers = true;
    document->setPageSetup(page);
    return document;
}

QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(cannot be read)");
}

void writeAll(const QString &path, const QByteArray &data)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    QCOMPARE(file.write(data), data.size());
}

QTextCursor cursorAt(const Document &document, const QString &text)
{
    QTextCursor cursor = document.find(text, 0, QTextDocument::FindCaseSensitively);
    if (cursor.isNull())
        qWarning("text not found: %s", qPrintable(text));
    return cursor;
}

bool hasProgram(const QString &name)
{
    return !QStandardPaths::findExecutable(name).isEmpty();
}

QByteArray outputOf(const QString &program, const QStringList &arguments, int *status,
                    const QString &directory)
{
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    if (!directory.isEmpty())
        process.setWorkingDirectory(directory);
    process.start(program, arguments);
    process.waitForFinished(120000);
    if (status)
        *status = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    return process.readAll();
}

int runTests(int argc, char **argv, const std::function<QObject *()> &make)
{
    QTemporaryDir home;
    if (!home.isValid())
        return 1;
    const auto directory = [&](const char *variable, const char *name) {
        const QString path = home.path() + QLatin1String(name);
        QDir().mkpath(path);
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv(variable, QFile::encodeName(path));
    };
    directory("HOME", "/home");
    directory("XDG_CONFIG_HOME", "/config");
    directory("XDG_DATA_HOME", "/data");
    directory("XDG_CACHE_HOME", "/cache");
    directory("XDG_RUNTIME_DIR", "/run");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("LC_ALL", "C.UTF-8");
    qunsetenv("QT_STYLE_OVERRIDE");
    qunsetenv("QT_SCALE_FACTOR");
    QApplication app(argc, argv);
    const std::unique_ptr<QObject> tests(make());
    return QTest::qExec(tests.get(), argc, argv);
}

} // namespace wordproc
