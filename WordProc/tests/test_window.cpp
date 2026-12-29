// The main window as a user sees it, on a display that does not exist. All questions of the program
// are answered by FakeDialogs, except where the real windows are the subject.
#include "editing.h"
#include "mainwindow.h"
#include "names.h"
#include "preview.h"
#include "searchbar.h"
#include "sizebox.h"
#include "storage.h"
#include "support.h"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFontComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMenuBar>
#include <QTextList>
#include <QMimeData>
#include <QPrinter>
#include <QPushButton>
#include <QSpinBox>
#include <QStatusBar>
#include <QTextTable>
#include <QToolBar>
#include <QToolButton>

#include <cmath>

using namespace wordproc;

namespace {

class FakeDialogs : public Dialogs
{
public:
    QStringList log;      // everything that was shown
    QList<int> answers;   // for ask(); without one the last button is chosen
    Changes changes = Changes::Cancel;
    QList<bool> chosen;   // which documents to save; empty: all
    QStringList names;    // the documents of the last question
    std::function<void()> whileAsking; // something else that happens during this question
    QStringList files;
    std::optional<Target> target;
    QString suggested;    // what saveFile() offered
    QString picture;
    QColor colour;
    std::optional<Link> link;
    Link linkBefore;
    std::optional<QPair<int, int>> table;
    std::optional<Place> place;
    std::optional<PageSetup> page;
    bool printerExists = false;
    std::function<bool(QPrinter &)> printer;
    PreviewResult previewResult = PreviewResult::Closed;
    QList<QPair<QString, QString>> rows;

    int count(const char *kind) const
    {
        return int(log.filter(QRegularExpression(QLatin1Char('^') + QLatin1String(kind))).size());
    }

    void inform(QWidget *, const QString &text) override { log << QStringLiteral("inform ") + text; }
    void warn(QWidget *, const QString &text) override { log << QStringLiteral("warn ") + text; }
    int ask(QWidget *, const QString &text, const QStringList &buttons) override
    {
        log << QStringLiteral("ask ") + text;
        return answers.isEmpty() ? int(buttons.size()) - 1 : answers.takeFirst();
    }
    Changes askChanges(QWidget *, const QStringList &changed, QList<bool> &save) override
    {
        log << QStringLiteral("changes ") + changed.join(QLatin1Char(' '));
        names = changed;
        save = chosen;
        if (whileAsking)
            whileAsking();
        return changes;
    }
    QStringList openFiles(QWidget *, const QString &) override
    {
        log << QStringLiteral("open");
        return files;
    }
    std::optional<Target> saveFile(QWidget *, const QString &, const QString &path, const QList<Format> &,
                                   Format) override
    {
        log << QStringLiteral("save");
        suggested = path;
        const std::optional<Target> once = target;
        target.reset(); // the program may ask again
        return once;
    }
    QString openPicture(QWidget *, const QString &) override
    {
        log << QStringLiteral("picture");
        return picture;
    }
    QColor askColour(QWidget *, const QColor &, const QString &) override
    {
        log << QStringLiteral("colour");
        return colour;
    }
    std::optional<Link> askLink(QWidget *, const Link &now) override
    {
        log << QStringLiteral("link");
        linkBefore = now;
        return link;
    }
    std::optional<QPair<int, int>> askTable(QWidget *) override
    {
        log << QStringLiteral("table");
        return table;
    }
    std::optional<Place> askPlace(QWidget *, int paragraphs, int pages) override
    {
        log << QStringLiteral("place %1 %2").arg(paragraphs).arg(pages);
        return place;
    }
    std::optional<PageSetup> askPageSetup(QWidget *, const PageSetup &) override
    {
        log << QStringLiteral("page");
        return page;
    }
    bool havePrinter() override { return printerExists; }
    bool askPrinter(QWidget *, QPrinter &p, int, bool) override
    {
        log << QStringLiteral("printer");
        return printer && printer(p);
    }
    PreviewResult preview(QWidget *, const Pages &pages, const QString &) override
    {
        log << QStringLiteral("preview %1").arg(pages.count());
        return previewResult;
    }
    void showTable(QWidget *, const QString &title, const QList<QPair<QString, QString>> &shown) override
    {
        log << QStringLiteral("shown ") + title;
        rows = shown;
    }
    void about(QWidget *, const QString &text) override { log << QStringLiteral("about ") + text; }
    void aboutQt(QWidget *) override { log << QStringLiteral("about Qt"); }
};

Appearance &appearance()
{
    static Appearance only; // it remembers how the system looked before the first test
    return only;
}

// A running program.
struct Session {
    QTemporaryDir directory;
    Settings settings{directory.filePath(QStringLiteral("settings.ini"))};
    Translation translation;
    FakeDialogs dialogs;
    Recovery recovery{directory.filePath(QStringLiteral("recovery"))};
    MainWindow window{{settings, translation, appearance(), dialogs, recovery}};

    Session()
    {
        window.setLanguage(QStringLiteral("en"));
        window.useSettings();
        window.show();
        window.activateWindow();
        QCoreApplication::processEvents();
    }

    QString path(const QString &name) const { return directory.filePath(name); }
    QString file(const QString &name, const QByteArray &content) const
    {
        writeAll(path(name), content);
        return path(name);
    }
    QAction *action(const char *name) const
    {
        QAction *found = window.findChild<QAction *>(QLatin1String(name));
        if (!found)
            qFatal("no action %s", name);
        return found;
    }
    void trigger(const char *name) const
    {
        QVERIFY2(action(name)->isEnabled(), name);
        action(name)->trigger();
        QCoreApplication::processEvents();
    }
    Editor *editor() const { return window.current()->editor(); }
    Document &document() const { return window.current()->document(); }
    void type(const QString &text) const { QTest::keyClicks(editor(), text); }
    void select(int start, int end) const
    {
        QTextCursor cursor = editor()->textCursor();
        cursor.setPosition(start);
        cursor.setPosition(end, QTextCursor::KeepAnchor);
        editor()->setTextCursor(cursor);
    }
    QString title() const { return window.titleOf(window.current()); }
    SizeBox *size() const { return window.findChild<SizeBox *>(); }
    QLineEdit *sizeField() const { return size()->findChild<QLineEdit *>(); }
    QStringList windowMenu() const
    {
        QStringList entries;
        for (QAction *a : window.findChild<QMenu *>(QStringLiteral("window"))->actions())
            if (a->objectName().isEmpty() && !a->isSeparator())
                entries << a->text().mid(a->text().indexOf(QStringLiteral("  ")) + 2);
        return entries;
    }
};

// A document in which every entry of the menus can do something.
void prepare(const Session &s)
{
    s.window.findChild<QAction *>(QStringLiteral("file.new"))->trigger();
    s.window.findChild<QAction *>(QStringLiteral("file.new"))->trigger();
    s.type(QStringLiteral("before the table"));
    QTextCursor cursor = s.editor()->textCursor();
    QTextTable *table = insertTable(cursor, 3, 3);
    cursor = table->cellAt(1, 1).firstCursorPosition();
    s.editor()->setTextCursor(cursor);
    s.type(QStringLiteral("some words"));
    s.type(QStringLiteral("x"));
    s.editor()->undo();
    cursor = s.editor()->textCursor();
    if (!cursor.currentTable())
        cursor = table->cellAt(1, 1).firstCursorPosition();
    cursor.insertText(QStringLiteral("other words"));
    s.editor()->document()->undo();
    cursor = cursorAt(s.document(), QStringLiteral("before"));
    QTextCharFormat format;
    format.setFontItalic(true);
    format.setForeground(QColor(Qt::blue));
    cursor.mergeCharFormat(format);
    changeIndent(cursor, 2);
}

double brightness(const QColor &c)
{
    const auto part = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * part(c.redF()) + 0.7152 * part(c.greenF()) + 0.0722 * part(c.blueF());
}

double contrast(const QIcon &icon, const QColor &background)
{
    const QImage image = icon.pixmap(QSize(20, 20)).toImage().convertToFormat(QImage::Format_ARGB32);
    double best = 1;
    for (int y = 0; y < image.height(); y++)
        for (int x = 0; x < image.width(); x++) {
            const QColor c = image.pixelColor(x, y);
            if (c.alpha() < 200)
                continue;
            const double a = brightness(c) + 0.05, b = brightness(background) + 0.05;
            best = qMax(best, qMax(a, b) / qMin(a, b));
        }
    return best;
}

qint64 residentMemory()
{
    return readAll(QStringLiteral("/proc/self/statm")).split(' ').value(1).toLongLong() * 4096;
}

#if defined(__SANITIZE_ADDRESS__)
constexpr bool sanitized = true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
constexpr bool sanitized = true;
#else
constexpr bool sanitized = false;
#endif
#else
constexpr bool sanitized = false;
#endif

} // namespace

class WindowTests : public QObject
{
    Q_OBJECT
private slots:
    void cleanup() { failWriting = nullptr; }

    // --- Documents and files ---

    void newDocumentsAreNotChanged()
    {
        Session s;
        QVERIFY(!s.window.current());
        s.trigger("file.new");
        QCOMPARE(s.title(), QStringLiteral("Untitled"));
        QVERIFY(!s.window.current()->isChanged());
        s.type(QStringLiteral("a"));
        QCOMPARE(s.title(), QStringLiteral("Untitled*"));
        s.trigger("edit.undo");
        QCOMPARE(s.title(), QStringLiteral("Untitled"));
        s.trigger("file.new");
        QCOMPARE(s.windowMenu(), QStringList({QStringLiteral("(1) Untitled"), QStringLiteral("(2) Untitled")}));
        s.trigger("file.close");
        QVERIFY(s.dialogs.log.isEmpty());
        QCOMPARE(s.windowMenu(), QStringList(QStringLiteral("Untitled")));
    }

    void saveAsWritesTextAndFormats()
    {
        Session s;
        s.trigger("file.new");
        s.trigger("format.bold");
        s.type(QStringLiteral("fat"));
        s.dialogs.target = Dialogs::Target{s.path(QStringLiteral("a")), Format::Odt};
        s.trigger("file.save"); // without a name this is the same as "Save as"
        QVERIFY(s.dialogs.suggested.endsWith(QStringLiteral("/Untitled.odt")));
        QCOMPARE(s.title(), QStringLiteral("a.odt"));
        QVERIFY(s.window.statusBar()->currentMessage().contains(QStringLiteral("a.odt")));
        const Loaded loaded = loadFile(s.path(QStringLiteral("a.odt")));
        QVERIFY(characterState(cursorAt(*loaded.document, QStringLiteral("fat"))).bold);
        // The next time nothing is asked.
        s.type(QStringLiteral(" x"));
        s.dialogs.log.clear();
        s.trigger("file.save");
        QVERIFY(s.dialogs.log.isEmpty());
        QCOMPARE(loadFile(s.path(QStringLiteral("a.odt"))).document->toPlainText(), QStringLiteral("fat x"));
        QCOMPARE(s.settings.recentFiles(), QStringList(s.path(QStringLiteral("a.odt"))));
    }

    void saveAsAsksBeforeReplacing()
    {
        Session s;
        s.file(QStringLiteral("one.odt"), "precious");
        s.trigger("file.new");
        s.type(QStringLiteral("text"));
        s.dialogs.target = Dialogs::Target{s.path(QStringLiteral("one")), Format::Odt};
        s.trigger("file.saveAs"); // no, and then no other name
        QCOMPARE(s.dialogs.count("ask"), 1);
        QCOMPARE(s.dialogs.count("save"), 2);
        QCOMPARE(readAll(s.path(QStringLiteral("one.odt"))), QByteArray("precious"));
        QCOMPARE(s.title(), QStringLiteral("Untitled*"));
        s.dialogs.target = Dialogs::Target{s.path(QStringLiteral("one")), Format::Odt};
        s.dialogs.answers = {0};
        s.trigger("file.saveAs");
        QVERIFY(readAll(s.path(QStringLiteral("one.odt"))).startsWith("PK"));
        QCOMPARE(s.title(), QStringLiteral("one.odt"));
    }

    void saveAsNeverReplacesAnOpenDocument()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "a")});
        s.trigger("file.new");
        s.type(QStringLiteral("text"));
        s.dialogs.target = Dialogs::Target{s.path(QStringLiteral("a.txt")), Format::Text};
        s.trigger("file.saveAs");
        QCOMPARE(s.dialogs.count("warn"), 1);
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("a"));
        s.dialogs.target = Dialogs::Target{s.path(QStringLiteral("a.txt")), Format::Text};
        s.trigger("file.export.txt");
        QCOMPARE(s.dialogs.count("warn"), 2);
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("a"));
    }

    void errorsOfWritingAreShown()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "old")});
        s.type(QStringLiteral("new "));
        failWriting = [](const char *step) { return qstrcmp(step, "write") == 0; };
        s.trigger("file.save");
        QCOMPARE(s.dialogs.count("warn"), 1);
        QVERIFY(s.dialogs.log.last().contains(s.path(QStringLiteral("a.txt"))));
        QVERIFY(s.dialogs.log.last().contains(QStringLiteral("No space")));
        QCOMPARE(s.title(), QStringLiteral("a.txt*"));
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("old"));
        // Closing with "Save" does not close either.
        s.dialogs.changes = Dialogs::Changes::Save;
        s.trigger("file.close");
        QVERIFY(s.window.current());
        // A failed "Save as" leaves the old name.
        s.dialogs.target = Dialogs::Target{s.path(QStringLiteral("b")), Format::Odt};
        s.trigger("file.saveAs");
        QCOMPARE(s.title(), QStringLiteral("a.txt*"));
        QVERIFY(s.document().file.format == Format::Text);
        failWriting = nullptr;
        s.trigger("file.save");
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("new old"));
        QCOMPARE(s.title(), QStringLiteral("a.txt"));
    }

    void formatsThatLoseSomethingAskOnce()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "plain")});
        s.type(QStringLiteral("x"));
        s.trigger("file.save");
        QVERIFY(s.dialogs.log.isEmpty()); // nothing is lost
        s.trigger("edit.selectAll");
        s.trigger("format.bold");
        s.trigger("file.save"); // cancel
        QCOMPARE(s.dialogs.count("ask"), 1);
        QVERIFY(s.dialogs.log.last().contains(QStringLiteral("bold")));
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("xplain"));
        s.dialogs.answers = {1};
        s.dialogs.target = Dialogs::Target{s.path(QStringLiteral("a")), Format::Odt};
        s.trigger("file.save");
        QVERIFY(s.dialogs.suggested.endsWith(QStringLiteral("a.odt")));
        QCOMPARE(s.title(), QStringLiteral("a.odt"));
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("xplain"));
        // Keeping the format is asked once.
        s.window.openFiles({s.path(QStringLiteral("a.txt"))});
        s.trigger("edit.selectAll");
        s.trigger("format.bold");
        s.dialogs.answers = {0};
        s.dialogs.log.clear();
        s.trigger("file.save");
        s.type(QStringLiteral("y"));
        s.trigger("file.save");
        QCOMPARE(s.dialogs.count("ask"), 1);
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("y"));
    }

    void filesChangedByOthers()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "old")});
        s.type(QStringLiteral("x"));
        s.file(QStringLiteral("a.txt"), "other");
        s.trigger("file.save");
        QCOMPARE(s.dialogs.count("ask"), 1);
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("other"));
        s.dialogs.target = Dialogs::Target{s.path(QStringLiteral("a.txt")), Format::Text};
        s.trigger("file.saveAs"); // the same question
        QCOMPARE(s.dialogs.count("ask"), 2);
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("other"));
        s.dialogs.answers = {0};
        s.trigger("file.save");
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("xold"));
    }

    void partsThatWereNotReadAreNamed()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.html"), "<p>a<img src=\"http://127.0.0.1:9/x.png\"></p>")});
        QCOMPARE(s.dialogs.count("inform"), 1);
        QVERIFY(!s.window.current()->isChanged());
        s.type(QStringLiteral("x"));
        s.trigger("file.save");
        QCOMPARE(s.dialogs.count("ask"), 1);
        QVERIFY(readAll(s.path(QStringLiteral("a.html"))).contains("127.0.0.1"));
        s.dialogs.answers = {0};
        s.trigger("file.save");
        s.type(QStringLiteral("y"));
        s.trigger("file.save"); // now nothing is left to be lost
        QCOMPARE(s.dialogs.count("ask"), 2);
        QVERIFY(readAll(s.path(QStringLiteral("a.html"))).contains("yxa") ||
                readAll(s.path(QStringLiteral("a.html"))).contains("xya"));
    }

    void exportsKeepNameAndState()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("page.html"), "<h1>Head</h1><p>text</p>")});
        s.type(QStringLiteral("x"));
        for (const char *format : {"odt", "txt", "md", "pdf", "html"}) {
            const Format f = *formatFromKey(QString::fromLatin1(format));
            const QString name = QStringLiteral("copy.") + QString::fromLatin1(format);
            s.dialogs.target = Dialogs::Target{s.path(name), f};
            s.trigger(QByteArray("file.export.").append(format).constData());
            QCOMPARE(QFileInfo(s.dialogs.suggested).fileName(), QStringLiteral("page.") + QString::fromLatin1(format));
            QVERIFY2(QFileInfo(s.path(name)).size() > 0, format);
            QCOMPARE(s.title(), QStringLiteral("page.html*"));
        }
        QCOMPARE(readAll(s.path(QStringLiteral("copy.txt"))), QByteArray("xHead\ntext"));
        QVERIFY(readAll(s.path(QStringLiteral("page.html"))).startsWith("<h1>"));
        QVERIFY(!QFileInfo::exists(s.path(QStringLiteral("copy.html.html"))));
    }

    void failedFilesAreNamedTogether()
    {
        Session s;
        s.window.openFiles({s.path(QStringLiteral("no1.txt")), s.file(QStringLiteral("good.txt"), "x"),
                            s.file(QStringLiteral("old.doc"), QByteArray::fromHex("d0cf11e0a1b11ae1")),
                            s.directory.path()});
        QCOMPARE(s.dialogs.log.size(), 1);
        const QString message = s.dialogs.log.first();
        QVERIFY(message.contains(QStringLiteral("no1.txt")) && message.contains(QStringLiteral("old.doc")) &&
                message.contains(QStringLiteral("directory")));
        QCOMPARE(s.windowMenu(), QStringList(QStringLiteral("good.txt")));
        QCOMPARE(int(s.window.documents().size()), 1);
    }

    void openFilesComeToTheFront()
    {
        Session s;
        const QString name = s.file(QStringLiteral("a.txt"), "a");
        QVERIFY(QFile::link(name, s.path(QStringLiteral("link.txt"))));
        s.window.openFiles({name, s.file(QStringLiteral("b.txt"), "b")});
        QCOMPARE(s.title(), QStringLiteral("b.txt"));
        s.window.openFiles({s.directory.path() + QStringLiteral("/./a.txt")});
        QCOMPARE(s.title(), QStringLiteral("a.txt"));
        s.window.openFiles({s.path(QStringLiteral("b.txt"))});
        s.window.openFiles({s.path(QStringLiteral("link.txt"))});
        QCOMPARE(s.title(), QStringLiteral("a.txt"));
        QCOMPARE(int(s.window.documents().size()), 2);
    }

    void unknownExtensionsAreAsked()
    {
        Session s;
        const QString name = s.file(QStringLiteral("a.conf"), "a = 1");
        s.window.openFiles({name});
        QCOMPARE(s.dialogs.count("ask"), 1);
        QVERIFY(!s.window.current());
        s.dialogs.answers = {0};
        s.window.openFiles({name});
        QCOMPARE(s.document().toPlainText(), QStringLiteral("a = 1"));
    }

    void namesThatDoNotExistYet()
    {
        Session s;
        s.window.openFiles({s.path(QStringLiteral("new.txt")), s.path(QStringLiteral("letter"))}, true);
        QVERIFY(s.dialogs.log.isEmpty());
        QCOMPARE(s.windowMenu(), QStringList({QStringLiteral("new.txt"), QStringLiteral("letter")}));
        QVERIFY(!QFileInfo::exists(s.path(QStringLiteral("letter"))));
        s.type(QStringLiteral("x"));
        s.trigger("file.save");
        QCOMPARE(readAll(s.path(QStringLiteral("letter"))), QByteArray("x"));
    }

    void recentFiles()
    {
        Session s;
        QVERIFY(!s.action("file.recent.clear")->isEnabled());
        s.window.openFiles({s.file(QStringLiteral("R&D.txt"), "a"), s.file(QStringLiteral("b.txt"), "b")});
        QVERIFY(QFile::remove(s.path(QStringLiteral("b.txt"))));
        QMenu *menu = s.window.findChild<QMenu *>(QStringLiteral("file.recent"));
        emit menu->aboutToShow();
        QVERIFY(menu->actions()[0]->text().contains(QStringLiteral("b.txt")) && !menu->actions()[0]->isEnabled());
        QVERIFY(menu->actions()[1]->text().contains(QStringLiteral("R&&D.txt")) && menu->actions()[1]->isEnabled());
        s.trigger("window.closeAll");
        menu->actions()[1]->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(s.title(), QStringLiteral("R&D.txt"));
        s.trigger("file.recent.clear");
        QVERIFY(!s.action("file.recent.clear")->isEnabled());
        QCOMPARE(int(menu->actions().size()), 2); // the line and "Empty this list"
    }

    void droppedFilesAreOpened()
    {
        Session s;
        s.trigger("file.new");
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(s.file(QStringLiteral("a b.txt"), "a"))});
        // The editor leaves files to the window.
        QWidget *place = s.editor()->viewport();
        QDragEnterEvent enter(QPoint(5, 5), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(place, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(QPointF(5, 5), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(place, &drop);
        QCoreApplication::processEvents();
        QCOMPARE(s.title(), QStringLiteral("a b.txt"));
        QCOMPARE(int(s.window.documents().size()), 2);
        QCOMPARE(s.window.documents().first()->document().toPlainText(), QString());
    }

    // --- Closing ---

    void closingAsks()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "a"), s.file(QStringLiteral("b.txt"), "b"),
                            s.file(QStringLiteral("c.txt"), "c")});
        s.type(QStringLiteral("x"));
        s.trigger("window.previous");
        s.type(QStringLiteral("y"));
        QCOMPARE(s.title(), QStringLiteral("b.txt*"));
        // Cancel: nothing happens.
        s.window.close();
        QVERIFY(s.window.isVisible());
        QCOMPARE(int(s.window.documents().size()), 3);
        QCOMPARE(s.dialogs.names, QStringList({QStringLiteral("b.txt"), QStringLiteral("c.txt")}));
        s.trigger("window.closeAll");
        QCOMPARE(int(s.window.documents().size()), 3);
        // The button of the inner window.
        s.window.findChild<QMdiArea *>()->activeSubWindow()->close();
        QCoreApplication::processEvents();
        QCOMPARE(int(s.window.documents().size()), 3);
        QCOMPARE(s.dialogs.count("changes"), 3);
        // Save only the first one.
        s.dialogs.changes = Dialogs::Changes::Save;
        s.dialogs.chosen = {true, false};
        s.window.close();
        QVERIFY(!s.window.isVisible());
        QCOMPARE(readAll(s.path(QStringLiteral("b.txt"))), QByteArray("yb"));
        QCOMPARE(readAll(s.path(QStringLiteral("c.txt"))), QByteArray("c"));
    }

    void closingWhileAskedDoesNothing()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "a")});
        s.type(QStringLiteral("x"));
        s.dialogs.changes = Dialogs::Changes::Discard;
        s.dialogs.whileAsking = [&] { // what the end of the session does, too
            if (s.dialogs.count("changes") > 1)
                return;
            s.action("window.closeAll")->trigger();
            s.window.close(); // Qt itself does not close a window again while it is closing
            QCOMPARE(int(s.window.documents().size()), 1);
        };
        QVERIFY(s.window.close());
        QCOMPARE(s.dialogs.count("changes"), 1);
    }

    void discarding()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "a")});
        s.type(QStringLiteral("x"));
        s.dialogs.changes = Dialogs::Changes::Discard;
        s.trigger("file.close");
        QVERIFY(!s.window.current());
        QCOMPARE(readAll(s.path(QStringLiteral("a.txt"))), QByteArray("a"));
        for (const char *name : {"file.save", "file.saveAs", "file.export.pdf", "file.print", "file.close",
                                 "edit.selectAll", "format.bold", "search.find", "window.close", "table.rowAbove"})
            QVERIFY2(!s.action(name)->isEnabled(), name);
        QVERIFY(!s.size()->isEnabled());
        QCOMPARE(s.sizeField()->text(), QString());
        QCOMPARE(s.window.findChild<QFontComboBox *>()->currentText(), QString());
    }

    void aSaveThatFailsClosesNothing()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "a"), s.file(QStringLiteral("b.txt"), "b")});
        s.type(QStringLiteral("x"));
        s.trigger("window.previous");
        s.type(QStringLiteral("y"));
        s.dialogs.changes = Dialogs::Changes::Save;
        int writes = 0;
        failWriting = [&](const char *step) { return qstrcmp(step, "open") == 0 && ++writes == 2; };
        s.window.close();
        QVERIFY(s.window.isVisible());
        QCOMPARE(int(s.window.documents().size()), 2);
    }

    // --- Recovery ---

    void copiesAreOfferedAndDeleted()
    {
        QTemporaryDir directory;
        const QString base = directory.filePath(QStringLiteral("recovery"));
        // A program that has crashed has left its directory without a lock.
        {
            Recovery crashed(base);
            const auto document = sampleDocument();
            document->file.path = directory.filePath(QStringLiteral("letter.odt"));
            QCOMPARE(crashed.keep(1, *document, QStringLiteral("letter.odt")), QString());
            const QString own = QDir(base).entryList(QDir::Dirs | QDir::NoDotAndDotDot).value(0);
            QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("saved"))));
            for (const char *name : {"/1.odt", "/1.json"})
                QVERIFY(QFile::copy(base + QLatin1Char('/') + own + QLatin1String(name),
                                    directory.filePath(QStringLiteral("saved")) + QLatin1String(name)));
            crashed.forget(1);
        }
        Session s;
        const QString left = s.path(QStringLiteral("recovery/old"));
        QVERIFY(QDir().mkpath(left));
        for (const char *name : {"/1.odt", "/1.json"})
            QVERIFY(QFile::copy(directory.filePath(QStringLiteral("saved")) + QLatin1String(name), left + QLatin1String(name)));
        s.window.offerRecovery(); // later
        QCOMPARE(s.dialogs.count("ask"), 1);
        QVERIFY(s.dialogs.log.last().contains(QStringLiteral("letter.odt")));
        QVERIFY(QFileInfo::exists(left + QStringLiteral("/1.odt")));
        QVERIFY(!s.window.current());
        s.dialogs.answers = {0};
        Recovery fresh(s.path(QStringLiteral("recovery")));
        // The first window holds the copies as long as it runs.
        QVERIFY(fresh.findLeftovers().isEmpty());
    }

    void openingRecoveredCopies()
    {
        Session s;
        const QString left = s.path(QStringLiteral("recovery/old"));
        QVERIFY(QDir().mkpath(left));
        writeAll(left + QStringLiteral("/1.odt"), serialise(*sampleDocument(), Format::Odt));
        writeAll(left + QStringLiteral("/1.json"),
                 "{\"path\": \"" + s.path(QStringLiteral("letter.odt")).toUtf8() + "\", \"format\": \"odt\", \"name\": \"letter.odt\"}");
        writeAll(left + QStringLiteral("/2.odt"), "damaged");
        s.dialogs.answers = {0};
        s.window.offerRecovery();
        QCOMPARE(s.title(), QStringLiteral("letter.odt*"));
        QCOMPARE(s.dialogs.count("warn"), 1); // the damaged one is kept
        QVERIFY(QFileInfo::exists(left + QStringLiteral("/2.odt")));
        QVERIFY(!QFileInfo::exists(left + QStringLiteral("/1.odt")));
        // There is a new copy until the document is saved.
        const auto copies = [&] {
            int n = 0;
            for (const QString &d : QDir(s.path(QStringLiteral("recovery"))).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                if (d != QLatin1String("old"))
                    n += int(QDir(s.path(QStringLiteral("recovery/")) + d).entryList({QStringLiteral("*.odt")}).size());
            return n;
        };
        QCOMPARE(copies(), 1);
        s.trigger("file.save");
        QCOMPARE(copies(), 0);
        s.type(QStringLiteral("x"));
        s.window.keepCopies();
        QCOMPARE(copies(), 1);
        s.trigger("edit.undo");
        s.window.keepCopies();
        QCOMPARE(copies(), 0);
        s.type(QStringLiteral("x"));
        s.window.keepCopies();
        s.dialogs.changes = Dialogs::Changes::Discard;
        s.trigger("file.close");
        QCOMPARE(copies(), 0);
    }

    // --- Controls and formats ---

    void selectingChangesNothing()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.html"),
            "<p style=\"font-size:30pt\">Big</p><p style=\"font-size:12pt\">small line</p>")});
        const QString before = describe(s.document());
        s.select(1, 9);
        QCOMPARE(describe(s.document()), before);
        QCOMPARE(s.title(), QStringLiteral("a.html"));
        QVERIFY(!s.document().isUndoAvailable());
        QCOMPARE(s.sizeField()->text(), QString());
        s.select(1, 3);
        QCOMPARE(s.sizeField()->text(), QStringLiteral("30"));
        s.select(8, 8);
        QCOMPARE(s.sizeField()->text(), QStringLiteral("12"));
        QVERIFY(!s.window.current()->isChanged());
    }

    void textWithoutASizeShowsTheRealOne()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.html"), "<h1>Head</h1><p>text</p>")});
        QVERIFY(s.action("format.bold")->isChecked()); // of the heading, directly after opening
        QVERIFY(s.size()->size() > 12);
        s.select(6, 6);
        QCOMPARE(s.sizeField()->text(), QStringLiteral("12"));
        s.type(QStringLiteral("new"));
        QCOMPARE(characterState(cursorAt(s.document(), QStringLiteral("new"))).size, 12.0);
    }

    void sizeIsUsedAfterEnter()
    {
        Session s;
        s.trigger("file.new");
        s.type(QStringLiteral("hello world"));
        s.trigger("edit.selectAll");
        s.size()->setFocus();
        QVERIFY(s.sizeField()->hasFocus() || s.size()->hasFocus());
        s.sizeField()->selectAll();
        QTest::keyClicks(s.size(), QStringLiteral("3"));
        QCOMPARE(characterState(s.editor()->textCursor()).size, 12.0);
        QTest::keyClicks(s.size(), QStringLiteral("6"));
        QCOMPARE(s.document().toPlainText(), QStringLiteral("hello world"));
        QTest::keyClick(s.size(), Qt::Key_Return);
        QCOMPARE(characterState(s.editor()->textCursor()).size, 36.0);
        QCOMPARE(s.editor()->textCursor().selectedText(), QStringLiteral("hello world"));
        QVERIFY(s.editor()->hasFocus());
        // Half points, a comma, and values that are refused.
        const auto enter = [&](const QString &text) {
            s.size()->setFocus();
            s.sizeField()->selectAll();
            QTest::keyClicks(s.size(), text);
            QTest::keyClick(s.size(), Qt::Key_Return);
            return characterState(s.editor()->textCursor()).size;
        };
        QCOMPARE(enter(QStringLiteral("10.5")), 10.5);
        QCOMPARE(enter(QStringLiteral("11,5")), 11.5);
        QCOMPARE(enter(QStringLiteral("0")), 11.5);
        QVERIFY(s.window.statusBar()->currentMessage().contains(QStringLiteral("400")));
        QCOMPARE(enter(QStringLiteral("401")), 11.5);
        QCOMPARE(enter(QStringLiteral("400")), 400.0);
        QCOMPARE(enter(QStringLiteral("12")), 12.0);
        s.size()->stepUp();
        QCOMPARE(characterState(s.editor()->textCursor()).size, 13.0);
        // Leaving the field uses the value too, and Escape does not.
        s.size()->setFocus();
        s.sizeField()->selectAll();
        QTest::keyClicks(s.size(), QStringLiteral("20"));
        s.editor()->setFocus();
        QCOMPARE(characterState(s.editor()->textCursor()).size, 20.0);
        s.size()->setFocus();
        s.sizeField()->selectAll();
        QTest::keyClicks(s.size(), QStringLiteral("30"));
        QTest::keyClick(s.size(), Qt::Key_Escape);
        QCOMPARE(characterState(s.editor()->textCursor()).size, 20.0);
        QCOMPARE(s.sizeField()->text(), QStringLiteral("20"));
    }

    void buttonsForWhatIsTypedNext()
    {
        Session s;
        s.trigger("file.new");
        auto *bar = s.window.findChild<QToolBar *>(QStringLiteral("formatBar"));
        QWidget *bold = bar->widgetForAction(s.action("format.bold"));
        QTest::mouseClick(bold, Qt::LeftButton);
        QVERIFY(s.action("format.bold")->isChecked());
        QVERIFY(s.editor()->hasFocus());
        s.type(QStringLiteral("x"));
        QTest::mouseClick(bold, Qt::LeftButton);
        s.type(QStringLiteral("y"));
        QVERIFY(characterState(cursorAt(s.document(), QStringLiteral("x"))).bold);
        QVERIFY(!characterState(cursorAt(s.document(), QStringLiteral("y"))).bold);
        QCOMPARE(s.document().toPlainText(), QStringLiteral("xy"));
    }

    void controlsFollowTheText()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.html"),
            "<p>left</p><p style=\"text-align:center\"><b>mid</b></p><ol><li><i>one</i></li></ol><h2>head</h2>")});
        s.select(6, 6);
        QVERIFY(s.action("format.align.centre")->isChecked() && s.action("format.bold")->isChecked());
        QTest::keyClick(s.editor(), Qt::Key_Up);
        QVERIFY(s.action("format.align.left")->isChecked() && !s.action("format.align.centre")->isChecked());
        QVERIFY(!s.action("format.bold")->isChecked());
        s.editor()->setTextCursor(cursorAt(s.document(), QStringLiteral("one")));
        QVERIFY(s.action("format.numbers")->isChecked() && s.action("format.italic")->isChecked());
        QVERIFY(!s.action("format.bullets")->isChecked());
        s.editor()->setTextCursor(cursorAt(s.document(), QStringLiteral("head")));
        QCOMPARE(s.window.findChild<QComboBox *>(QStringLiteral("style"))->currentText(), QStringLiteral("Heading 2"));
        QVERIFY(s.action("format.style.heading2")->isChecked());
        QVERIFY(!s.window.current()->isChanged());
        // Two paragraphs at once, one step to undo.
        const QString before = describe(s.document());
        s.select(0, 8);
        s.trigger("format.align.right");
        QCOMPARE(paragraphState(cursorAt(s.document(), QStringLiteral("left"))).alignment, Qt::Alignment(Qt::AlignRight));
        QCOMPARE(paragraphState(cursorAt(s.document(), QStringLiteral("mid"))).alignment, Qt::Alignment(Qt::AlignRight));
        s.trigger("edit.undo");
        QCOMPARE(describe(s.document()), before);
        QVERIFY(!s.window.current()->isChanged());
    }

    void fontsAndColours()
    {
        Session s;
        s.trigger("file.new");
        s.type(QStringLiteral("text"));
        s.trigger("edit.selectAll");
        auto *font = s.window.findChild<QFontComboBox *>();
        QCOMPARE(font->currentText(), defaultFont().family());
        font->lineEdit()->selectAll();
        QTest::keyClicks(font->lineEdit(), QStringLiteral("Some Font"));
        QCOMPARE(characterState(s.editor()->textCursor()).family, defaultFont().family());
        QTest::keyClick(font->lineEdit(), Qt::Key_Return);
        QCOMPARE(characterState(s.editor()->textCursor()).family, QStringLiteral("Some Font"));
        QCOMPARE(s.editor()->textCursor().selectedText(), QStringLiteral("text"));
        s.trigger("format.colour"); // cancel
        QVERIFY(!characterState(s.editor()->textCursor()).color.isValid());
        s.dialogs.colour = Qt::red;
        s.trigger("format.colour");
        s.trigger("format.background");
        QCOMPARE(characterState(s.editor()->textCursor()).color, QColor(Qt::red));
        QCOMPARE(characterState(s.editor()->textCursor()).background, QColor(Qt::red));
        s.trigger("format.noColours");
        QVERIFY(!characterState(s.editor()->textCursor()).color.isValid());
        QVERIFY(!characterState(s.editor()->textCursor()).background.isValid());
        s.trigger("format.clear");
        QCOMPARE(characterState(s.editor()->textCursor()).family, defaultFont().family());
    }

    void editMenu()
    {
        Session s;
        s.trigger("file.new");
        QVERIFY(!s.action("edit.undo")->isEnabled() && !s.action("edit.redo")->isEnabled());
        QVERIFY(!s.action("edit.clear")->isEnabled() && !s.action("edit.cut")->isEnabled());
        s.type(QStringLiteral("one two"));
        QVERIFY(s.action("edit.undo")->isEnabled());
        s.select(0, 3);
        s.trigger("format.bold");
        s.trigger("edit.copy");
        s.select(4, 7);
        s.trigger("edit.clear");
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("one"));
        QCOMPARE(s.document().toPlainText(), QStringLiteral("one "));
        s.trigger("edit.paste");
        QCOMPARE(s.document().toPlainText(), QStringLiteral("one one"));
        s.select(4, 7);
        QVERIFY(characterState(s.editor()->textCursor()).bold);
        s.trigger("edit.undo");
        s.trigger("edit.pasteText");
        s.select(4, 7);
        QVERIFY(!characterState(s.editor()->textCursor()).bold);
        QCOMPARE(s.document().toPlainText(), QStringLiteral("one one"));
        s.trigger("edit.undo");
        QVERIFY(s.action("edit.redo")->isEnabled());
        s.trigger("edit.redo");
        QCOMPARE(s.document().toPlainText(), QStringLiteral("one one"));
        s.trigger("edit.selectAll");
        s.trigger("edit.cut");
        QCOMPARE(s.document().toPlainText(), QString());
    }

    void pastedPagesLoadNothing()
    {
        Session s;
        s.trigger("file.new");
        auto *data = new QMimeData;
        data->setHtml(QStringLiteral("<p>a<img src=\"file:///etc/hostname\"><img src=\"http://127.0.0.1:9/x\"><b>fat</b></p>"));
        QApplication::clipboard()->setMimeData(data);
        s.trigger("edit.paste");
        QCOMPARE(s.document().toPlainText(), QStringLiteral("afat"));
        QVERIFY(characterState(cursorAt(s.document(), QStringLiteral("fat"))).bold);
        s.trigger("edit.undo");
        QCOMPARE(s.document().toPlainText(), QString());
    }

    void listsWithTheKeyboard()
    {
        Session s;
        s.trigger("file.new");
        s.trigger("format.bullets");
        s.type(QStringLiteral("one"));
        QTest::keyClick(s.editor(), Qt::Key_Return);
        QTest::keyClick(s.editor(), Qt::Key_Tab);
        s.type(QStringLiteral("deep"));
        QCOMPARE(s.editor()->textCursor().currentList()->format().indent(), 2);
        QTest::keyClick(s.editor(), Qt::Key_Return);
        QTest::keyClick(s.editor(), Qt::Key_Backtab);
        QCOMPARE(s.editor()->textCursor().currentList()->format().indent(), 1);
        QTest::keyClick(s.editor(), Qt::Key_Return); // an empty item ends the list
        QVERIFY(!s.editor()->textCursor().currentList());
        QVERIFY(!s.action("format.bullets")->isChecked());
        // Backspace at the start of an item takes it out of the list, and the next one joins.
        s.trigger("format.numbers");
        QTest::keyClick(s.editor(), Qt::Key_Backspace);
        QVERIFY(!s.editor()->textCursor().currentList());
        QCOMPARE(s.editor()->textCursor().blockFormat().indent(), 0);
        const int blocks = s.document().blockCount();
        QTest::keyClick(s.editor(), Qt::Key_Backspace);
        QCOMPARE(s.document().blockCount(), blocks - 1);
        QTest::keyClick(s.editor(), Qt::Key_Return);
        QTest::keyClick(s.editor(), Qt::Key_Return);
        // After a heading comes text.
        s.trigger("format.style.heading1");
        s.type(QStringLiteral("Head"));
        QTest::keyClick(s.editor(), Qt::Key_Return);
        s.type(QStringLiteral("text"));
        QVERIFY(paragraphState(s.editor()->textCursor()).style == ParagraphStyle::Text);
        QCOMPARE(characterState(s.editor()->textCursor()).size, 12.0);
    }

    void tables()
    {
        Session s;
        s.trigger("file.new");
        QVERIFY(!s.action("table.rowAbove")->isEnabled());
        s.trigger("table.insert"); // cancel
        QVERIFY(!s.window.current()->isChanged());
        s.dialogs.table = qMakePair(2, 3);
        s.trigger("table.insert");
        QTextTable *table = s.editor()->textCursor().currentTable();
        QVERIFY(table && table->rows() == 2 && table->columns() == 3);
        s.type(QStringLiteral("a"));
        QTest::keyClick(s.editor(), Qt::Key_Tab);
        s.type(QStringLiteral("b"));
        QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().text(), QStringLiteral("b"));
        s.trigger("table.rowBelow");
        s.trigger("table.rowAbove");
        s.trigger("table.columnRight");
        s.trigger("table.columnLeft");
        QVERIFY(table->rows() == 4 && table->columns() == 5);
        QCOMPARE(int(table->format().columnWidthConstraints().size()), 5);
        QCOMPARE(table->cellAt(1, 2).firstCursorPosition().block().text(), QStringLiteral("b"));
        s.trigger("table.deleteRow");
        s.trigger("table.deleteColumn");
        QVERIFY(table->rows() == 3 && table->columns() == 4);
        for (int i = 0; i < 3; i++)
            s.trigger("table.deleteRow");
        QVERIFY(!s.editor()->textCursor().currentTable());
        QVERIFY(!s.action("table.rowAbove")->isEnabled());
        s.trigger("edit.undo");
        QVERIFY(s.document().rootFrame()->childFrames().size() == 1);
    }

    void picturesAndLinks()
    {
        Session s;
        s.trigger("file.new");
        s.dialogs.picture = s.file(QStringLiteral("p.png"), samplePicture(3000, 100));
        s.trigger("insert.picture");
        const QTextImageFormat image = s.document().firstBlock().begin().fragment().charFormat().toImageFormat();
        QVERIFY(image.width() > 300 && image.width() < 800);
        s.dialogs.picture = s.file(QStringLiteral("no.png"), "text");
        s.trigger("insert.picture");
        QCOMPARE(s.dialogs.count("warn"), 1);
        s.type(QStringLiteral(" "));
        s.dialogs.link = Dialogs::Link{QStringLiteral("www.example.org"), QStringLiteral("page")};
        s.trigger("insert.link");
        QTextCursor cursor = cursorAt(s.document(), QStringLiteral("page"));
        QCOMPARE(characterState(cursor).link, QStringLiteral("https://www.example.org"));
        // From inside the link the whole link is meant.
        cursor.setPosition(cursor.selectionStart() + 2);
        s.editor()->setTextCursor(cursor);
        s.dialogs.link = Dialogs::Link{QStringLiteral("javascript:x"), QStringLiteral("page")};
        s.trigger("insert.link");
        QCOMPARE(s.dialogs.linkBefore.text, QStringLiteral("page"));
        QCOMPARE(s.dialogs.count("warn"), 2);
        s.dialogs.link = Dialogs::Link{QString(), QStringLiteral("page")};
        s.trigger("insert.link");
        QCOMPARE(characterState(cursorAt(s.document(), QStringLiteral("page"))).link, QString());
        // What is typed behind a link does not belong to it, but what is typed inside does.
        s.dialogs.link = Dialogs::Link{QStringLiteral("https://example.org"), QStringLiteral("site")};
        s.trigger("insert.link");
        cursor = cursorAt(s.document(), QStringLiteral("site"));
        cursor.setPosition(cursor.selectionEnd());
        s.editor()->setTextCursor(cursor);
        s.type(QStringLiteral("x"));
        QCOMPARE(characterState(cursorAt(s.document(), QStringLiteral("x"))).link, QString());
        QVERIFY(!characterState(cursorAt(s.document(), QStringLiteral("x"))).underline);
        cursor.setPosition(cursorAt(s.document(), QStringLiteral("site")).selectionStart() + 2);
        s.editor()->setTextCursor(cursor);
        s.type(QStringLiteral("y"));
        QCOMPARE(characterState(cursorAt(s.document(), QStringLiteral("siyte"))).link,
                 QStringLiteral("https://example.org"));
        QTest::keyClick(s.editor(), Qt::Key_End);
        QTest::keyClick(s.editor(), Qt::Key_Backspace);
        QTest::keyClick(s.editor(), Qt::Key_Return);
        s.type(QStringLiteral("below"));
        QCOMPARE(characterState(cursorAt(s.document(), QStringLiteral("below"))).link, QString());
        s.trigger("insert.pageBreak");
        QVERIFY(s.document().lastBlock().blockFormat().pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore);
    }

    // --- Search ---

    void searching()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "Art, artist, ART")});
        s.trigger("search.next"); // without an earlier search the row opens
        auto *bar = s.window.findChild<SearchBar *>();
        QVERIFY(bar->isVisible());
        const QList<QLineEdit *> fields = bar->findChildren<QLineEdit *>();
        const auto note = [&] {
            QStringList texts;
            for (const QLabel *label : bar->findChildren<QLabel *>())
                texts << label->text();
            return texts.join(QLatin1Char('|'));
        };
        QTest::keyClicks(fields[0], QStringLiteral("art"));
        QTest::keyClick(fields[0], Qt::Key_Return);
        QCOMPARE(s.editor()->textCursor().selectionStart(), 0);
        QTest::keyClick(fields[0], Qt::Key_Return);
        QCOMPARE(s.editor()->textCursor().selectionStart(), 5);
        QTest::keyClick(fields[0], Qt::Key_Return, Qt::ShiftModifier);
        QCOMPARE(s.editor()->textCursor().selectionStart(), 0);
        QTest::keyClick(fields[0], Qt::Key_Return, Qt::ShiftModifier);
        QCOMPARE(s.editor()->textCursor().selectionStart(), 13);
        QVERIFY(note().contains(QStringLiteral("at the end of the text")));
        QVERIFY(!s.window.current()->isChanged());
        // Without a match nothing moves.
        fields[0]->setText(QStringLiteral("nothing"));
        QTest::keyClick(fields[0], Qt::Key_Return);
        QCOMPARE(s.editor()->textCursor().selectedText(), QStringLiteral("ART"));
        QVERIFY(note().contains(QStringLiteral("not found")));
        // Closed, the last search can be repeated, also in another document.
        fields[0]->setText(QStringLiteral("artist"));
        QTest::keyClick(fields[0], Qt::Key_Return);
        QTest::keyClick(fields[0], Qt::Key_Escape);
        QVERIFY(!bar->isVisible());
        QVERIFY(s.editor()->hasFocus());
        s.window.openFiles({s.file(QStringLiteral("b.txt"), "an artist")});
        s.trigger("search.next");
        QCOMPARE(s.editor()->textCursor().selectedText(), QStringLiteral("artist"));
        QVERIFY(!bar->isVisible());
        // The selection is offered.
        s.trigger("search.find");
        QCOMPARE(fields[0]->text(), QStringLiteral("artist"));
        s.trigger("file.close");
        s.trigger("file.close");
        QVERIFY(!bar->isVisible());
    }

    void replacing()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "aaaa b aa")});
        s.trigger("search.replace");
        auto *bar = s.window.findChild<SearchBar *>();
        const QList<QLineEdit *> fields = bar->findChildren<QLineEdit *>();
        const QList<QPushButton *> buttons = bar->findChildren<QPushButton *>();
        fields[0]->setText(QStringLiteral("aa"));
        fields[1]->setText(QStringLiteral("a"));
        QTest::mouseClick(buttons[0], Qt::LeftButton); // finds, and replaces nothing yet
        QCOMPARE(s.document().toPlainText(), QStringLiteral("aaaa b aa"));
        QTest::mouseClick(buttons[0], Qt::LeftButton);
        QCOMPARE(s.document().toPlainText(), QStringLiteral("aaa b aa"));
        s.trigger("edit.undo");
        QTest::mouseClick(buttons[1], Qt::LeftButton);
        QCOMPARE(s.document().toPlainText(), QStringLiteral("aa b a"));
        QVERIFY(bar->findChildren<QLabel *>().size() > 2);
        bool told = false;
        for (const QLabel *label : bar->findChildren<QLabel *>())
            told = told || label->text() == QStringLiteral("3 replacements");
        QVERIFY(told);
        s.trigger("edit.undo");
        QCOMPARE(s.document().toPlainText(), QStringLiteral("aaaa b aa"));
        // A wrong expression is a message.
        const QList<QCheckBox *> boxes = bar->findChildren<QCheckBox *>();
        fields[0]->setText(QStringLiteral("("));
        boxes[2]->setChecked(true);
        QTest::mouseClick(buttons[1], Qt::LeftButton);
        QCOMPARE(s.document().toPlainText(), QStringLiteral("aaaa b aa"));
        boxes[2]->setChecked(false);
        fields[0]->setText(QStringLiteral("a"));
        fields[1]->setText(QStringLiteral("x"));
        boxes[3]->setChecked(true);
        s.select(0, 2);
        QTest::mouseClick(buttons[1], Qt::LeftButton);
        QCOMPARE(s.document().toPlainText(), QStringLiteral("xxaa b aa"));
    }

    void goingToAPlace()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), QByteArray("line\n").repeated(200))});
        s.dialogs.place = Dialogs::Place{false, 150};
        s.trigger("search.goTo");
        QCOMPARE(s.editor()->textCursor().blockNumber(), 149);
        QVERIFY(s.dialogs.log.last().startsWith(QStringLiteral("place 201 ")));
        s.dialogs.place = Dialogs::Place{true, 2};
        s.trigger("search.goTo");
        QCOMPARE(s.window.current()->pages().pageOf(s.editor()->textCursor().position()), 2);
        const int position = s.editor()->textCursor().position();
        for (const int wrong : {0, -1, 100000}) {
            s.dialogs.place = Dialogs::Place{false, wrong};
            s.trigger("search.goTo");
            QCOMPARE(s.editor()->textCursor().position(), position);
        }
        QCOMPARE(s.dialogs.count("warn"), 3);
        QVERIFY(!s.window.current()->isChanged());
    }

    void statusBar()
    {
        Session s;
        s.trigger("file.new");
        s.type(QString::fromUtf8("one two"));
        QTest::keyClick(s.editor(), Qt::Key_Return);
        s.type(QStringLiteral("x"));
        s.window.updateCounts();
        const QString position = s.window.findChild<QLabel *>(QStringLiteral("position"))->text();
        QCOMPARE(position, QStringLiteral("Paragraph 2, column 2, page 1 of 1"));
        const auto *counts = s.window.findChild<QLabel *>(QStringLiteral("counts"));
        QCOMPARE(counts->text(), QStringLiteral("3 words, 8 characters"));
        s.select(0, 3);
        s.window.updateCounts();
        QCOMPARE(counts->text(), QStringLiteral("Selected: 1 word, 3 characters"));
    }

    // --- Printing ---

    void printing()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), QByteArray("line of text\n").repeated(120) + "last words")});
        // Without a printer a PDF file is offered.
        s.dialogs.answers = {0};
        s.dialogs.target = Dialogs::Target{s.path(QStringLiteral("a")), Format::Pdf};
        s.trigger("file.print");
        QVERIFY(readAll(s.path(QStringLiteral("a.pdf"))).startsWith("%PDF"));
        s.dialogs.printerExists = true;
        s.trigger("file.print"); // cancel
        const auto print = [&](const QString &name, const std::function<void(QPrinter &)> &more) {
            s.dialogs.printer = [&](QPrinter &printer) {
                printer.setOutputFormat(QPrinter::PdfFormat);
                printer.setOutputFileName(s.path(name));
                more(printer);
                return true;
            };
            s.trigger("file.print");
        };
        print(QStringLiteral("all.pdf"), [](QPrinter &) {});
        print(QStringLiteral("part.pdf"), [](QPrinter &printer) {
            printer.setPrintRange(QPrinter::PageRange);
            printer.setFromTo(2, 2);
        });
        s.select(5, 7);
        print(QStringLiteral("selection.pdf"), [](QPrinter &printer) { printer.setPrintRange(QPrinter::Selection); });
        QCOMPARE(s.dialogs.count("warn"), 0);
        QVERIFY(!s.window.current()->isChanged());
        const int pages = s.window.current()->pages().count();
        QVERIFY(pages >= 2);
        s.trigger("file.preview");
        QCOMPARE(s.dialogs.log.last(), QStringLiteral("preview %1").arg(pages));
        // A place where nothing can be written is an error.
        print(QStringLiteral("no/such/directory.pdf"), [](QPrinter &) {});
        QCOMPARE(s.dialogs.count("warn"), 1);

        if (!hasProgram(QStringLiteral("pdftotext")) || !hasProgram(QStringLiteral("pdfinfo")))
            QSKIP("the tools of poppler are not installed");
        const auto text = [&](const char *name) {
            return outputOf(QStringLiteral("pdftotext"), {s.path(QString::fromLatin1(name)), QStringLiteral("-")});
        };
        const auto count = [&](const char *name) {
            const QRegularExpression expression(QStringLiteral("Pages: +(\\d+)"));
            return expression.match(QString::fromUtf8(outputOf(QStringLiteral("pdfinfo"), {s.path(QString::fromLatin1(name))}))).captured(1).toInt();
        };
        QCOMPARE(count("all.pdf"), pages);
        QCOMPARE(count("a.pdf"), pages);
        QCOMPARE(text("all.pdf"), text("a.pdf"));
        QVERIFY(text("all.pdf").contains("last words"));
        QCOMPARE(count("part.pdf"), 1);
        QCOMPARE(text("selection.pdf").trimmed(), QByteArray("of"));
    }

    void pageSetup()
    {
        Session s;
        s.trigger("file.new");
        s.type(QStringLiteral("text"));
        s.dialogs.target = Dialogs::Target{s.path(QStringLiteral("a")), Format::Odt};
        s.trigger("file.save");
        PageSetup page = PageSetup::usual();
        page.paper.transpose();
        s.dialogs.page = page;
        s.trigger("file.pageSetup");
        QVERIFY(s.window.current()->isChanged());
        QVERIFY(s.document().pageSetup() == page);
        s.trigger("file.save");
        QVERIFY(!s.window.current()->isChanged());
        QVERIFY(loadFile(s.path(QStringLiteral("a.odt"))).document->pageSetup() == page);
    }

    // --- Windows ---

    void windowMenuShowsNames()
    {
        Session s;
        const QString longName = QString(200, QLatin1Char('n')) + QStringLiteral(".txt");
        s.window.openFiles({s.file(QStringLiteral("R&D.txt"), "a"), s.file(QStringLiteral("a\nb[*].txt"), "b"),
                            s.file(longName, "c")});
        const QStringList entries = s.windowMenu();
        QCOMPARE(entries[0], QStringLiteral("R&&D.txt"));
        QCOMPARE(entries[1], QStringLiteral("a") + QChar(0xfffd) + QStringLiteral("b[*].txt"));
        QVERIFY(entries[2].size() <= 60 && entries[2].endsWith(QStringLiteral(".txt")));
        QMenu *menu = s.window.findChild<QMenu *>(QStringLiteral("window"));
        const QList<QAction *> actions = menu->actions();
        QVERIFY(actions.last()->isChecked());
        QVERIFY(actions.last()->toolTip().endsWith(longName));
        // Choosing one shows it, also if it was minimized.
        QMdiArea *area = s.window.findChild<QMdiArea *>();
        s.trigger("window.minimize");
        const QString name = s.title();
        actions[actions.size() - 3]->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(s.title(), QStringLiteral("R&D.txt"));
        QCOMPARE(area->activeSubWindow()->windowTitle(), QStringLiteral("R&D.txt"));
        menu->actions().last()->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(s.title(), name);
        QVERIFY(!area->activeSubWindow()->isMinimized());
    }

    void sameNamesGetNumbers()
    {
        Session s;
        QVERIFY(QDir().mkpath(s.path(QStringLiteral("x"))));
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "a"), s.file(QStringLiteral("x/a.txt"), "b"),
                            s.file(QStringLiteral("b.txt"), "c")});
        QCOMPARE(s.windowMenu(), QStringList({QStringLiteral("(1) a.txt"), QStringLiteral("(2) a.txt"), QStringLiteral("b.txt")}));
        s.trigger("window.next");
        QCOMPARE(s.title(), QStringLiteral("(1) a.txt"));
        s.trigger("file.close");
        QCOMPARE(s.windowMenu(), QStringList({QStringLiteral("a.txt"), QStringLiteral("b.txt")}));
    }

    void manyDocumentsNeedNoMoreMemory()
    {
        Session s;
        const QStringList names = {s.path(QStringLiteral("a.odt")), s.file(QStringLiteral("a.txt"), "some text\n")};
        writeAll(names[0], serialise(*sampleDocument(), Format::Odt));
        const int rounds = sanitized ? 60 : 1000;
        qint64 after = 0;
        for (int i = 1; i <= rounds; i++) {
            s.window.openFiles({names[i % 5 ? 1 : 0]});
            s.window.closeDocuments(s.window.documents());
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            if (i == 100)
                after = residentMemory();
        }
        QVERIFY(s.window.findChildren<DocumentWindow *>().isEmpty());
        QCOMPARE(int(s.window.findChild<QMdiArea *>()->subWindowList().size()), 0);
        if (!sanitized) {
            const qint64 growth = residentMemory() - after;
            QVERIFY2(growth < 8 * 1000 * 1000, qPrintable(QString::number(growth)));
        }
    }

    // --- Menus ---

    void lettersAndShortcutsAreUnique_data()
    {
        QTest::addColumn<QString>("code");
        for (const QString &code : languageCodes())
            QTest::newRow(qPrintable(code)) << code;
    }
    void lettersAndShortcutsAreUnique()
    {
        QFETCH(QString, code);
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "a"), s.file(QStringLiteral("b.txt"), "b")});
        s.window.setLanguage(code);
        QCoreApplication::processEvents();
        QHash<QKeySequence, QString> keys;
        for (const QAction *action : s.window.findChildren<QAction *>())
            for (const QKeySequence &key : action->objectName().isEmpty() ? QList<QKeySequence>() : action->shortcuts()) {
                QVERIFY2(!keys.contains(key), qPrintable(key.toString() + action->objectName() + keys.value(key)));
                keys.insert(key, action->objectName());
            }
        QList<QWidget *> menus = {s.window.menuBar()};
        for (QMenu *menu : s.window.findChildren<QMenu *>())
            if (!menu->objectName().isEmpty())
                menus << menu;
        QVERIFY(menus.size() > 14);
        for (const QWidget *menu : menus) {
            QSet<QChar> letters;
            QSet<QString> texts;
            for (const QAction *action : menu->actions()) {
                if (action->isSeparator())
                    continue;
                const QString text = QString(action->text()).remove(QStringLiteral("&&"));
                QVERIFY2(!text.isEmpty() && !texts.contains(text), qPrintable(text));
                texts << text;
                const auto at = text.indexOf(QLatin1Char('&'));
                QVERIFY2(at >= 0, qPrintable(code + QLatin1Char(' ') + text));
                QVERIFY2(!letters.contains(text[at + 1].toLower()), qPrintable(text));
                letters << text[at + 1].toLower();
            }
        }
    }

    void usualShortcutsAreThere()
    {
        Session s;
        const auto has = [&](const char *name, const char *key) {
            return s.action(name)->shortcuts().contains(QKeySequence(QString::fromLatin1(key)));
        };
        for (const auto &pair : std::initializer_list<QPair<const char *, const char *>>{
                 {"file.new", "Ctrl+N"}, {"file.open", "Ctrl+O"}, {"file.save", "Ctrl+S"},
                 {"file.saveAs", "Ctrl+Shift+S"}, {"file.close", "Ctrl+W"}, {"file.print", "Ctrl+P"},
                 {"file.quit", "Ctrl+Q"}, {"edit.undo", "Ctrl+Z"}, {"edit.redo", "Ctrl+Shift+Z"},
                 {"edit.cut", "Ctrl+X"}, {"edit.copy", "Ctrl+C"}, {"edit.paste", "Ctrl+V"},
                 {"edit.selectAll", "Ctrl+A"}, {"search.find", "Ctrl+F"}, {"search.next", "F3"},
                 {"search.previous", "Shift+F3"}, {"search.replace", "Ctrl+H"}, {"format.bold", "Ctrl+B"},
                 {"format.italic", "Ctrl+I"}, {"format.underline", "Ctrl+U"}})
            QVERIFY2(has(pair.first, pair.second), pair.first);
        s.trigger("help.shortcuts");
        int shown = 0;
        for (const auto &row : s.dialogs.rows)
            shown += row.first == QStringLiteral("Bold") && row.second.contains(QStringLiteral("Ctrl+B"));
        QCOMPARE(shown, 1);
        // A key that is pressed reaches the entry; the inner windows have a menu of their own.
        QTest::keyClick(&s.window, Qt::Key_N, Qt::ControlModifier);
        QVERIFY(s.window.current());
        for (const auto &close : {QKeySequence(QStringLiteral("Ctrl+F4")), QKeySequence(QStringLiteral("Ctrl+W"))})
            for (const char *state : {"window.maximize", "window.tile"}) {
                s.trigger("file.new");
                const auto before = s.window.documents().size();
                s.trigger(state);
                QTest::keySequence(s.editor(), close);
                QCoreApplication::processEvents();
                QVERIFY2(s.window.documents().size() == before - 1, qPrintable(close.toString()));
            }
        s.trigger("help.about");
        QVERIFY(s.dialogs.log.last().contains(QStringLiteral(WORDPROC_VERSION)));
        QVERIFY(s.dialogs.log.last().contains(QLatin1String(qVersion())));
        s.trigger("help.aboutQt");
        QCOMPARE(s.dialogs.log.last(), QStringLiteral("about Qt"));
    }

    void everyEntryDoesSomething()
    {
        QStringList names;
        {
            Session s;
            prepare(s);
            s.select(0, 6);
            for (const QAction *action : s.window.findChildren<QAction *>())
                if (!action->objectName().isEmpty() && action->isEnabled() && !action->menu())
                    names << action->objectName();
        }
        QVERIFY2(names.size() > 70, qPrintable(QString::number(names.size())));
        for (const QString &name : names) {
            Session s;
            s.file(QStringLiteral("a.txt"), "x");
            s.settings.addRecentFile(s.path(QStringLiteral("a.txt")));
            s.dialogs.answers = {0, 0, 0};
            s.dialogs.changes = Dialogs::Changes::Discard;
            s.dialogs.colour = Qt::green;
            s.dialogs.table = qMakePair(2, 2);
            prepare(s);
            QApplication::clipboard()->setText(QStringLiteral("x"));
            s.select(0, 6);
            QAction *action = s.action(name.toLatin1().constData());
            if (action->isCheckable() && action->isChecked() && action->actionGroup())
                continue; // is chosen already
            // For the entries that need them.
            if (name == QLatin1String("window.maximize"))
                s.trigger("window.tile");
            if (name.startsWith(QStringLiteral("table.")) && name != QLatin1String("table.insert"))
                s.editor()->setTextCursor(s.document().rootFrame()->childFrames().first()->firstCursorPosition());
            const auto state = [&] {
                QStringList all = {QString::number(s.window.documents().size()), s.window.isVisible() ? QStringLiteral("open") : QString(),
                                   s.translation.language(), QApplication::style()->objectName(), s.window.statusBar()->currentMessage(),
                                   QApplication::palette().color(QPalette::Window).name(), QString::number(int(s.settings.mode())),
                                   s.settings.theme(), s.dialogs.log.join(QLatin1Char('|')),
                                   QString::number(quintptr(QApplication::focusWidget())), QApplication::clipboard()->mimeData()->html(),
                                   QString::number(s.window.findChild<SearchBar *>()->isVisible())};
                for (const DocumentWindow *w : s.window.documents()) {
                    const QRect r = w->parentWidget()->geometry();
                    all << describe(w->document()) << QString::number(w->editor()->textCursor().position())
                        << QString::number(w->editor()->textCursor().anchor())
                        << QStringLiteral("%1 %2 %3 %4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
                }
                all << (s.window.current() ? s.title() : QString());
                return all;
            };
            const QStringList before = state();
            QVERIFY2(action->isEnabled(), qPrintable(name));
            action->trigger();
            QCoreApplication::processEvents();
            QVERIFY2(state() != before, qPrintable(name));
        }
        appearance().apply(QString(), Settings::Mode::System);
    }

    void everyChangeIsOneStepToUndo()
    {
        QStringList names;
        {
            Session s;
            prepare(s);
            for (const QAction *action : s.window.findChildren<QAction *>())
                if (action->isEnabled() && !action->menu() &&
                    (action->objectName().startsWith(QStringLiteral("format.")) ||
                     action->objectName().startsWith(QStringLiteral("insert.")) ||
                     action->objectName().startsWith(QStringLiteral("table."))))
                    names << action->objectName();
        }
        QVERIFY2(names.size() > 25, qPrintable(names.join(QLatin1Char(' '))));
        int changes = 0;
        for (const QString &name : names) {
            Session s;
            s.dialogs.colour = Qt::green;
            s.dialogs.table = qMakePair(2, 2);
            s.dialogs.link = Dialogs::Link{QStringLiteral("https://example.org"), QStringLiteral("text")};
            s.dialogs.changes = Dialogs::Changes::Discard;
            prepare(s);
            s.select(0, 6);
            if (name.startsWith(QStringLiteral("table.")) && name != QLatin1String("table.insert"))
                s.editor()->setTextCursor(s.document().rootFrame()->childFrames().first()->firstCursorPosition());
            const QString before = describe(s.document());
            if (!s.action(name.toLatin1().constData())->isEnabled())
                continue;
            s.trigger(name.toLatin1().constData());
            const QString after = describe(s.document());
            if (after == before)
                continue;
            changes++;
            s.document().undo();
            QVERIFY2(describe(s.document()) == before, qPrintable(name));
            s.document().redo();
            QVERIFY2(describe(s.document()) == after, qPrintable(name));
        }
        QVERIFY2(changes > 20, qPrintable(QString::number(changes)));
    }

    // --- Preferences ---

    void changingTheLanguage()
    {
        Session s;
        s.window.openFiles({s.file(QStringLiteral("a.txt"), "File Edit Search")});
        s.trigger("search.find");
        const QString before = describe(s.document());
        s.trigger("language.de");
        QCoreApplication::processEvents();
        const auto menuBar = [&] {
            QStringList texts;
            for (const QAction *action : s.window.menuBar()->actions())
                texts << action->text().remove(QLatin1Char('&'));
            return texts;
        };
        QVERIFY(menuBar().contains(QStringLiteral("Datei")) && menuBar().contains(QStringLiteral("Bearbeiten")));
        bool searchBar = false;
        for (const QLabel *label : s.window.findChild<SearchBar *>()->findChildren<QLabel *>())
            searchBar = searchBar || label->text() == QStringLiteral("Suchen:");
        QVERIFY(searchBar);
        QCOMPARE(describe(s.document()), before);
        QCOMPARE(s.title(), QStringLiteral("a.txt"));
        QVERIFY(!s.window.current()->isChanged());
        QCOMPARE(s.settings.language(), QStringLiteral("de"));
        QVERIFY(s.action("language.de")->isChecked());
        s.trigger("file.new");
        QCOMPARE(s.title(), QStringLiteral("Unbenannt"));
        s.trigger("language.en");
        QCOMPARE(s.title(), QStringLiteral("Untitled"));
        QVERIFY(menuBar().contains(QStringLiteral("File")));
    }

    void iconsAreReadable()
    {
        for (const char *mode : {"mode.light", "mode.dark"}) {
            Session s;
            s.trigger("file.new");
            s.trigger(mode);
            s.trigger("file.new"); // one made before and one after the change
            QCOMPARE(Appearance::isDark(), qstrcmp(mode, "mode.dark") == 0);
            const QColor background = QApplication::palette().color(QPalette::Window);
            int icons = 0;
            for (const QAction *action : s.window.findChildren<QAction *>()) {
                if (action->icon().isNull() || action->objectName().isEmpty())
                    continue;
                icons++;
                const double c = contrast(action->icon(), background);
                QVERIFY2(c >= 3, qPrintable(QStringLiteral("%1 %2 %3").arg(QLatin1String(mode), action->objectName()).arg(c)));
            }
            QVERIFY(icons > 25);
            for (const QToolButton *button : s.window.findChild<SearchBar *>()->findChildren<QToolButton *>())
                QVERIFY(button->icon().isNull() || contrast(button->icon(), background) >= 3);
            // The page is white and its text dark, and this is never written into a file.
            const QPalette page = s.editor()->palette();
            QCOMPARE(page.color(QPalette::Base), QColor(Qt::white));
            QCOMPARE(page.color(QPalette::Text), QColor(Qt::black));
            s.type(QStringLiteral("text"));
            QVERIFY(!serialise(s.document(), Format::Html).contains("<p style"));
            QVERIFY(!describe(s.document()).contains(QLatin1Char('#')));
        }
        appearance().apply(QString(), Settings::Mode::System);
    }

    void settingsAreRemembered()
    {
        QTemporaryDir directory;
        const QString file = directory.filePath(QStringLiteral("s.ini"));
        Translation translation;
        FakeDialogs dialogs;
        Recovery recovery(directory.filePath(QStringLiteral("r")));
        QSize size;
        {
            Settings settings(file);
            MainWindow window({settings, translation, appearance(), dialogs, recovery});
            window.useSettings();
            QCOMPARE(window.size(), QSize(800, 600));
            window.show();
            window.resize(700, 500);
            QCoreApplication::processEvents();
            window.findChild<QAction *>(QStringLiteral("mode.dark"))->trigger();
            size = window.size();
            QVERIFY(window.close());
        }
        Settings settings(file);
        settings.setTheme(QStringLiteral("A theme that is gone"));
        MainWindow window({settings, translation, appearance(), dialogs, recovery});
        window.useSettings();
        QCOMPARE(window.size(), size);
        QVERIFY(Appearance::isDark());
        QVERIFY(window.findChild<QAction *>(QStringLiteral("mode.dark"))->isChecked());
        QVERIFY(window.findChild<QAction *>(QStringLiteral("theme.system"))->isChecked());
        QVERIFY(dialogs.log.isEmpty());
        appearance().apply(QString(), Settings::Mode::System);
    }

    void settingsThatCannotBeStoredAreToldOnce()
    {
        QTemporaryDir directory;
        writeAll(directory.filePath(QStringLiteral("file")), "x");
        Settings settings(directory.filePath(QStringLiteral("file/s.ini")));
        Translation translation;
        FakeDialogs dialogs;
        Recovery recovery((QString()));
        MainWindow window({settings, translation, appearance(), dialogs, recovery});
        window.useSettings();
        window.show();
        window.findChild<QAction *>(QStringLiteral("language.fr"))->trigger();
        window.findChild<QAction *>(QStringLiteral("language.en"))->trigger();
        window.findChild<QAction *>(QStringLiteral("mode.light"))->trigger();
        QCOMPARE(dialogs.count("warn"), 1);
        // Recovery has no directory here: a note in the status bar, and no window.
        window.newDocument();
        QTest::keyClicks(window.current()->editor(), QStringLiteral("x"));
        window.keepCopies();
        QCOMPARE(dialogs.log.size(), 1);
        dialogs.changes = Dialogs::Changes::Discard;
        QVERIFY(window.close());
        appearance().apply(QString(), Settings::Mode::System);
    }

    void controlsHaveNames()
    {
        Session s;
        s.trigger("file.new");
        s.trigger("search.replace");
        for (const QWidget *widget : s.window.findChildren<QWidget *>()) {
            const bool control = qobject_cast<const QComboBox *>(widget) || qobject_cast<const SizeBox *>(widget) ||
                                 qobject_cast<const Editor *>(widget) || qobject_cast<const QAbstractButton *>(widget) ||
                                 (qobject_cast<const QLineEdit *>(widget) &&
                                  qobject_cast<const SearchBar *>(widget->parentWidget()));
            if (!control || widget->objectName().startsWith(QStringLiteral("qt_")) || !widget->isVisible())
                continue;
            const auto *button = qobject_cast<const QAbstractButton *>(widget);
            const bool named = !widget->accessibleName().isEmpty() || (button && !button->text().isEmpty()) ||
                               !widget->toolTip().isEmpty();
            QVERIFY2(named, widget->metaObject()->className());
        }
    }

    // --- The real windows ---

    void keysReachTheirEntries()
    {
        QStringList names;
        {
            Session s;
            for (const QAction *action : s.window.findChildren<QAction *>())
                if (!action->objectName().isEmpty() && !action->shortcut().isEmpty() &&
                    !action->objectName().startsWith(QStringLiteral("edit."))) // the text does these itself
                    names << action->objectName();
        }
        QVERIFY(names.size() > 30);
        for (const QString &name : names) {
            Session s;
            s.dialogs.changes = Dialogs::Changes::Discard;
            prepare(s);
            QAction *action = s.action(name.toLatin1().constData());
            const QKeySequence key = action->shortcut();
            int times = 0;
            QObject::connect(action, &QAction::triggered, action, [&] { times++; });
            QTest::keySequence(s.editor(), key);
            QCoreApplication::processEvents();
            QVERIFY2(times == 1, qPrintable(name + QLatin1Char(' ') + key.toString()));
        }
    }

    void aShortcutIsShownForEveryKey()
    {
        Session s;
        s.trigger("help.shortcuts");
        QSet<QString> shown;
        for (const auto &row : s.dialogs.rows)
            shown << row.first;
        for (const QAction *action : s.window.findChildren<QAction *>())
            if (!action->objectName().isEmpty() && !action->shortcut().isEmpty())
                QVERIFY2(shown.contains(action->text().remove(QLatin1Char('&')).remove(QStringLiteral("..."))),
                         qPrintable(action->objectName()));
    }

    void realWindows()
    {
        SystemDialogs dialogs;
        QStringList problems;
        // Fills in the window that opens next and closes it.
        const auto next = [&](const std::function<void(QDialog &)> &change, bool accept = true) {
            QTimer::singleShot(0, [&problems, change, accept] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog) {
                    problems << QStringLiteral("no window");
                    return;
                }
                change(*dialog);
                if (accept)
                    dialog->accept();
                else
                    dialog->reject();
            });
        };
        next([](QDialog &d) {
            d.findChildren<QSpinBox *>()[0]->setValue(4);
            d.findChildren<QSpinBox *>()[1]->setValue(5);
        });
        QVERIFY(dialogs.askTable(nullptr) == qMakePair(4, 5));
        next([](QDialog &) {}, false);
        QVERIFY(!dialogs.askTable(nullptr));
        next([](QDialog &d) { d.findChildren<QLineEdit *>()[0]->setText(QStringLiteral(" a ")); });
        const auto link = dialogs.askLink(nullptr, {QStringLiteral("x"), QStringLiteral("text")});
        QVERIFY(link && link->address == QStringLiteral("a") && link->text == QStringLiteral("text"));
        next([](QDialog &d) { d.findChild<QSpinBox *>()->setValue(1000); });
        const auto place = dialogs.askPlace(nullptr, 20, 3);
        QVERIFY(place && !place->isPage && place->number == 20);
        PageSetup page = PageSetup::usual();
        page.paper = QSizeF(123, 77);
        page.margins = QMarginsF(10, 11, 12, 13);
        page.pageNumbers = true;
        next([](QDialog &) {});
        const auto same = dialogs.askPageSetup(nullptr, page);
        QVERIFY(same && *same == page);
        next([](QDialog &d) { d.findChild<QComboBox *>()->setCurrentIndex(1); });
        QCOMPARE(dialogs.askPageSetup(nullptr, page)->paper, QSizeF(297, 210));

        QList<bool> save;
        next([](QDialog &) {}, false);
        QVERIFY(dialogs.askChanges(nullptr, {QStringLiteral("a"), QStringLiteral("b")}, save) == Dialogs::Changes::Cancel);
        const auto press = [&](int button) {
            QTimer::singleShot(0, [&problems, button] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                const auto buttons = dialog ? dialog->findChildren<QPushButton *>() : QList<QPushButton *>();
                if (button < buttons.size())
                    buttons[button]->click();
                else
                    problems << QStringLiteral("no button");
            });
        };
        const auto pressText = [&](const QString &text) {
            QTimer::singleShot(0, [&problems, text] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                for (QPushButton *button : dialog ? dialog->findChildren<QPushButton *>() : QList<QPushButton *>())
                    if (button->text() == text)
                        return button->click();
                problems << QStringLiteral("no button ") + text;
            });
        };
        pressText(QStringLiteral("Save selected"));
        QVERIFY(dialogs.askChanges(nullptr, {QStringLiteral("a"), QStringLiteral("b")}, save) == Dialogs::Changes::Save);
        QCOMPARE(save, QList<bool>({true, true}));
        pressText(QStringLiteral("Discard"));
        QVERIFY(dialogs.askChanges(nullptr, {QStringLiteral("a")}, save) == Dialogs::Changes::Discard);
        pressText(QStringLiteral("yes"));
        QCOMPARE(dialogs.ask(nullptr, QStringLiteral("?"), {QStringLiteral("yes"), QStringLiteral("no")}), 0);
        next([](QDialog &) {}, false);
        QCOMPARE(dialogs.ask(nullptr, QStringLiteral("?"), {QStringLiteral("yes"), QStringLiteral("no")}), 1);
        press(0);
        dialogs.warn(nullptr, QStringLiteral("text"));
        press(0);
        dialogs.showTable(nullptr, QStringLiteral("title"), {{QStringLiteral("a"), QStringLiteral("b")}});
        press(0);
        dialogs.about(nullptr, QStringLiteral("text"));

        const auto document = sampleDocument();
        const Pages pages(*document);
        next([&](QDialog &d) {
            auto *preview = qobject_cast<PreviewDialog *>(&d);
            if (!preview || preview->grab().toImage().allGray())
                problems << QStringLiteral("nothing in the preview");
            pressText(QString());
        }, false);
        QVERIFY(dialogs.preview(nullptr, pages, QStringLiteral("a")) == Dialogs::PreviewResult::Closed);
        QCoreApplication::processEvents();
        problems.removeAll(QStringLiteral("no button "));
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char(' '))));
        QVERIFY(openFilters().first().contains(QStringLiteral("*.odt")));
        QVERIFY(!openFilters().join(QLatin1Char(' ')).contains(QStringLiteral("*.pdf")));
    }
};

WORDPROC_TESTS(WindowTests)
#include "test_window.moc"
