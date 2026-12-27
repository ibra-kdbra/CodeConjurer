#ifndef WINDOW_H
#define WINDOW_H

#include "framelesswindow.h"
#include "settings.h"

#include <QSystemTrayIcon>
#include <QTimer>

QT_BEGIN_NAMESPACE
class QActionGroup;
class QToolButton;
class QLabel;
QT_END_NAMESPACE

// Title bar, menus, tray icon and settings file. What the program is for lives in PasswordGenerator.
class Window: public FramelessWindow
{
    Q_OBJECT
public:
    // With a tray icon, closing the window only hides it.
    explicit Window(const Settings &settings, const QString &settingsFileName, bool useTray,
                    QWidget *const parent = nullptr);
    virtual ~Window() = default;

    // Ends the program, whether or not there is a tray icon.
    void quit();

signals:
    void newPasswordRequested();
    void cutPasswordRequested();
    void copyPasswordRequested();
    void newAndCopyPasswordRequested();

    void themeChanged();
    void aboutToSaveSettings();
    void aboutToQuit();

protected:
    virtual void closeEvent(QCloseEvent *const event) override;
    virtual void changeEvent(QEvent *const event) override;

    virtual void retranslateUi();

    bool isThemeDark() const;
    QWidget *getTitleWidget() const;
    // New password, cut and copy.
    QList<QAction *> passwordActions() const;
    void notify(const QString &text);

    Settings settings;

private:
    void createTitleBar();
    void createMenus();
    void createActions();
    void createTrayIcon();
    void connectSignals();

    void updateIcons();
    void updateTexts();
    void updateTitleBar();

    void showWindow();
    bool saveSettings();
    void showIfTrayIsLost();
    void changeLanguage(int index);
    void changeTheme(int index);

    void about();
    void credits();

    const QString settingsFileName;
    bool quitting{ false }, sessionEnding{ false }, trayMessageShown{ false };
    // False in a test that wants the tray icon without a tray.
    bool startedWithTray{ false };

    QWidget *titleWidget;
    QToolButton *popUpButton, *minimizeButton, *closeButton;
    QLabel *appIcon, *appTitleName;
    QMenu *appMenu,
        *languagesMenu,
        *themesMenu,
        *shortCutsMenu,
        *clipboardMenu,
        *helpMenu,
        *myTrayIconMenu{ nullptr };
    QList<QAction *> languageActionList, themeActionList, clipboardActionList;
    QAction *generatePasswordAction, *cutPasswordAction, *copyPasswordAction,
        *customTitleBarAction,
        *aboutAction, *creditsAction, *aboutQtAction,
        *exitAction,
        *showProgramAction{ nullptr }, *newAndCopyPasswordAction{ nullptr }, *trayExitAction{ nullptr };
    QSystemTrayIcon *myTrayIcon{ nullptr };
    // Runs while the window is hidden in the tray.
    QTimer trayWatch;
    bool trayWasMissing{ false };
};

#endif // WINDOW_H
