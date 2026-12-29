// The main window: menus, open documents, and everything that happens to files.
#pragma once

#include "appearance.h"
#include "dialogs.h"
#include "documentwindow.h"
#include "editing.h"
#include "i18n.h"
#include "icons.h"
#include "recovery.h"
#include "search.h"
#include "settings.h"

#include <QKeySequence>
#include <QMainWindow>
#include <QTimer>
#include <QTranslator>

#include <functional>
#include <optional>

class QActionGroup;
class QComboBox;
class QFontComboBox;
class QLabel;
class QMdiArea;
class QMdiSubWindow;
class QMenu;
class QSessionManager;
class QTextTable;
class QTextTableCell;
class QToolBar;

namespace wordproc {

class SearchBar;
class SizeBox;

// What the main window works with. All of it must live longer.
struct Services {
    Settings &settings;
    Translation &translation;
    Appearance &appearance;
    Dialogs &dialogs;
    Recovery &recovery;
};

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(const Services &services, QWidget *parent = nullptr);
    ~MainWindow() override;

    // A name that does not exist is an error, or with `create` a new document with this name.
    void openFiles(const QStringList &paths, bool create = false);
    DocumentWindow *newDocument();
    // Asks whether the copies of a program that did not end properly shall be opened.
    void offerRecovery();
    // Uses the settings and says so if they cannot be stored.
    void useSettings();

    DocumentWindow *current() const;
    QList<DocumentWindow *> documents() const { return m_documents; }
    // The title of a document, as its window and the Window menu show it.
    QString titleOf(const DocumentWindow *window) const;

    // Asks for all changed documents in one window. False: the user or an error has stopped it, and
    // nothing has been closed.
    bool closeDocuments(QList<DocumentWindow *> windows);
    // Copies of all changed documents. Called every minute.
    void keepCopies();
    // Numbers of words and pages in the status bar; otherwise shortly after each change.
    void updateCounts()
    {
        updateWords();
        updatePages();
    }

    void setLanguage(const QString &code);

protected:
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    // When an entry can be used.
    enum class Need {
        Nothing, Document, Selection, Undo, Redo, Paste, PasteText, Table, OtherDocument, Recent
    };
    struct Entry {
        QAction *action;
        const char *text; // empty for names that are the same in all languages
        Need need;
    };
    struct Submenu {
        QMenu *menu;
        const char *text;
    };

    QMenu *addMenu(QMenu *parent, const char *name, const char *text);
    QAction *add(QMenu *menu, const char *name, const char *text, Need need,
                 const std::function<void()> &run, const QList<QKeySequence> &keys = {},
                 std::optional<Icon> picture = std::nullopt);
    QAction *addChoice(QMenu *menu, const char *name, const char *text, Need need,
                       const std::function<void()> &run, QActionGroup *group = nullptr,
                       const QList<QKeySequence> &keys = {},
                       std::optional<Icon> picture = std::nullopt);
    void makeFileMenu();
    void makeEditMenu();
    void makeFormatMenu();
    void makeInsertMenus();
    void makeSearchMenu();
    void makeWindowMenu();
    void makePreferencesMenu();
    void makeHelpMenu();
    void makeToolBars();
    void makeStatusBar();
    void retranslate();

    // --- State of the menus and controls ---
    void updateEntries();
    void updateFormat();
    void updateTitles();
    void updateRecent();
    void updatePosition();
    void updateWords();
    void updatePages();
    void documentActivated();
    void say(const QString &text);

    // --- Files ---
    QString openPath(const QString &path, bool create, QStringList &notes);
    DocumentWindow *addDocument(std::unique_ptr<Document> document);
    DocumentWindow *findOpen(const QString &path) const;
    QMdiSubWindow *frameOf(const DocumentWindow *window) const;
    void bringToFront(DocumentWindow *window);
    void openWithDialog();
    bool save(DocumentWindow *window);
    bool saveAs(DocumentWindow *window, std::optional<Format> format = std::nullopt);
    bool write(DocumentWindow *window);
    bool acceptLoss(DocumentWindow *window, bool &saveAsOdt);
    void exportAs(Format format);
    QString startDirectory() const;
    std::optional<Dialogs::Target> chooseTarget(DocumentWindow *window, const QString &title,
                                                const QString &name, const QList<Format> &formats,
                                                Format chosen, bool mayBeOwn);
    void pageSetup();
    void preview();
    void print();
    void commitSession(QSessionManager &manager);

    // --- Text ---
    void changeLetters(const std::function<void(QTextCursor &)> &change);
    void changeParagraphs(const std::function<void(const QTextCursor &)> &change);
    void mergeLetters(const QTextCharFormat &format);
    void chooseColour(bool background);
    void insertLink();
    void insertPicture();
    void insertTableHere();
    void changeTable(const std::function<void(QTextTable *, const QTextTableCell &)> &change);

    // --- Search ---
    void openSearch(bool withReplace);
    void find(bool forward);
    bool select(const Match &match);
    void replaceOne();
    void replaceEverywhere();
    void goTo();

    // --- Preferences ---
    void applyAppearance();
    void storeSettings();
    void showShortcuts();
    void showAbout();

    Services m;
    QTranslator m_qtTexts; // for the windows that come from Qt, if the system has the files
    QMdiArea *m_area;
    QList<DocumentWindow *> m_documents;
    int m_nextNumber = 1;
    QTimer m_copyTimer, m_countTimer, m_pageTimer;
    bool m_settingsWarned = false, m_copyWarned = false, m_closing = false;

    QList<Entry> m_entries;
    QList<Submenu> m_menus;
    QList<QKeySequence> m_usedKeys;
    QMenu *m_recentMenu = nullptr, *m_windowMenu = nullptr;
    QList<QAction *> m_recentActions, m_windowActions;
    QAction *m_windowSeparator = nullptr;

    QToolBar *m_mainBar = nullptr, *m_formatBar = nullptr;
    QComboBox *m_style = nullptr;
    QFontComboBox *m_font = nullptr;
    SizeBox *m_size = nullptr;
    SearchBar *m_search;
    Query m_lastQuery;
    QLabel *m_position, *m_counts;
};

} // namespace wordproc
