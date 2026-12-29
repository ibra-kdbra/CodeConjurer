#include "mainwindow.h"

#include "names.h"
#include "printing.h"
#include "searchbar.h"
#include "sizebox.h"
#include "storage.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFontComboBox>
#include <QLabel>
#include <QLibraryInfo>
#include <QLineEdit>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenuBar>
#include <QMimeData>
#include <QPointer>
#include <QPrinter>
#include <QScopedValueRollback>
#include <QSessionManager>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTextTable>
#include <QToolBar>
#include <QVBoxLayout>

namespace wordproc {

namespace {

constexpr int copyInterval = 60 * 1000;
// Counting pages needs a complete layout. For longer texts it is only made when it is asked for.
constexpr int mostForPages = 300 * 1000;
constexpr int shortestWait = 300; // milliseconds without typing before something is counted

const char *const styleNames[] = {
    QT_TRANSLATE_NOOP("WordProc", "Text"),      QT_TRANSLATE_NOOP("WordProc", "Title"),
    QT_TRANSLATE_NOOP("WordProc", "Heading 1"), QT_TRANSLATE_NOOP("WordProc", "Heading 2"),
    QT_TRANSLATE_NOOP("WordProc", "Heading 3")};

// Gives each entry of a menu a letter of its own, whatever the language is: the first letter of a
// word if possible. An entry whose letters are all taken makes another one look for a new letter.
void giveLetters(const QList<QAction *> &actions)
{
    struct Choice {
        QAction *action;
        QString text;
        QList<int> places; // the best ones first
        int place = -1;
    };
    QList<Choice> entries;
    for (QAction *action : actions) {
        if (action->isSeparator() || action->text().isEmpty())
            continue;
        Choice entry{action, action->text().remove(QLatin1Char('&')), {}};
        for (const bool wanted : {true, false})
            for (int i = 0; i < entry.text.size(); i++) {
                const bool start = i == 0 || !entry.text[i - 1].isLetterOrNumber();
                if (entry.text[i].isLetterOrNumber() && start == wanted)
                    entry.places << i;
            }
        entries << entry;
    }
    QHash<QChar, int> owners;
    QSet<QChar> tried;
    const std::function<bool(int)> assign = [&](int n) {
        for (const int place : entries[n].places) {
            const QChar letter = entries[n].text[place].toLower();
            if (tried.contains(letter))
                continue;
            tried << letter;
            const auto owner = owners.constFind(letter);
            if (owner == owners.constEnd() || assign(*owner)) {
                owners.insert(letter, n);
                entries[n].place = place;
                return true;
            }
        }
        return false;
    };
    for (int n = 0; n < entries.size(); n++) {
        tried.clear();
        // First without disturbing the entries before.
        for (const int place : entries[n].places)
            if (entries[n].place < 0 && !owners.contains(entries[n].text[place].toLower())) {
                owners.insert(entries[n].text[place].toLower(), n);
                entries[n].place = place;
            }
        if (entries[n].place < 0)
            assign(n);
    }
    for (Choice &entry : entries)
        entry.action->setText(entry.place < 0 ? entry.text : entry.text.insert(entry.place, QLatin1Char('&')));
}

QString list(const QStringList &lines)
{
    return QStringLiteral("\n- ") + lines.join(QStringLiteral("\n- "));
}

} // namespace

MainWindow::MainWindow(const Services &services, QWidget *parent)
    : QMainWindow(parent), m(services), m_area(new QMdiArea), m_search(new SearchBar)
{
    setWindowTitle(QStringLiteral("WordProc"));
    setWindowIcon(programIcon());
    setAcceptDrops(true);
    resize(800, 600);
    m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_area->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    auto *middle = new QWidget;
    auto *layout = new QVBoxLayout(middle);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_area, 1);
    layout->addWidget(m_search);
    setCentralWidget(middle);

    makeStatusBar();
    makeFileMenu();
    makeEditMenu();
    makeFormatMenu();
    makeInsertMenus();
    makeSearchMenu();
    makeWindowMenu();
    makePreferencesMenu();
    makeHelpMenu();
    makeToolBars();

    connect(m_area, &QMdiArea::subWindowActivated, this, &MainWindow::documentActivated);
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, &MainWindow::updateEntries);
    connect(m_search, &SearchBar::next, this, [this] { find(true); });
    connect(m_search, &SearchBar::previous, this, [this] { find(false); });
    connect(m_search, &SearchBar::replace, this, &MainWindow::replaceOne);
    connect(m_search, &SearchBar::replaceAll, this, &MainWindow::replaceEverywhere);
    connect(m_search, &SearchBar::closed, this, [this] {
        m_search->hide();
        if (current())
            current()->editor()->setFocus();
    });
    m_copyTimer.setInterval(copyInterval);
    connect(&m_copyTimer, &QTimer::timeout, this, &MainWindow::keepCopies);
    m_copyTimer.start();
    m_countTimer.setSingleShot(true);
    m_countTimer.setInterval(shortestWait);
    connect(&m_countTimer, &QTimer::timeout, this, [this] {
        updateWords();
        m_pageTimer.start(); // begins to wait once more
    });
    m_pageTimer.setSingleShot(true);
    m_pageTimer.setInterval(shortestWait);
    connect(&m_pageTimer, &QTimer::timeout, this, &MainWindow::updatePages);
    connect(
        qApp, &QGuiApplication::commitDataRequest, this,
        [this](QSessionManager &manager) { commitSession(manager); }, Qt::DirectConnection);

    retranslate();
    documentActivated();
}

MainWindow::~MainWindow()
{
    // The documents end before the parts of this window that they report to.
    disconnect(m_area, nullptr, this, nullptr);
    for (DocumentWindow *window : m_documents)
        window->disconnect(this);
}

// --- Menus ---

QMenu *MainWindow::addMenu(QMenu *parent, const char *name, const char *text)
{
    QMenu *menu = parent ? parent->addMenu(QString()) : menuBar()->addMenu(QString());
    menu->setObjectName(QLatin1String(name));
    menu->setToolTipsVisible(true);
    m_menus << Submenu{menu, text};
    return menu;
}

QAction *MainWindow::add(QMenu *menu, const char *name, const char *text, Need need,
                         const std::function<void()> &run, const QList<QKeySequence> &keys,
                         std::optional<Icon> picture)
{
    auto *action = new QAction(this);
    action->setObjectName(QLatin1String(name));
    connect(action, &QAction::triggered, this, run);
    if (picture)
        action->setIcon(icon(*picture));
    // Desktops differ in their standard keys. One that has been given away already is left out,
    // because two entries with the same key would both stop working.
    QList<QKeySequence> free;
    for (const QKeySequence &key : keys)
        if (!key.isEmpty() && !m_usedKeys.contains(key) && !free.contains(key))
            free << key;
    m_usedKeys += free;
    action->setShortcuts(free);
    menu->addAction(action);
    addAction(action); // the key works although the entry is only in a menu
    m_entries << Entry{action, text, need};
    return action;
}

QAction *MainWindow::addChoice(QMenu *menu, const char *name, const char *text, Need need,
                               const std::function<void()> &run, QActionGroup *group,
                               const QList<QKeySequence> &keys, std::optional<Icon> picture)
{
    QAction *action = add(menu, name, text, need, run, keys, picture);
    action->setCheckable(true);
    if (group)
        group->addAction(action);
    return action;
}

void MainWindow::makeFileMenu()
{
    using Keys = QKeySequence;
    QMenu *menu = addMenu(nullptr, "file", QT_TRANSLATE_NOOP("WordProc", "File"));

    add(menu, "file.new", QT_TRANSLATE_NOOP("WordProc", "New"), Need::Nothing,
        [this] { newDocument(); }, Keys::keyBindings(Keys::New), Icon::New);
    add(menu, "file.open", QT_TRANSLATE_NOOP("WordProc", "Open..."), Need::Nothing,
        [this] { openWithDialog(); }, Keys::keyBindings(Keys::Open), Icon::Open);
    m_recentMenu = addMenu(menu, "file.recent", QT_TRANSLATE_NOOP("WordProc", "Open recent"));
    m_recentMenu->addSeparator();
    add(m_recentMenu, "file.recent.clear", QT_TRANSLATE_NOOP("WordProc", "Empty this list"),
        Need::Recent, [this] {
            m.settings.clearRecentFiles();
            storeSettings();
            updateRecent();
            say(i18n("The list of recent files is empty."));
        });
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::updateRecent);
    menu->addSeparator();
    add(menu, "file.save", QT_TRANSLATE_NOOP("WordProc", "Save"), Need::Document,
        [this] { save(current()); }, Keys::keyBindings(Keys::Save), Icon::Save);
    QList<Keys> saveAsKeys = Keys::keyBindings(Keys::SaveAs);
    if (saveAsKeys.isEmpty())
        saveAsKeys << Keys(QStringLiteral("Ctrl+Shift+S"));
    add(menu, "file.saveAs", QT_TRANSLATE_NOOP("WordProc", "Save as..."), Need::Document,
        [this] { saveAs(current()); }, saveAsKeys);
    QMenu *exports = addMenu(menu, "file.export", QT_TRANSLATE_NOOP("WordProc", "Export"));
    static const char *const names[] = {"file.export.odt", "file.export.html", "file.export.md",
                                        "file.export.txt", "file.export.pdf"};
    static const char *const texts[] = {QT_TRANSLATE_NOOP("WordProc", "OpenDocument (ODT)..."),
                                        QT_TRANSLATE_NOOP("WordProc", "Web page (HTML)..."),
                                        QT_TRANSLATE_NOOP("WordProc", "Markdown..."),
                                        QT_TRANSLATE_NOOP("WordProc", "Plain text (TXT)..."),
                                        QT_TRANSLATE_NOOP("WordProc", "PDF...")};
    for (Format format : allFormats())
        add(exports, names[int(format)], texts[int(format)], Need::Document,
            [this, format] { exportAs(format); });
    menu->addSeparator();
    add(menu, "file.pageSetup", QT_TRANSLATE_NOOP("WordProc", "Page setup..."), Need::Document,
        [this] { pageSetup(); });
    add(menu, "file.preview", QT_TRANSLATE_NOOP("WordProc", "Print preview..."), Need::Document,
        [this] { preview(); }, {Keys(QStringLiteral("Ctrl+Shift+P"))}, Icon::Preview);
    add(menu, "file.print", QT_TRANSLATE_NOOP("WordProc", "Print..."), Need::Document,
        [this] { print(); }, Keys::keyBindings(Keys::Print), Icon::Print);
    menu->addSeparator();
    add(menu, "file.close", QT_TRANSLATE_NOOP("WordProc", "Close"), Need::Document,
        [this] { closeDocuments({current()}); },
        Keys::keyBindings(Keys::Close) << Keys(QStringLiteral("Ctrl+W")));
    QList<Keys> quitKeys = Keys::keyBindings(Keys::Quit);
    if (quitKeys.isEmpty())
        quitKeys << Keys(QStringLiteral("Ctrl+Q"));
    QAction *quit = add(menu, "file.quit", QT_TRANSLATE_NOOP("WordProc", "Quit"), Need::Nothing,
                        [this] { close(); }, quitKeys);
    quit->setMenuRole(QAction::QuitRole);
}

void MainWindow::makeEditMenu()
{
    using Keys = QKeySequence;
    QMenu *menu = addMenu(nullptr, "edit", QT_TRANSLATE_NOOP("WordProc", "Edit"));

    add(menu, "edit.undo", QT_TRANSLATE_NOOP("WordProc", "Undo"), Need::Undo,
        [this] { current()->editor()->undo(); }, Keys::keyBindings(Keys::Undo), Icon::Undo);
    add(menu, "edit.redo", QT_TRANSLATE_NOOP("WordProc", "Redo"), Need::Redo,
        [this] { current()->editor()->redo(); }, Keys::keyBindings(Keys::Redo), Icon::Redo);
    menu->addSeparator();
    add(menu, "edit.cut", QT_TRANSLATE_NOOP("WordProc", "Cut"), Need::Selection,
        [this] { current()->editor()->cut(); }, Keys::keyBindings(Keys::Cut), Icon::Cut);
    add(menu, "edit.copy", QT_TRANSLATE_NOOP("WordProc", "Copy"), Need::Selection,
        [this] { current()->editor()->copy(); }, Keys::keyBindings(Keys::Copy), Icon::Copy);
    add(menu, "edit.paste", QT_TRANSLATE_NOOP("WordProc", "Paste"), Need::Paste,
        [this] { current()->editor()->paste(); }, Keys::keyBindings(Keys::Paste), Icon::Paste);
    add(menu, "edit.pasteText", QT_TRANSLATE_NOOP("WordProc", "Paste without formatting"),
        Need::PasteText, [this] { current()->editor()->pasteAsText(); },
        {Keys(QStringLiteral("Ctrl+Shift+V"))});
    add(menu, "edit.clear", QT_TRANSLATE_NOOP("WordProc", "Clear"), Need::Selection, [this] {
        QTextCursor cursor = current()->editor()->textCursor();
        cursor.removeSelectedText();
        current()->editor()->setTextCursor(cursor);
    });
    menu->addSeparator();
    add(menu, "edit.selectAll", QT_TRANSLATE_NOOP("WordProc", "Select all"), Need::Document,
        [this] { current()->editor()->selectAll(); }, Keys::keyBindings(Keys::SelectAll));
}

void MainWindow::makeFormatMenu()
{
    using Keys = QKeySequence;
    QMenu *menu = addMenu(nullptr, "format", QT_TRANSLATE_NOOP("WordProc", "Format"));

    const auto letter = [&](const char *name, const char *text, const QList<Keys> &keys, Icon picture,
                            const std::function<void(QTextCharFormat &, bool)> &set) {
        auto *action = addChoice(menu, name, text, Need::Document, [] {}, nullptr, keys, picture);
        connect(action, &QAction::triggered, this, [this, set](bool on) {
            QTextCharFormat format;
            set(format, on);
            mergeLetters(format);
        });
    };
    letter("format.bold", QT_TRANSLATE_NOOP("WordProc", "Bold"), Keys::keyBindings(Keys::Bold),
           Icon::Bold, [](QTextCharFormat &f, bool on) {
               f.setFontWeight(on ? QFont::Bold : QFont::Normal);
           });
    letter("format.italic", QT_TRANSLATE_NOOP("WordProc", "Italic"), Keys::keyBindings(Keys::Italic),
           Icon::Italic, [](QTextCharFormat &f, bool on) { f.setFontItalic(on); });
    letter("format.underline", QT_TRANSLATE_NOOP("WordProc", "Underline"),
           Keys::keyBindings(Keys::Underline), Icon::Underline,
           [](QTextCharFormat &f, bool on) { f.setFontUnderline(on); });
    letter("format.strikeOut", QT_TRANSLATE_NOOP("WordProc", "Strike through"),
           {Keys(QStringLiteral("Ctrl+Shift+X"))}, Icon::StrikeOut,
           [](QTextCharFormat &f, bool on) { f.setFontStrikeOut(on); });
    const auto script = [&](const char *name, const char *text, const QString &key,
                            QTextCharFormat::VerticalAlignment place) {
        auto *action =
            addChoice(menu, name, text, Need::Document, [] {}, nullptr, {Keys(key)});
        connect(action, &QAction::triggered, this, [this, place](bool on) {
            QTextCharFormat format;
            format.setVerticalAlignment(on ? place : QTextCharFormat::AlignNormal);
            mergeLetters(format);
        });
    };
    script("format.superscript", QT_TRANSLATE_NOOP("WordProc", "Superscript"),
           QStringLiteral("Ctrl+Shift+Up"), QTextCharFormat::AlignSuperScript);
    script("format.subscript", QT_TRANSLATE_NOOP("WordProc", "Subscript"),
           QStringLiteral("Ctrl+Shift+Down"), QTextCharFormat::AlignSubScript);
    add(menu, "format.font", QT_TRANSLATE_NOOP("WordProc", "Font"), Need::Document, [this] {
        m_font->setFocus();
        m_font->lineEdit()->selectAll();
    });
    add(menu, "format.size", QT_TRANSLATE_NOOP("WordProc", "Size"), Need::Document, [this] {
        m_size->setFocus();
        m_size->selectAll();
    });
    add(menu, "format.colour", QT_TRANSLATE_NOOP("WordProc", "Text colour..."), Need::Document,
        [this] { chooseColour(false); }, {}, Icon::TextColour);
    add(menu, "format.background", QT_TRANSLATE_NOOP("WordProc", "Background colour..."),
        Need::Document, [this] { chooseColour(true); }, {}, Icon::Highlight);
    add(menu, "format.noColours", QT_TRANSLATE_NOOP("WordProc", "Without colours"), Need::Document,
        [this] {
            changeLetters([](QTextCursor &cursor) {
                changeCharacterFormat(cursor, [](QTextCharFormat &f) {
                    f.clearForeground();
                    f.clearBackground();
                });
            });
        });
    add(menu, "format.clear", QT_TRANSLATE_NOOP("WordProc", "Clear formatting"), Need::Document,
        [this] { changeLetters([](QTextCursor &cursor) { clearCharacterFormat(cursor); }); },
        {Keys(QStringLiteral("Ctrl+M"))});
    menu->addSeparator();

    QMenu *styles = addMenu(menu, "format.style", QT_TRANSLATE_NOOP("WordProc", "Paragraph style"));
    auto *styleGroup = new QActionGroup(this);
    static const char *const styleIds[] = {"format.style.text", "format.style.title",
                                           "format.style.heading1", "format.style.heading2",
                                           "format.style.heading3"};
    for (int i = 0; i < 5; i++)
        addChoice(styles, styleIds[i], styleNames[i], Need::Document,
                  [this, i] {
                      changeParagraphs([i](const QTextCursor &cursor) {
                          setParagraphStyle(cursor, ParagraphStyle(i));
                      });
                  },
                  styleGroup, {Keys(QStringLiteral("Ctrl+Alt+%1").arg(i == 1 ? 9 : qMax(0, i - 1)))});
    styleGroup->setExclusive(true);

    QMenu *alignments = addMenu(menu, "format.align", QT_TRANSLATE_NOOP("WordProc", "Alignment"));
    auto *alignGroup = new QActionGroup(this);
    const auto align = [&](const char *name, const char *text, const QString &key, Icon picture,
                           Qt::Alignment alignment) {
        addChoice(alignments, name, text, Need::Document,
                  [this, alignment] {
                      changeParagraphs([alignment](QTextCursor cursor) {
                          QTextBlockFormat format;
                          format.setAlignment(alignment);
                          cursor.mergeBlockFormat(format);
                      });
                  },
                  alignGroup, {Keys(key)}, picture);
    };
    align("format.align.left", QT_TRANSLATE_NOOP("WordProc", "Left"), QStringLiteral("Ctrl+L"),
          Icon::AlignLeft, Qt::AlignLeft);
    align("format.align.centre", QT_TRANSLATE_NOOP("WordProc", "Centre"), QStringLiteral("Ctrl+E"),
          Icon::AlignCentre, Qt::AlignHCenter);
    align("format.align.right", QT_TRANSLATE_NOOP("WordProc", "Right"), QStringLiteral("Ctrl+R"),
          Icon::AlignRight, Qt::AlignRight);
    align("format.align.justify", QT_TRANSLATE_NOOP("WordProc", "Justified"),
          QStringLiteral("Ctrl+J"), Icon::Justify, Qt::AlignJustify);

    QMenu *spacing = addMenu(menu, "format.spacing", QT_TRANSLATE_NOOP("WordProc", "Line spacing"));
    auto *spacingGroup = new QActionGroup(this);
    static const char *const spacingIds[] = {"format.spacing.100", "format.spacing.115",
                                             "format.spacing.150", "format.spacing.200"};
    static const char *const spacingTexts[] = {QT_TRANSLATE_NOOP("WordProc", "Single"), "", "",
                                               QT_TRANSLATE_NOOP("WordProc", "Double")};
    const double factors[] = {1, 1.15, 1.5, 2};
    for (int i = 0; i < 4; i++) {
        const double factor = factors[i];
        QAction *action = addChoice(
            spacing, spacingIds[i], spacingTexts[i], Need::Document,
            [this, factor] {
                changeParagraphs(
                    [factor](const QTextCursor &cursor) { setLineSpacing(cursor, factor); });
            },
            spacingGroup);
        action->setProperty("factor", factor);
        action->setText(QLocale().toString(factor));
    }
    addChoice(menu, "format.bullets", QT_TRANSLATE_NOOP("WordProc", "Bullet list"), Need::Document,
              [this] {
                  changeParagraphs([](const QTextCursor &cursor) { toggleList(cursor, false); });
              },
              nullptr, {Keys(QStringLiteral("Ctrl+Shift+L"))}, Icon::Bullets);
    addChoice(menu, "format.numbers", QT_TRANSLATE_NOOP("WordProc", "Numbered list"), Need::Document,
              [this] {
                  changeParagraphs([](const QTextCursor &cursor) { toggleList(cursor, true); });
              },
              nullptr, {Keys(QStringLiteral("Ctrl+Shift+N"))}, Icon::Numbers);
    add(menu, "format.indent", QT_TRANSLATE_NOOP("WordProc", "Indent more"), Need::Document,
        [this] { changeParagraphs([](const QTextCursor &cursor) { changeIndent(cursor, 1); }); },
        {Keys(QStringLiteral("Ctrl+Alt+Right"))}, Icon::Indent);
    add(menu, "format.outdent", QT_TRANSLATE_NOOP("WordProc", "Indent less"), Need::Document,
        [this] { changeParagraphs([](const QTextCursor &cursor) { changeIndent(cursor, -1); }); },
        {Keys(QStringLiteral("Ctrl+Alt+Left"))}, Icon::Outdent);
}

void MainWindow::makeInsertMenus()
{
    using Keys = QKeySequence;
    QMenu *menu = addMenu(nullptr, "insert", QT_TRANSLATE_NOOP("WordProc", "Insert"));
    add(menu, "insert.picture", QT_TRANSLATE_NOOP("WordProc", "Picture..."), Need::Document,
        [this] { insertPicture(); }, {}, Icon::Picture);
    add(menu, "insert.link", QT_TRANSLATE_NOOP("WordProc", "Link..."), Need::Document,
        [this] { insertLink(); }, {Keys(QStringLiteral("Ctrl+K"))}, Icon::Link);
    add(menu, "insert.pageBreak", QT_TRANSLATE_NOOP("WordProc", "Page break"), Need::Document,
        [this] {
            QTextCursor cursor = current()->editor()->textCursor();
            insertPageBreak(cursor);
            current()->editor()->setTextCursor(cursor);
            current()->editor()->setFocus();
        },
        {Keys(QStringLiteral("Ctrl+Return"))});

    QMenu *table = addMenu(nullptr, "table", QT_TRANSLATE_NOOP("WordProc", "Table"));
    add(table, "table.insert", QT_TRANSLATE_NOOP("WordProc", "Insert a table..."), Need::Document,
        [this] { insertTableHere(); }, {}, Icon::Table);
    table->addSeparator();
    add(table, "table.rowAbove", QT_TRANSLATE_NOOP("WordProc", "Row above"), Need::Table, [this] {
        changeTable([](QTextTable *t, const QTextTableCell &cell) { t->insertRows(cell.row(), 1); });
    });
    add(table, "table.rowBelow", QT_TRANSLATE_NOOP("WordProc", "Row below"), Need::Table, [this] {
        changeTable([](QTextTable *t, const QTextTableCell &cell) {
            t->insertRows(cell.row() + cell.rowSpan(), 1);
        });
    });
    add(table, "table.columnLeft", QT_TRANSLATE_NOOP("WordProc", "Column to the left"), Need::Table,
        [this] {
            changeTable([](QTextTable *t, const QTextTableCell &cell) {
                t->insertColumns(cell.column(), 1);
            });
        });
    add(table, "table.columnRight", QT_TRANSLATE_NOOP("WordProc", "Column to the right"),
        Need::Table, [this] {
            changeTable([](QTextTable *t, const QTextTableCell &cell) {
                t->insertColumns(cell.column() + cell.columnSpan(), 1);
            });
        });
    add(table, "table.deleteRow", QT_TRANSLATE_NOOP("WordProc", "Delete the row"), Need::Table,
        [this] {
            changeTable([](QTextTable *t, const QTextTableCell &cell) {
                t->removeRows(cell.row(), 1);
            });
        });
    add(table, "table.deleteColumn", QT_TRANSLATE_NOOP("WordProc", "Delete the column"), Need::Table,
        [this] {
            changeTable([](QTextTable *t, const QTextTableCell &cell) {
                t->removeColumns(cell.column(), 1);
            });
        });
}

void MainWindow::makeSearchMenu()
{
    using Keys = QKeySequence;
    QMenu *menu = addMenu(nullptr, "search", QT_TRANSLATE_NOOP("WordProc", "Search"));
    add(menu, "search.find", QT_TRANSLATE_NOOP("WordProc", "Find..."), Need::Document,
        [this] { openSearch(false); }, Keys::keyBindings(Keys::Find), Icon::Find);
    add(menu, "search.next", QT_TRANSLATE_NOOP("WordProc", "Find next"), Need::Document,
        [this] { find(true); }, Keys::keyBindings(Keys::FindNext), Icon::Next);
    add(menu, "search.previous", QT_TRANSLATE_NOOP("WordProc", "Find previous"), Need::Document,
        [this] { find(false); }, Keys::keyBindings(Keys::FindPrevious), Icon::Previous);
    QList<Keys> replaceKeys = Keys::keyBindings(Keys::Replace);
    replaceKeys << Keys(QStringLiteral("Ctrl+H"));
    add(menu, "search.replace", QT_TRANSLATE_NOOP("WordProc", "Replace..."), Need::Document,
        [this] { openSearch(true); }, replaceKeys, Icon::Replace);
    menu->addSeparator();
    add(menu, "search.goTo", QT_TRANSLATE_NOOP("WordProc", "Go to..."), Need::Document,
        [this] { goTo(); }, {Keys(QStringLiteral("F5"))});
}

void MainWindow::makeWindowMenu()
{
    using Keys = QKeySequence;
    QMenu *menu = addMenu(nullptr, "window", QT_TRANSLATE_NOOP("WordProc", "Window"));
    m_windowMenu = menu;
    add(menu, "window.next", QT_TRANSLATE_NOOP("WordProc", "Next"), Need::OtherDocument,
        [this] { m_area->activateNextSubWindow(); }, {Keys(QStringLiteral("Ctrl+Tab"))});
    add(menu, "window.previous", QT_TRANSLATE_NOOP("WordProc", "Previous"), Need::OtherDocument,
        [this] { m_area->activatePreviousSubWindow(); }, {Keys(QStringLiteral("Ctrl+Shift+Tab"))});
    menu->addSeparator();
    add(menu, "window.maximize", QT_TRANSLATE_NOOP("WordProc", "Maximize"), Need::Document,
        [this] { frameOf(current())->showMaximized(); });
    add(menu, "window.minimize", QT_TRANSLATE_NOOP("WordProc", "Minimize"), Need::Document,
        [this] { frameOf(current())->showMinimized(); });
    add(menu, "window.tile", QT_TRANSLATE_NOOP("WordProc", "Tile"), Need::Document,
        [this] { m_area->tileSubWindows(); });
    add(menu, "window.cascade", QT_TRANSLATE_NOOP("WordProc", "Cascade"), Need::Document,
        [this] { m_area->cascadeSubWindows(); });
    menu->addSeparator();
    add(menu, "window.close", QT_TRANSLATE_NOOP("WordProc", "Close"), Need::Document,
        [this] { closeDocuments({current()}); });
    add(menu, "window.closeAll", QT_TRANSLATE_NOOP("WordProc", "Close all"), Need::Document,
        [this] { closeDocuments(m_documents); }, {Keys(QStringLiteral("Ctrl+Shift+W"))});
    m_windowSeparator = menu->addSeparator();
}

void MainWindow::makePreferencesMenu()
{
    QMenu *menu = addMenu(nullptr, "preferences", QT_TRANSLATE_NOOP("WordProc", "Preferences"));

    QMenu *languages = addMenu(menu, "preferences.language", QT_TRANSLATE_NOOP("WordProc", "Language"));
    auto *languageGroup = new QActionGroup(this);
    static const char *const languageIds[] = {"language.en", "language.de", "language.fr",
                                              "language.it", "language.es", "language.nl"};
    const QStringList codes = languageCodes();
    for (int i = 0; i < codes.size(); i++) {
        const QString code = codes[i];
        QAction *action = addChoice(languages, languageIds[i], "", Need::Nothing,
                                    [this, code] {
                                        setLanguage(code);
                                        m.settings.setLanguage(code);
                                        storeSettings();
                                    },
                                    languageGroup);
        action->setText(languageName(code));
    }

    QMenu *themes = addMenu(menu, "preferences.theme", QT_TRANSLATE_NOOP("WordProc", "Theme"));
    auto *themeGroup = new QActionGroup(this);
    const auto theme = [&](const char *name, const char *text, const QString &key) {
        QAction *action = addChoice(themes, name, text, Need::Nothing,
                                    [this, key] {
                                        m.settings.setTheme(key);
                                        applyAppearance();
                                        storeSettings();
                                    },
                                    themeGroup);
        action->setProperty("theme", key);
        return action;
    };
    theme("theme.system", QT_TRANSLATE_NOOP("WordProc", "System"), QString());
    for (const QString &key : Appearance::themes()) {
        QAction *action = theme("theme", "", key);
        action->setObjectName(QStringLiteral("theme.") + key);
        action->setText(forMenu(key));
    }

    QMenu *colours = addMenu(menu, "preferences.mode", QT_TRANSLATE_NOOP("WordProc", "Dark mode"));
    auto *modeGroup = new QActionGroup(this);
    const auto mode = [&](const char *name, const char *text, Settings::Mode which) {
        addChoice(colours, name, text, Need::Nothing,
                  [this, which] {
                      m.settings.setMode(which);
                      applyAppearance();
                      storeSettings();
                  },
                  modeGroup)
            ->setProperty("mode", int(which));
    };
    mode("mode.system", QT_TRANSLATE_NOOP("WordProc", "Like the system"), Settings::Mode::System);
    mode("mode.light", QT_TRANSLATE_NOOP("WordProc", "Light"), Settings::Mode::Light);
    mode("mode.dark", QT_TRANSLATE_NOOP("WordProc", "Dark"), Settings::Mode::Dark);
}

void MainWindow::makeHelpMenu()
{
    QMenu *menu = addMenu(nullptr, "help", QT_TRANSLATE_NOOP("WordProc", "Help"));
    add(menu, "help.shortcuts", QT_TRANSLATE_NOOP("WordProc", "Shortcuts"), Need::Nothing,
        [this] { showShortcuts(); }, {QKeySequence(QStringLiteral("F1"))});
    menu->addSeparator();
    add(menu, "help.about", QT_TRANSLATE_NOOP("WordProc", "About WordProc"), Need::Nothing,
        [this] { showAbout(); })
        ->setMenuRole(QAction::AboutRole);
    add(menu, "help.aboutQt", QT_TRANSLATE_NOOP("WordProc", "About Qt"), Need::Nothing,
        [this] { m.dialogs.aboutQt(this); })
        ->setMenuRole(QAction::AboutQtRole);
}

void MainWindow::makeToolBars()
{
    const auto put = [this](QToolBar *bar, std::initializer_list<const char *> names) {
        for (const char *name : names) {
            if (*name)
                bar->addAction(findChild<QAction *>(QLatin1String(name)));
            else
                bar->addSeparator();
        }
    };
    m_mainBar = addToolBar(QString());
    m_mainBar->setObjectName(QStringLiteral("mainBar"));
    m_mainBar->setIconSize(QSize(20, 20));
    put(m_mainBar, {"file.new", "file.open", "file.save", "", "file.preview", "file.print", "",
                    "edit.undo", "edit.redo", "", "edit.cut", "edit.copy", "edit.paste", "",
                    "search.find", "search.replace", "", "table.insert", "insert.picture",
                    "insert.link"});
    addToolBarBreak();
    m_formatBar = addToolBar(QString());
    m_formatBar->setObjectName(QStringLiteral("formatBar"));
    m_formatBar->setIconSize(QSize(20, 20));

    m_style = new QComboBox;
    m_style->setObjectName(QStringLiteral("style"));
    for (int i = 0; i < 5; i++)
        m_style->addItem(QString());
    m_style->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    // Only what the user does is used: these signals are not sent when the program shows a format.
    connect(m_style, QOverload<int>::of(&QComboBox::activated), this, [this](int i) {
        changeParagraphs(
            [i](const QTextCursor &cursor) { setParagraphStyle(cursor, ParagraphStyle(i)); });
    });
    m_font = new QFontComboBox;
    m_font->setObjectName(QStringLiteral("font"));
    m_font->setInsertPolicy(QComboBox::NoInsert);
    m_font->setMinimumContentsLength(14);
    m_font->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    const auto useFont = [this] {
        const QString family = m_font->currentText().trimmed();
        if (current() && !family.isEmpty() &&
            characterState(current()->editor()->textCursor()).family != family) {
            QTextCharFormat format;
            setFontFamilies(format, {family});
            mergeLetters(format);
        } else if (current()) {
            updateFormat();
            current()->editor()->setFocus();
        }
    };
    connect(m_font, QOverload<int>::of(&QComboBox::activated), this, useFont);
    connect(m_font->lineEdit(), &QLineEdit::returnPressed, this, useFont);
    m_size = new SizeBox;
    m_size->setObjectName(QStringLiteral("size"));
    connect(m_size, &SizeBox::chosen, this, [this](double size) {
        if (!current())
            return;
        QTextCharFormat format;
        format.setFontPointSize(size);
        const bool inField = m_size->hasFocus();
        mergeLetters(format);
        if (inField)
            m_size->setFocus(); // the arrows can be used again; Enter goes back to the text
    });
    connect(m_size, &SizeBox::finished, this, [this] {
        if (current())
            current()->editor()->setFocus();
    });
    connect(m_size, &SizeBox::refused, this,
            [this] { say(i18n("Sizes go from %1 to %2.").arg(smallestSize).arg(largestSize)); });
    m_formatBar->addWidget(m_style);
    m_formatBar->addWidget(m_font);
    m_formatBar->addWidget(m_size);
    m_formatBar->addSeparator();
    put(m_formatBar, {"format.bold", "format.italic", "format.underline", "format.strikeOut",
                      "format.colour", "format.background", "", "format.align.left",
                      "format.align.centre", "format.align.right", "format.align.justify", "",
                      "format.bullets", "format.numbers", "format.outdent", "format.indent"});
}

void MainWindow::makeStatusBar()
{
    m_position = new QLabel;
    m_counts = new QLabel;
    m_position->setObjectName(QStringLiteral("position"));
    m_counts->setObjectName(QStringLiteral("counts"));
    statusBar()->addPermanentWidget(m_position);
    statusBar()->addPermanentWidget(m_counts);
}

// --- Languages ---

void MainWindow::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::LanguageChange)
        retranslate();
    QMainWindow::changeEvent(event);
}

void MainWindow::setLanguage(const QString &code)
{
    // Installing it again tells all windows that their texts have changed.
    QCoreApplication::removeTranslator(&m.translation);
    m.translation.load(code);
    QLocale::setDefault(code == QLocale::system().name().left(2) ? QLocale::system() : QLocale(code));
    QCoreApplication::installTranslator(&m.translation);
    QCoreApplication::removeTranslator(&m_qtTexts);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QString directory = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
#else
    const QString directory = QLibraryInfo::location(QLibraryInfo::TranslationsPath);
#endif
    if (m_qtTexts.load(QStringLiteral("qtbase_") + m.translation.language(), directory))
        QCoreApplication::installTranslator(&m_qtTexts);
    if (QAction *action = findChild<QAction *>(QStringLiteral("language.") + m.translation.language()))
        action->setChecked(true);
}

void MainWindow::retranslate()
{
    for (const Submenu &submenu : m_menus) {
        submenu.menu->setTitle(i18n(submenu.text));
        submenu.menu->menuAction()->setText(i18n(submenu.text));
    }
    for (const Entry &entry : m_entries) {
        QAction *action = entry.action;
        if (*entry.text)
            action->setText(i18n(entry.text));
        else if (action->property("factor").isValid())
            action->setText(QLocale().toString(action->property("factor").toDouble()));
        QString tip = action->text().remove(QStringLiteral("..."));
        if (!action->shortcut().isEmpty())
            tip += QStringLiteral(" (%1)").arg(
                action->shortcut().toString(QKeySequence::NativeText));
        action->setToolTip(tip);
    }
    giveLetters(menuBar()->actions());
    for (const Submenu &submenu : m_menus)
        if (submenu.menu != m_recentMenu && submenu.menu != m_windowMenu)
            giveLetters(submenu.menu->actions());

    m_mainBar->setWindowTitle(i18n("Files and editing"));
    m_formatBar->setWindowTitle(i18n("Formatting"));
    m_style->setAccessibleName(i18n("Paragraph style"));
    m_style->setToolTip(i18n("Paragraph style"));
    m_font->setAccessibleName(i18n("Font"));
    m_font->setToolTip(i18n("Font"));
    m_size->setAccessibleName(i18n("Size"));
    m_size->setToolTip(i18n("Size"));
    m_area->setAccessibleName(i18n("Documents"));
    for (int i = 0; i < 5; i++)
        m_style->setItemText(i, i18n(styleNames[i]));
    updateRecent();
    updateTitles();
    updateFormat();
    updateWords();
}

// --- State of the menus and controls ---

void MainWindow::say(const QString &text)
{
    statusBar()->showMessage(text, 10000);
}

void MainWindow::updateEntries()
{
    const DocumentWindow *window = current();
    const Editor *editor = window ? window->editor() : nullptr;

    for (const Entry &entry : m_entries) {
        bool enabled = window != nullptr;
        switch (entry.need) {
        case Need::Nothing:
            enabled = true;
            break;
        case Need::Document:
            break;
        case Need::Selection:
            enabled = editor && editor->textCursor().hasSelection();
            break;
        case Need::Undo:
            enabled = editor && editor->document()->isUndoAvailable();
            break;
        case Need::Redo:
            enabled = editor && editor->document()->isRedoAvailable();
            break;
        case Need::Paste:
            enabled = editor && editor->canPaste();
            break;
        case Need::PasteText:
            enabled = editor && editor->canPasteAsText();
            break;
        case Need::Table:
            enabled = editor && editor->textCursor().currentTable();
            break;
        case Need::OtherDocument:
            enabled = m_documents.size() > 1;
            break;
        case Need::Recent:
            enabled = !m.settings.recentFiles().isEmpty();
            break;
        }
        entry.action->setEnabled(enabled);
    }
    m_style->setEnabled(window);
    m_font->setEnabled(window);
    m_size->setEnabled(window);
    m_search->setReplaceEnabled(window);
}

void MainWindow::updateFormat()
{
    const DocumentWindow *window = current();
    if (!window) {
        m_font->setCurrentIndex(-1);
        m_font->setEditText(QString());
        m_size->setSize(0);
        m_style->setCurrentIndex(-1);
        for (const Entry &entry : m_entries)
            if (entry.need == Need::Document && entry.action->isCheckable() && !entry.action->actionGroup())
                entry.action->setChecked(false);
        return;
    }
    const QTextCursor cursor = window->editor()->textCursor();
    const CharacterState letters = characterState(cursor);
    const ParagraphState paragraph = paragraphState(cursor);
    const auto check = [this](const char *name, bool on) {
        findChild<QAction *>(QLatin1String(name))->setChecked(on);
    };

    if (m_font->currentText() != letters.family && !m_font->lineEdit()->isModified()) {
        const int known = m_font->findText(letters.family);
        m_font->setCurrentIndex(letters.family.isEmpty() ? -1 : known);
        m_font->setEditText(letters.family);
    }
    m_size->setSize(letters.size);
    check("format.bold", letters.bold);
    check("format.italic", letters.italic);
    check("format.underline", letters.underline);
    check("format.strikeOut", letters.strikeOut);
    check("format.superscript", letters.superscript);
    check("format.subscript", letters.subscript);
    check("format.bullets", paragraph.bullets);
    check("format.numbers", paragraph.numbers);
    check("format.align.left", paragraph.alignment == Qt::AlignLeft);
    check("format.align.centre", paragraph.alignment == Qt::AlignHCenter);
    check("format.align.right", paragraph.alignment == Qt::AlignRight);
    check("format.align.justify", paragraph.alignment == Qt::AlignJustify);
    const auto choose = [&](const QString &menu, const std::function<bool(QAction *)> &fits) {
        // Other values than those of the menu can come from a file; then nothing is marked.
        const QList<QAction *> actions = findChild<QMenu *>(menu)->actions();
        if (actions.isEmpty())
            return;
        QActionGroup *group = actions.first()->actionGroup();
        group->setExclusive(false);
        for (QAction *action : actions)
            action->setChecked(fits(action));
        group->setExclusive(true);
    };
    choose(QStringLiteral("format.spacing"), [&](QAction *action) {
        return qAbs(action->property("factor").toDouble() - paragraph.lineSpacing) < 0.001;
    });
    const int style = paragraph.style == ParagraphStyle::OtherHeading ? -1 : int(paragraph.style);
    const QList<QAction *> styles = findChild<QMenu *>(QStringLiteral("format.style"))->actions();
    choose(QStringLiteral("format.style"),
           [&](QAction *action) { return styles.indexOf(action) == style; });
    m_style->setCurrentIndex(style);
}

QString MainWindow::titleOf(const DocumentWindow *window) const
{
    QString title = shownName(window->name());
    for (const DocumentWindow *other : m_documents)
        if (other != window && other->name() == window->name()) {
            title = QStringLiteral("(%1) %2").arg(window->number()).arg(title);
            break;
        }
    return window->isChanged() ? title + QLatin1Char('*') : title;
}

void MainWindow::updateTitles()
{
    qDeleteAll(m_windowActions);
    m_windowActions.clear();
    m_windowSeparator->setVisible(!m_documents.isEmpty());

    QList<QAction *> fixed = m_windowMenu->actions();
    giveLetters(fixed);
    int n = 0;
    for (DocumentWindow *window : m_documents) {
        const QString title = titleOf(window);
        QMdiSubWindow *frame = frameOf(window);
        window->setWindowTitle(forTitle(title));
        window->setToolTip(QString());
        window->editor()->setAccessibleName(title);
        if (frame)
            frame->setWindowTitle(forTitle(title));

        n++;
        const QString number = n < 10 ? QStringLiteral("&%1  ").arg(n) : QStringLiteral("%1  ").arg(n);
        auto *action = new QAction(number + forMenu(title), m_windowMenu);
        const QString path = window->document().file.path;
        action->setToolTip(path.isEmpty() ? title : shownPath(path));
        action->setCheckable(true);
        action->setChecked(window == current());
        connect(action, &QAction::triggered, this, [this, window] {
            bringToFront(window);
            updateTitles(); // the mark stays where it is if the same one was chosen
        }, Qt::QueuedConnection);
        m_windowMenu->addAction(action);
        m_windowActions << action;
    }
}

void MainWindow::updateRecent()
{
    qDeleteAll(m_recentActions);
    m_recentActions.clear();
    QAction *before = m_recentMenu->actions().value(0);
    int n = 0;
    for (const QString &path : m.settings.recentFiles()) {
        n++;
        auto *action = new QAction(
            QStringLiteral("&%1  %2").arg(n % 10).arg(forMenu(shownName(QFileInfo(path).fileName()))),
            m_recentMenu);
        action->setToolTip(shownPath(path));
        action->setEnabled(QFileInfo::exists(path));
        connect(action, &QAction::triggered, this, [this, path] { openFiles({path}); },
                Qt::QueuedConnection);
        m_recentMenu->insertAction(before, action);
        m_recentActions << action;
    }
    giveLetters({m_recentMenu->actions().last()});
    updateEntries();
}

void MainWindow::updatePosition()
{
    DocumentWindow *window = current();
    if (!window) {
        m_position->clear();
        return;
    }
    const QTextCursor cursor = window->editor()->textCursor();
    QString text = i18n("Paragraph %1, column %2")
                       .arg(cursor.blockNumber() + 1)
                       .arg(cursor.positionInBlock() + 1);
    if (window->pagesAreKnown())
        text += QStringLiteral(", ") + i18n("page %1 of %2")
                                           .arg(window->pages().pageOf(cursor.position()))
                                           .arg(window->pages().count());
    m_position->setText(text);
}

void MainWindow::updateWords()
{
    DocumentWindow *window = current();
    if (!window) {
        m_counts->clear();
        updatePosition();
        return;
    }
    const auto counted = [](const QString &text) {
        const int words = countWords(text);
        const QString letters = QString(text).remove(QLatin1Char('\n'));
        // What the user sees as one character can be two units.
        int characters = 0;
        for (const QChar c : letters)
            characters += !c.isLowSurrogate();
        return i18n("%n word(s)", words) + QStringLiteral(", ") + i18n("%n character(s)", characters);
    };
    const QTextCursor cursor = window->editor()->textCursor();
    QString text;
    if (cursor.hasSelection()) {
        text = i18n("Selected: %1").arg(counted(selectedText(cursor)));
    } else {
        text = counted(plainText(window->document()));
    }
    m_counts->setText(text);
    updatePosition();
}

void MainWindow::updatePages()
{
    DocumentWindow *window = current();
    if (window && !window->pagesAreKnown() && window->document().characterCount() <= mostForPages) {
        QElapsedTimer timer;
        timer.start();
        window->pages();
        // The longer it takes, the longer a pause in the typing must be before it is done again.
        m_pageTimer.setInterval(qMax(shortestWait, 10 * int(timer.elapsed())));
    }
    updatePosition();
}

void MainWindow::documentActivated()
{
    updateEntries();
    updateFormat();
    updateTitles();
    updatePosition();
    m_countTimer.start();
}

// --- Documents ---

QMdiSubWindow *MainWindow::frameOf(const DocumentWindow *window) const
{
    return window ? qobject_cast<QMdiSubWindow *>(window->parentWidget()) : nullptr;
}

DocumentWindow *MainWindow::current() const
{
    const QMdiSubWindow *frame = m_area->currentSubWindow();
    auto *window = frame ? qobject_cast<DocumentWindow *>(frame->widget()) : nullptr;
    return m_documents.contains(window) ? window : nullptr;
}

void MainWindow::bringToFront(DocumentWindow *window)
{
    QMdiSubWindow *frame = frameOf(window);
    if (!frame || !m_documents.contains(window))
        return;
    if (frame->isMinimized())
        frame->showNormal();
    m_area->setActiveSubWindow(frame);
    window->editor()->setFocus();
}

DocumentWindow *MainWindow::addDocument(std::unique_ptr<Document> document)
{
    const bool maximized = m_documents.isEmpty() ||
                           (current() && frameOf(current())->isMaximized());
    auto *window = new DocumentWindow(std::move(document), m_nextNumber++);
    m_documents << window;
    Editor *editor = window->editor();
    window->mayClose = [this, window] {
        // The button in the frame: the same questions as the menu.
        QTimer::singleShot(0, window, [this, window] { closeDocuments({window}); });
        return false;
    };
    connect(window, &DocumentWindow::stateChanged, this, [this] {
        updateTitles();
        updatePosition();
        m_countTimer.start();
        m_pageTimer.stop();
    });
    connect(editor, &QTextEdit::undoAvailable, this, &MainWindow::updateEntries);
    connect(editor, &QTextEdit::redoAvailable, this, &MainWindow::updateEntries);
    connect(editor, &QTextEdit::cursorPositionChanged, this, [this] {
        updateEntries();
        updateFormat();
        updatePosition();
    });
    connect(editor, &QTextEdit::selectionChanged, this, [this] {
        updateEntries();
        updateFormat();
        m_countTimer.start();
    });
    connect(editor, &QTextEdit::currentCharFormatChanged, this, [this] { updateFormat(); });
    connect(editor, &QTextEdit::textChanged, this, [this] {
        updateFormat();
        m_countTimer.start();
        m_pageTimer.stop();
    });

    QMdiSubWindow *frame = m_area->addSubWindow(window);
    frame->setWindowIcon(windowIcon());
    // The menu of the frame has the key for closing too, and then neither of the two would work.
    for (QAction *action : frame->systemMenu()->actions())
        action->setShortcuts(QList<QKeySequence>());
    if (maximized)
        frame->showMaximized();
    else
        frame->show();
    m_area->setActiveSubWindow(frame);
    editor->setFocus();
    documentActivated();
    return window;
}

DocumentWindow *MainWindow::newDocument()
{
    auto document = std::make_unique<Document>();
    document->startEditing();
    return addDocument(std::move(document));
}

DocumentWindow *MainWindow::findOpen(const QString &path) const
{
    const QString identity = pathIdentity(path);
    for (DocumentWindow *window : m_documents)
        if (!window->document().file.path.isEmpty() &&
            pathIdentity(window->document().file.path) == identity)
            return window;
    return nullptr;
}

QString MainWindow::openPath(const QString &path, bool create, QStringList &notes)
{
    if (DocumentWindow *open = findOpen(path)) {
        bringToFront(open);
        return QString();
    }
    const QString name = shownName(QFileInfo(path).fileName());
    if (create && !QFileInfo::exists(path) && !QFileInfo(path).isSymLink()) {
        auto document = std::make_unique<Document>();
        const Format format = formatFromFileName(path).value_or(Format::Text);
        document->file.path = QFileInfo(path).absoluteFilePath();
        document->file.format = isReadable(format) ? format : Format::Odt;
        if (!isReadable(format))
            document->file.path = exportName(document->file.path, Format::Odt);
        document->startEditing();
        addDocument(std::move(document));
        return QString();
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    Loaded loaded = loadFile(path);
    QApplication::restoreOverrideCursor();
    if (!loaded.document)
        return loaded.error;
    if (loaded.isUnknownText &&
        m.dialogs.ask(this, i18n("%1 has an unknown extension. Open it as plain text?").arg(name),
                      {i18n("Open as text"), i18n("Cancel")}) != 0)
        return QString();
    for (const QString &note : loaded.notes)
        notes << name + QStringLiteral(": ") + note;
    if (!loaded.document->file.lostParts.isEmpty()) {
        QStringList parts;
        for (const QString &part : loaded.document->file.lostParts)
            parts << i18n(part.toUtf8().constData());
        notes << i18n("%1 contains parts that WordProc does not know. They are not shown, and saving "
                      "the file would lose them: %2")
                     .arg(name, parts.join(QStringLiteral(", ")));
    }
    DocumentWindow *window = addDocument(std::move(loaded.document));
    m.settings.addRecentFile(window->document().file.path);
    return QString();
}

void MainWindow::openFiles(const QStringList &paths, bool create)
{
    QStringList failures, notes;
    for (const QString &path : paths) {
        const QString error = openPath(path, create, notes);
        if (!error.isEmpty())
            failures << shownPath(path) + QStringLiteral(": ") + error;
    }
    storeSettings();
    updateRecent();
    if (!failures.isEmpty())
        m.dialogs.warn(this, i18n("These files could not be opened:") + list(failures));
    if (!notes.isEmpty())
        m.dialogs.inform(this, notes.join(QStringLiteral("\n\n")));
}

QString MainWindow::startDirectory() const
{
    if (current() && !current()->document().file.path.isEmpty())
        return QFileInfo(current()->document().file.path).absolutePath();
    const QStringList recent = m.settings.recentFiles();
    if (!recent.isEmpty() && QFileInfo(recent.first()).absoluteDir().exists())
        return QFileInfo(recent.first()).absolutePath();
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(documents).exists() ? documents : QDir::homePath();
}

void MainWindow::openWithDialog()
{
    const QStringList files = m.dialogs.openFiles(this, startDirectory());
    if (!files.isEmpty())
        openFiles(files);
}

// Asks for a name until it can be used. `mayBeOwn`: the file of the document itself is a possible
// target.
std::optional<Dialogs::Target> MainWindow::chooseTarget(DocumentWindow *window, const QString &title,
                                                        const QString &name,
                                                        const QList<Format> &formats, Format chosen,
                                                        bool mayBeOwn)
{
    QString suggestion = name;
    while (true) {
        std::optional<Dialogs::Target> target =
            m.dialogs.saveFile(this, title, suggestion, formats, chosen);
        if (!target || target->path.isEmpty() || !m_documents.contains(window))
            return std::nullopt;
        target->path = withExtension(target->path, target->format);
        suggestion = target->path;
        chosen = target->format;
        const QString shown = shownName(QFileInfo(target->path).fileName());
        const DocumentWindow *open = findOpen(target->path);
        if (open && (open != window || !mayBeOwn)) {
            m.dialogs.warn(this, i18n("%1 is open. Close it first, or choose another name.").arg(shown));
            continue;
        }
        const bool ownContent = open == window && !wasChangedByOthers(window->document());
        if (ownContent || !QFileInfo::exists(target->path))
            return target;
        if (m.dialogs.ask(this, i18n("%1 exists. Do you want to replace it?").arg(shown),
                          {i18n("Replace"), i18n("Cancel")}) == 0)
            return target;
    }
}

bool MainWindow::acceptLoss(DocumentWindow *window, bool &saveAsOdt)
{
    const Document &document = window->document();
    QStringList losses = lossesIn(document, document.file.format);
    const bool onlyParts = losses.isEmpty();

    saveAsOdt = false;
    for (const QString &part : document.file.lostParts)
        losses << i18n(part.toUtf8().constData());
    if (losses.isEmpty() || window->lossAccepted)
        return true;
    const QString name = shownName(window->name());
    if (onlyParts) {
        // Another format would not bring these parts back; a copy keeps the original.
        const int answer = m.dialogs.ask(
            this,
            i18n("The file %1 contains parts that WordProc could not read. Saving loses them:")
                    .arg(name) + list(losses),
            {i18n("Save anyway"), i18n("Save as..."), i18n("Cancel")});
        saveAsOdt = answer == 1;
        window->lossAccepted = answer == 0;
        return answer == 0;
    }
    const int answer =
        m.dialogs.ask(this,
                      i18n("The format of %1 (%2) cannot keep everything. This would be lost:")
                              .arg(name, formatName(document.file.format)) + list(losses),
                      {i18n("Keep this format"), i18n("Save as OpenDocument..."), i18n("Cancel")});
    saveAsOdt = answer == 1;
    window->lossAccepted = answer == 0;
    return answer == 0;
}

// Writes the document with the name and format that it has now.
bool MainWindow::write(DocumentWindow *window)
{
    Document &document = window->document();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QString error = saveDocument(document);
    QApplication::restoreOverrideCursor();
    if (!error.isEmpty()) {
        m.dialogs.warn(this, i18n("%1 could not be saved: %2")
                                 .arg(shownPath(document.file.path), error));
        return false;
    }
    document.file.lostParts.clear();
    m.recovery.forget(window->number());
    window->copiedRevision = -1;
    m.settings.addRecentFile(document.file.path);
    storeSettings();
    updateRecent();
    updateTitles();
    say(i18n("Saved %1").arg(shownName(window->name())));
    return true;
}

bool MainWindow::save(DocumentWindow *window)
{
    if (!window)
        return false;
    if (window->document().file.path.isEmpty())
        return saveAs(window);
    bool asOdt = false;
    if (!acceptLoss(window, asOdt))
        return asOdt && saveAs(window, Format::Odt);
    if (wasChangedByOthers(window->document())) {
        const int answer = m.dialogs.ask(
            this,
            i18n("%1 has been changed by another program. Do you want to replace it with your text?")
                .arg(shownName(window->name())),
            {i18n("Replace"), i18n("Save as..."), i18n("Cancel")});
        if (answer == 1)
            return saveAs(window);
        if (answer != 0)
            return false;
    }
    return write(window);
}

bool MainWindow::saveAs(DocumentWindow *window, std::optional<Format> format)
{
    if (!window)
        return false;
    Document &document = window->document();
    const Format wanted = format.value_or(document.file.format);
    QString name = document.file.path;
    if (name.isEmpty())
        name = startDirectory() + QLatin1Char('/') + withExtension(i18n("Untitled"), wanted);
    else if (format && *format != document.file.format)
        name = exportName(name, *format);
    const std::optional<Dialogs::Target> target = chooseTarget(
        window, i18n("Save as"), name, {Format::Odt, Format::Html, Format::Markdown, Format::Text},
        wanted, true);
    if (!target)
        return false;

    const FileInfo before = document.file;
    const bool accepted = window->lossAccepted;
    const bool same = findOpen(target->path) == window;
    document.file.path = QFileInfo(target->path).absoluteFilePath();
    document.file.format = target->format;
    if (!same) {
        // The user has agreed to replace what is there now; the old file keeps what it has.
        document.file.fingerprint = fileFingerprint(target->path);
        document.file.lostParts.clear();
    }
    if (target->format != before.format)
        window->lossAccepted = false;
    bool asOdt = false;
    if (acceptLoss(window, asOdt) && write(window))
        return true;
    document.file = before;
    window->lossAccepted = accepted;
    updateTitles();
    return asOdt && saveAs(window, Format::Odt);
}

void MainWindow::exportAs(Format format)
{
    DocumentWindow *window = current();
    if (!window)
        return;
    const Document &document = window->document();
    const QString name = document.file.path.isEmpty()
                             ? startDirectory() + QLatin1Char('/') + i18n("Untitled")
                             : document.file.path;
    const std::optional<Dialogs::Target> target =
        chooseTarget(window, i18n("Export"), exportName(name, format), {format}, format, false);
    if (!target)
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QString error = exportDocument(document, target->path, format);
    QApplication::restoreOverrideCursor();
    if (!error.isEmpty())
        m.dialogs.warn(this, i18n("%1 could not be saved: %2").arg(shownPath(target->path), error));
    else
        say(i18n("Exported %1").arg(shownName(QFileInfo(target->path).fileName())));
}

bool MainWindow::closeDocuments(QList<DocumentWindow *> windows)
{
    // The end of the session can come while the user is asked. What is asked about must stay.
    if (m_closing)
        return false;
    const QScopedValueRollback<bool> closing(m_closing, true);
    QList<DocumentWindow *> changed;
    QStringList names;
    windows.removeAll(nullptr);
    for (DocumentWindow *window : windows)
        if (window->isChanged()) {
            changed << window;
            QString name = titleOf(window);
            name.chop(1); // without the mark
            names << name;
        }
    if (!changed.isEmpty()) {
        if (changed.size() == 1)
            bringToFront(changed.first());
        QList<bool> save;
        const Dialogs::Changes answer = m.dialogs.askChanges(this, names, save);
        if (answer == Dialogs::Changes::Cancel)
            return false;
        // Everything is saved before anything is closed.
        for (int i = 0; answer == Dialogs::Changes::Save && i < changed.size(); i++)
            if (save.value(i, true) && !this->save(changed[i]))
                return false;
    }
    for (DocumentWindow *window : windows) {
        m.recovery.forget(window->number());
        m_documents.removeAll(window);
        window->mayClose = nullptr;
        window->disconnect(this);
        window->editor()->disconnect(this);
        QMdiSubWindow *frame = frameOf(window);
        m_area->removeSubWindow(frame);
        frame->hide();
        frame->deleteLater();
    }
    // Qt does not always activate another window when one is taken away.
    if (!m_area->currentSubWindow() && !m_documents.isEmpty())
        m_area->setActiveSubWindow(frameOf(m_documents.last()));
    if (m_documents.isEmpty())
        m_search->hide();
    documentActivated();
    return true;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!closeDocuments(m_documents)) {
        event->ignore();
        return;
    }
    m.settings.setGeometry(saveGeometry());
    storeSettings();
    event->accept();
}

void MainWindow::commitSession(QSessionManager &manager)
{
    // Whatever the user decides, or if nobody can be asked, the text is not lost.
    keepCopies();
    if (!manager.allowsInteraction())
        return;
    const bool done = closeDocuments(m_documents);
    manager.release();
    if (!done)
        manager.cancel();
}

void MainWindow::keepCopies()
{
    for (DocumentWindow *window : m_documents) {
        const int revision = window->document().revision();
        if (!window->isChanged()) {
            if (window->copiedRevision >= 0)
                m.recovery.forget(window->number());
            window->copiedRevision = -1;
            continue;
        }
        if (window->copiedRevision == revision &&
            window->copiedPage == window->document().pageSetup())
            continue;
        const QString error =
            m.recovery.keep(window->number(), window->document(), window->name());
        if (error.isEmpty()) {
            window->copiedRevision = revision;
            window->copiedPage = window->document().pageSetup();
        } else if (!m_copyWarned) {
            m_copyWarned = true;
            say(i18n("No copy for recovery could be written: %1").arg(error));
        }
    }
}

void MainWindow::offerRecovery()
{
    const QList<RecoveredDocument> leftovers = m.recovery.findLeftovers();
    if (leftovers.isEmpty())
        return;
    QStringList names;
    for (const RecoveredDocument &r : leftovers)
        names << shownName(r.name) + QStringLiteral(" (%1)").arg(
                     QLocale().toString(r.time, QLocale::ShortFormat));
    const int answer = m.dialogs.ask(
        this,
        i18n("WordProc did not end properly the last time. There are copies of these documents with "
             "unsaved changes:") + list(names),
        {i18n("Open the copies"), i18n("Delete the copies"), i18n("Ask again later")});
    if (answer == 2)
        return;
    QStringList failures;
    for (const RecoveredDocument &r : leftovers) {
        if (answer == 0) {
            QString error;
            std::unique_ptr<Document> document = m.recovery.open(r, &error);
            if (!document) {
                failures << shownPath(r.copy) + QStringLiteral(": ") + error;
                continue; // the copy stays, perhaps another program can read it
            }
            DocumentWindow *window = addDocument(std::move(document));
            // The new copy must exist before the old one is deleted.
            keepCopies();
            if (window->copiedRevision < 0)
                continue;
        }
        m.recovery.discard(r);
    }
    updateTitles();
    if (!failures.isEmpty())
        m.dialogs.warn(this, i18n("These files could not be opened:") + list(failures));
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    for (const QUrl &url : event->mimeData()->urls())
        if (url.isLocalFile()) {
            event->acceptProposedAction();
            return;
        }
}

void MainWindow::dropEvent(QDropEvent *event)
{
    QStringList files;
    for (const QUrl &url : event->mimeData()->urls())
        if (url.isLocalFile())
            files << url.toLocalFile();
    event->acceptProposedAction();
    // Questions must not keep the program waiting from which the files come.
    QTimer::singleShot(0, this, [this, files] { openFiles(files); });
}

// --- Printing ---

void MainWindow::pageSetup()
{
    Document &document = current()->document();
    if (const std::optional<PageSetup> page = m.dialogs.askPageSetup(this, document.pageSetup()))
        document.setPageSetup(*page);
}

void MainWindow::preview()
{
    DocumentWindow *window = current();
    const Dialogs::PreviewResult result =
        m.dialogs.preview(this, window->pages(), window->name());
    if (result == Dialogs::PreviewResult::Print)
        print();
    else if (result == Dialogs::PreviewResult::Export)
        exportAs(Format::Pdf);
}

void MainWindow::print()
{
    DocumentWindow *window = current();
    if (!m.dialogs.havePrinter()) {
        if (m.dialogs.ask(this, i18n("There is no printer. Do you want a PDF file instead?"),
                          {i18n("Export as PDF..."), i18n("Cancel")}) == 0)
            exportAs(Format::Pdf);
        return;
    }
    const QTextCursor cursor = window->editor()->textCursor();
    QPrinter printer(QPrinter::HighResolution);
    setUpPrinter(printer, window->document());
    if (!m.dialogs.askPrinter(this, printer, window->pages().count(), cursor.hasSelection()))
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    printer.setFullPage(true); // the dialog may have changed it
    const QString error =
        printer.printRange() == QPrinter::Selection && cursor.hasSelection()
            ? printPages(Pages(*window->document().copy(&cursor)), printer)
            : printPages(window->pages(), printer);
    QApplication::restoreOverrideCursor();
    if (!error.isEmpty())
        m.dialogs.warn(this, i18n("Printing has failed: %1").arg(error));
    else
        say(i18n("Printed %1").arg(shownName(window->name())));
}

// --- Text ---

void MainWindow::changeLetters(const std::function<void(QTextCursor &)> &change)
{
    Editor *editor = current()->editor();
    QTextCursor cursor = editor->textCursor();
    change(cursor);
    if (!cursor.hasSelection())
        editor->setCurrentCharFormat(cursor.charFormat());
    updateFormat();
    editor->setFocus();
}

void MainWindow::mergeLetters(const QTextCharFormat &format)
{
    changeLetters([&](QTextCursor &cursor) { mergeCharacterFormat(cursor, format); });
}

void MainWindow::changeParagraphs(const std::function<void(const QTextCursor &)> &change)
{
    if (!current())
        return;
    Editor *editor = current()->editor();
    const QTextCursor cursor = editor->textCursor();
    change(cursor);
    if (!cursor.hasSelection())
        editor->setTextCursor(cursor); // takes over the format of an empty paragraph
    updateFormat();
    updateEntries();
    editor->setFocus();
}

void MainWindow::chooseColour(bool background)
{
    const CharacterState state = characterState(current()->editor()->textCursor());
    const QColor colour =
        m.dialogs.askColour(this, background ? state.background : state.color,
                            background ? i18n("Background colour") : i18n("Text colour"));
    if (!colour.isValid())
        return;
    QTextCharFormat format;
    if (background)
        format.setBackground(colour);
    else
        format.setForeground(colour);
    mergeLetters(format);
}

void MainWindow::insertLink()
{
    Editor *editor = current()->editor();
    QTextCursor cursor = editor->textCursor();
    Dialogs::Link link;
    link.address = characterState(cursor).link;
    if (!link.address.isEmpty() && !cursor.hasSelection()) {
        // The cursor is in a link: the complete link is meant.
        const QTextBlock block = cursor.block();
        int start = -1, end = -1;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            const bool same = f.charFormat().isAnchor() && f.charFormat().anchorHref() == link.address;
            if (same && (start < 0 || end != f.position()))
                start = f.position();
            if (same)
                end = f.position() + f.length();
            if (same && start < cursor.position() && end >= cursor.position())
                break;
        }
        if (start >= 0) {
            cursor.setPosition(start);
            cursor.setPosition(end, QTextCursor::KeepAnchor);
        }
    }
    link.text = selectedText(cursor);
    const std::optional<Dialogs::Link> chosen = m.dialogs.askLink(this, link);
    if (!chosen)
        return;
    QString address = chosen->address;
    if (address.startsWith(QLatin1String("www.")))
        address.prepend(QLatin1String("https://"));
    if (!isSafeLink(address)) {
        m.dialogs.warn(this, i18n("Links can lead to web pages, mail addresses and files."));
        return;
    }
    if (address.isEmpty() && !cursor.hasSelection())
        return;
    setLink(cursor, address, chosen->text == link.text ? QString() : chosen->text);
    editor->setTextCursor(cursor);
    editor->setFocus();
}

void MainWindow::insertPicture()
{
    DocumentWindow *window = current();
    const QString path = m.dialogs.openPicture(this, startDirectory());
    if (path.isEmpty())
        return;
    QFile file(path);
    QString error;
    if (QFileInfo(path).size() > 100 * 1000 * 1000)
        error = i18n("the file is too large");
    else if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly))
        error = QFileInfo(path).isDir() ? i18n("this is a directory") : file.errorString();
    const QString name =
        error.isEmpty() ? window->document().addPicture(file.readAll()) : QString();
    if (error.isEmpty() && name.isEmpty())
        error = i18n("this is not a picture that can be read");
    if (!error.isEmpty()) {
        m.dialogs.warn(this, shownPath(path) + QStringLiteral(": ") + error);
        return;
    }
    // Not wider than the text on the page.
    const PageSetup &page = window->document().pageSetup();
    const double most =
        (page.paper.width() - page.margins.left() - page.margins.right()) / 10 * pixelsPerCm;
    const QSizeF size = window->document().picture(name).image.size();
    QTextImageFormat format;
    format.setName(name);
    if (size.width() > most) {
        format.setWidth(qRound(most));
        format.setHeight(qRound(most * size.height() / size.width()));
    }
    QTextCursor cursor = window->editor()->textCursor();
    cursor.insertImage(format);
    window->editor()->setTextCursor(cursor);
    window->editor()->setFocus();
}

void MainWindow::insertTableHere()
{
    const std::optional<QPair<int, int>> size = m.dialogs.askTable(this);
    if (!size || size->first < 1 || size->second < 1)
        return;
    Editor *editor = current()->editor();
    QTextCursor cursor = editor->textCursor();
    cursor.beginEditBlock();
    if (cursor.hasSelection())
        cursor.clearSelection();
    if (cursor.currentList() || (cursor.block().length() > 1 && !cursor.atBlockEnd()))
        cursor.movePosition(QTextCursor::EndOfBlock);
    QTextTable *table = insertTable(cursor, size->first, size->second);
    cursor.endEditBlock();
    editor->setTextCursor(table->cellAt(0, 0).firstCursorPosition());
    editor->setFocus();
    updateEntries();
}

void MainWindow::changeTable(const std::function<void(QTextTable *, const QTextTableCell &)> &change)
{
    Editor *editor = current()->editor();
    QTextCursor cursor = editor->textCursor();
    QTextTable *table = cursor.currentTable();
    if (!table)
        return;
    // A new column starts where the text of the cell before it ends; the cursor stays there.
    cursor.setKeepPositionOnInsert(true);
    cursor.beginEditBlock();
    const int rows = table->rows(), columns = table->columns();
    const QTextTableCell cell = table->cellAt(cursor);
    const int row = cell.row(), column = cell.column();
    // Taking away the last row or column deletes the table.
    const QPointer<QTextTable> remains(table);
    change(table, cell);
    if (remains && (table->rows() < rows || table->columns() < columns))
        cursor.setPosition(table->cellAt(qMin(row, table->rows() - 1), qMin(column, table->columns() - 1))
                               .firstPosition());
    if (remains && table->columns() != columns) {
        QTextTableFormat format = table->format();
        QVector<QTextLength> widths(table->columns(),
                                    QTextLength(QTextLength::PercentageLength, 100.0 / table->columns()));
        format.setColumnWidthConstraints(widths);
        table->setFormat(format);
    }
    cursor.endEditBlock();
    cursor.setKeepPositionOnInsert(false);
    editor->setTextCursor(cursor);
    updateEntries();
    updateFormat();
    editor->setFocus();
}

// --- Search ---

void MainWindow::openSearch(bool withReplace)
{
    const QString selected = selectedText(current()->editor()->textCursor());
    const bool oneLine = !selected.contains(QLatin1Char('\n')) && selected.size() < 1000;
    m_search->open(withReplace, oneLine ? selected : QString());
}

bool MainWindow::select(const Match &match)
{
    Editor *editor = current()->editor();
    QTextCursor cursor = editor->textCursor();
    cursor.setPosition(match.start);
    cursor.setPosition(match.end, QTextCursor::KeepAnchor);
    editor->setTextCursor(cursor);
    editor->ensureCursorVisible();
    return true;
}

void MainWindow::find(bool forward)
{
    DocumentWindow *window = current();
    if (!window)
        return;
    if (m_search->isVisible())
        m_lastQuery = m_search->query();
    const auto note = [this](const QString &text) {
        m_search->setNote(text);
        if (!m_search->isVisible())
            say(text);
    };
    if (m_lastQuery.text.isEmpty()) {
        if (m_search->isVisible())
            note(i18n("There is nothing to search for."));
        else
            openSearch(false);
        return;
    }
    const Searcher searcher(m_lastQuery);
    if (!searcher.error().isEmpty()) {
        note(searcher.error());
        return;
    }
    const Document &document = window->document();
    const QTextCursor cursor = window->editor()->textCursor();
    std::optional<Match> match = forward ? searcher.next(document, cursor.selectionEnd())
                                         : searcher.previous(document, cursor.selectionStart());
    QString text;
    if (!match) {
        match = forward ? searcher.next(document, 0)
                        : searcher.previous(document, document.characterCount() - 1);
        text = forward ? i18n("The search went on at the start of the text.")
                       : i18n("The search went on at the end of the text.");
    }
    if (!match) {
        note(searcher.error().isEmpty()
                 ? i18n("\"%1\" was not found.").arg(shownName(m_lastQuery.text))
                 : searcher.error());
        return;
    }
    select(*match);
    note(text);
}

void MainWindow::replaceOne()
{
    DocumentWindow *window = current();
    if (!window)
        return;
    m_lastQuery = m_search->query();
    const Searcher searcher(m_lastQuery);
    QTextCursor cursor = window->editor()->textCursor();
    if (searcher.error().isEmpty() && cursor.hasSelection()) {
        // Only a match that the user can see is replaced.
        const std::optional<Match> match =
            searcher.next(window->document(), cursor.selectionStart());
        if (match && match->start == cursor.selectionStart() && match->end == cursor.selectionEnd()) {
            replaceMatch(cursor, searcher, *match, m_search->replacement());
            window->editor()->setTextCursor(cursor);
        }
    }
    find(true);
}

void MainWindow::replaceEverywhere()
{
    DocumentWindow *window = current();
    if (!window)
        return;
    m_lastQuery = m_search->query();
    const Searcher searcher(m_lastQuery);
    if (!searcher.error().isEmpty()) {
        m_search->setNote(searcher.error());
        return;
    }
    const QTextCursor cursor = window->editor()->textCursor();
    QList<Range> parts = {{0, -1}};
    if (m_search->onlyInSelection())
        parts = cursor.hasSelection() ? selectedRanges(cursor) : QList<Range>();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const int count = replaceAll(window->document(), searcher, m_search->replacement(), parts);
    QApplication::restoreOverrideCursor();
    m_search->setNote(searcher.error().isEmpty() ? i18n("%n replacement(s)", count)
                                                 : searcher.error());
}

void MainWindow::goTo()
{
    DocumentWindow *window = current();
    const int paragraphs = window->document().blockCount();
    const Pages &pages = window->pages();
    const std::optional<Dialogs::Place> place = m.dialogs.askPlace(this, paragraphs, pages.count());
    if (!place)
        return;
    const int most = place->isPage ? pages.count() : paragraphs;
    if (place->number < 1 || place->number > most) {
        m.dialogs.warn(this, i18n("The number must be between 1 and %1.").arg(most));
        return;
    }
    QTextCursor cursor(&window->document());
    cursor.setPosition(place->isPage
                           ? pages.firstPosition(place->number)
                           : window->document().findBlockByNumber(place->number - 1).position());
    window->editor()->setTextCursor(cursor);
    window->editor()->ensureCursorVisible();
    window->editor()->setFocus();
    updatePosition();
}

// --- Preferences and help ---

void MainWindow::useSettings()
{
    if (!restoreGeometry(m.settings.geometry()))
        resize(800, 600);
    applyAppearance();
}

void MainWindow::applyAppearance()
{
    const QString used = m.appearance.apply(m.settings.theme(), m.settings.mode());
    for (QAction *action : findChild<QMenu *>(QStringLiteral("preferences.theme"))->actions())
        if (action->property("theme").toString() == used)
            action->setChecked(true);
    for (QAction *action : findChild<QMenu *>(QStringLiteral("preferences.mode"))->actions())
        if (action->property("mode").toInt() == int(m.settings.mode()))
            action->setChecked(true);
}

void MainWindow::storeSettings()
{
    if (m.settings.store() || m_settingsWarned)
        return;
    m_settingsWarned = true;
    m.dialogs.warn(this, i18n("The settings cannot be stored in %1.").arg(shownPath(m.settings.file())));
}

void MainWindow::showShortcuts()
{
    QList<QPair<QString, QString>> rows;
    for (const Submenu &submenu : m_menus)
        for (QAction *action : submenu.menu->actions())
            if (!action->shortcut().isEmpty())
                rows << qMakePair(action->text().remove(QLatin1Char('&')).remove(QStringLiteral("...")),
                                  QKeySequence::listToString(action->shortcuts(),
                                                             QKeySequence::NativeText));
    m.dialogs.showTable(this, i18n("Shortcuts"), rows);
}

void MainWindow::showAbout()
{
    const QString licence = QStringLiteral(WORDPROC_LICENCE); // empty if there is no such file
    m.dialogs.about(this, QStringLiteral("WordProc %1\n\n").arg(QStringLiteral(WORDPROC_VERSION)) +
                              i18n("A small word processor for letters, notes and short reports.") +
                              QStringLiteral("\n\n") +
                              (licence.isEmpty() ? QString() : i18n("Licence: %1").arg(licence) + QLatin1Char('\n')) +
                              QStringLiteral("Qt ") + QLatin1String(qVersion()));
}

} // namespace wordproc
