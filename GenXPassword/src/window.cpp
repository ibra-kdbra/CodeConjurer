#include "window.h"
#include "appearance.h"
#include "icons.h"

#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QToolButton>

namespace {

// 0: never
constexpr int CLIPBOARD_SECONDS[]{ 10, 30, 60, 0 };

constexpr int TRAY_WATCH_MS{ 3000 };

} // namespace

Window::Window(const Settings &settings, const QString &settingsFileName, bool useTray, QWidget *const parent)
    : FramelessWindow{ parent },
    settings{ settings },
    settingsFileName{ settingsFileName }
{
    applyLanguage(settings.indexLanguage);
    applyTheme(settings.indexTheme);
    // Shown by the task bar, and by the title bar of the system when the custom one is off.
    setWindowTitle(QApplication::applicationName());

    createTitleBar();
    createMenus();
    createActions();
    if (useTray)
        createTrayIcon();

    updateTexts();
    updateIcons();
    updateTitleBar();
    connectSignals();
}

void Window::closeEvent(QCloseEvent *const event)
{
    // The tray can go away while the program runs, for example with the panel of the desktop. Hiding the window
    // would then leave a program that nobody can reach.
    const bool trayLost{ startedWithTray && !QSystemTrayIcon::isSystemTrayAvailable() };
    if (myTrayIcon != nullptr && !trayLost && !quitting && !sessionEnding) {
        saveSettings();
        hide();
        event->ignore();
        trayWasMissing = false;
        trayWatch.start(TRAY_WATCH_MS);
        if (!trayMessageShown)
            notify(tr("%1 keeps running in the tray. To quit it, right-click the tray icon and select \"Quit\".")
                       .arg(QApplication::applicationName()));
        trayMessageShown = true;
        return;
    }
    event->accept();
    if (!quitting)
        quit();
}

void Window::changeEvent(QEvent *const event)
{
    if (event->type() == QEvent::LanguageChange)
        retranslateUi();
    FramelessWindow::changeEvent(event);
}

void Window::quit()
{
    // Since Qt 6, QApplication::quit() closes the windows first and gives up if one of them refuses.
    quitting = true;
    const bool saved{ saveSettings() };
    emit aboutToQuit();
    if (!saved && !sessionEnding)
        QMessageBox::warning(this, tr("Warning"), tr("The settings could not be saved to %1.")
                                                      .arg(QDir::toNativeSeparators(settingsFileName)));
    QApplication::quit();
}

bool Window::isThemeDark() const
{
    return settings.indexTheme == 1;
}

QWidget *Window::getTitleWidget() const
{
    return titleWidget;
}

QList<QAction *> Window::passwordActions() const
{
    return { generatePasswordAction, copyPasswordAction, cutPasswordAction };
}

void Window::notify(const QString &text)
{
    if (myTrayIcon != nullptr)
        myTrayIcon->showMessage(QApplication::applicationName(), text, QSystemTrayIcon::Information, 3000);
}

void Window::createTitleBar()
{
    titleWidget = new QWidget{ this };

    popUpButton = new QToolButton{ titleWidget };
    appMenu = new QMenu{ popUpButton };
    popUpButton->setPopupMode(QToolButton::InstantPopup);
    popUpButton->setAutoRaise(true);
    popUpButton->setMenu(appMenu);
    popUpButton->setObjectName("menu");

    appIcon = new QLabel{ titleWidget };
    appTitleName = new QLabel{ QApplication::applicationName(), titleWidget };

    minimizeButton = new QToolButton{ titleWidget };
    minimizeButton->setAutoRaise(true);
    closeButton = new QToolButton{ titleWidget };
    closeButton->setAutoRaise(true);

    QHBoxLayout *const hLayoutBar{ new QHBoxLayout{ titleWidget } };
    hLayoutBar->setContentsMargins(0, 0, 0, 0);
    hLayoutBar->addWidget(popUpButton);
    hLayoutBar->addStretch();
    hLayoutBar->addWidget(appIcon);
    hLayoutBar->addWidget(appTitleName);
    hLayoutBar->addStretch();

    QHBoxLayout *const buttonsHLayout{ new QHBoxLayout };
    buttonsHLayout->setContentsMargins(0, 0, 0, 0);
    buttonsHLayout->setSpacing(0);
    buttonsHLayout->addWidget(minimizeButton);
    buttonsHLayout->addWidget(closeButton);
    hLayoutBar->addLayout(buttonsHLayout);
}

void Window::createMenus()
{
    languagesMenu = appMenu->addMenu(QString{ });
    themesMenu = appMenu->addMenu(QString{ });
    shortCutsMenu = appMenu->addMenu(QString{ });
    clipboardMenu = appMenu->addMenu(QString{ });
    customTitleBarAction = appMenu->addAction(QString{ });
    helpMenu = appMenu->addMenu(QString{ });
    appMenu->addSeparator();
    exitAction = appMenu->addAction(QString{ });
}

void Window::createActions()
{
    // The names of the languages are not translated, so that everybody finds their own again.
    for (const char *const name: { "[en] English", "[es] Español", "[fr] Français", "[ja] 日本語", "[ar] العربية" })
        languageActionList.append(languagesMenu->addAction(QString::fromUtf8(name)));

    themeActionList = { themesMenu->addAction(QString{ }), themesMenu->addAction(QString{ }) };

    generatePasswordAction = shortCutsMenu->addAction(QString{ });
    generatePasswordAction->setShortcut(QKeySequence::New);
    cutPasswordAction = shortCutsMenu->addAction(QString{ });
    cutPasswordAction->setShortcut(QKeySequence::Cut);
    copyPasswordAction = shortCutsMenu->addAction(QString{ });
    copyPasswordAction->setShortcut(QKeySequence::Copy);

    QActionGroup *const group{ new QActionGroup{ this } };
    for (const int seconds: CLIPBOARD_SECONDS) {
        QAction *const action{ clipboardMenu->addAction(QString{ }) };
        action->setData(seconds);
        action->setCheckable(true);
        action->setChecked(seconds == settings.clipboardSeconds);
        action->setActionGroup(group);
        clipboardActionList.append(action);
    }

    customTitleBarAction->setCheckable(true);
    customTitleBarAction->setChecked(settings.customTitleBar);

    aboutAction = helpMenu->addAction(QString{ });
    creditsAction = helpMenu->addAction(QString{ });
    aboutQtAction = helpMenu->addAction(QString{ });

    exitAction->setObjectName("exit");
    exitAction->setShortcut(QKeySequence::Quit);
}

void Window::createTrayIcon()
{
    myTrayIconMenu = new QMenu{ this };
    showProgramAction = myTrayIconMenu->addAction(QString{ });
    myTrayIconMenu->addSeparator();
    newAndCopyPasswordAction = myTrayIconMenu->addAction(QString{ });
    myTrayIconMenu->addSeparator();
    trayExitAction = myTrayIconMenu->addAction(QString{ });
    trayExitAction->setObjectName("trayExit");

    myTrayIcon = new QSystemTrayIcon{ APP_LOGO_ICON, this };
    myTrayIcon->setToolTip(QApplication::applicationName());
    myTrayIcon->setContextMenu(myTrayIconMenu);
    myTrayIcon->show();
    startedWithTray = QSystemTrayIcon::isSystemTrayAvailable();

    // The program has to survive while no window is visible.
    QApplication::setQuitOnLastWindowClosed(false);
}

void Window::updateTexts()
{
    const QString appName{ QApplication::applicationName() };

    languagesMenu->setTitle(tr("&Languages"));
    themesMenu->setTitle(tr("&Themes"));
    shortCutsMenu->setTitle(tr("&Shortcuts"));
    clipboardMenu->setTitle(tr("Clear Clip&board After"));
    helpMenu->setTitle(tr("&Help"));

    themeActionList[0]->setText(tr("Light"));
    themeActionList[1]->setText(tr("Dark"));

    generatePasswordAction->setText(tr("&Generate Password"));
    cutPasswordAction->setText(tr("Cut Password"));
    copyPasswordAction->setText(tr("&Copy Password"));

    for (QAction *const action: clipboardActionList) {
        const int seconds{ action->data().toInt() };
        action->setText(seconds == 0? tr("Never"): tr("%1 seconds").arg(seconds));
    }

    customTitleBarAction->setText(tr("&Custom Title Bar"));

    aboutAction->setText(tr("&About %1").arg(appName));
    creditsAction->setText(tr("&Credits"));
    aboutQtAction->setText(tr("About &Qt"));

    exitAction->setText(tr("E&xit"));

    if (myTrayIcon != nullptr) {
        showProgramAction->setText(tr("Show %1").arg(appName));
        newAndCopyPasswordAction->setText(tr("New+Copy Password"));
        trayExitAction->setText(tr("Quit"));
    }
}

void Window::retranslateUi()
{
    updateTexts();
}

void Window::updateIcons()
{
    const bool dark{ isThemeDark() };

    popUpButton->setIcon(themedIcon("menu", dark));

    languagesMenu->setIcon(themedIcon("language", dark));
    for (int i{ 0 }; i < languageActionList.size(); ++i)
        languageActionList[i]->setIcon(i == settings.indexLanguage? themedIcon("check", dark): QIcon{ });

    themesMenu->setIcon(themedIcon("theme", dark));
    for (int i{ 0 }; i < themeActionList.size(); ++i)
        themeActionList[i]->setIcon(i == settings.indexTheme? themedIcon("check", dark): QIcon{ });

    shortCutsMenu->setIcon(themedIcon("keyboard", dark));
    generatePasswordAction->setIcon(themedIcon("refresh", dark));
    cutPasswordAction->setIcon(themedIcon("cut", dark));
    copyPasswordAction->setIcon(themedIcon("copy", dark));
    clipboardMenu->setIcon(themedIcon("copy", dark));

    customTitleBarAction->setIcon(settings.customTitleBar? themedIcon("done", dark): QIcon{ });

    helpMenu->setIcon(themedIcon("help", dark));
    aboutAction->setIcon(themedIcon("info", dark));
    creditsAction->setIcon(themedIcon("credits", dark));
    aboutQtAction->setIcon(themedIcon("toolkit", dark));

    exitAction->setIcon(themedIcon("exit", dark));

    appIcon->setPixmap(themedIcon("app", dark).pixmap(35));

    minimizeButton->setIcon(themedIcon("minimize", dark));
    closeButton->setIcon(themedIcon("close", dark));

    if (myTrayIcon != nullptr) {
        showProgramAction->setIcon(themedIcon("app", dark));
        newAndCopyPasswordAction->setIcon(themedIcon("refresh", dark));
        trayExitAction->setIcon(themedIcon("exit", dark));
    }
}

void Window::updateTitleBar()
{
    const bool custom{ settings.customTitleBar };
    setWindowFlag(Qt::FramelessWindowHint, custom);

    setTitleBar(custom? titleWidget: nullptr);
    appIcon->setVisible(custom);
    appTitleName->setVisible(custom);
    minimizeButton->setVisible(custom);
    closeButton->setVisible(custom);
}

void Window::connectSignals()
{
    for (int i{ 0 }; i < languageActionList.size(); ++i)
        connect(languageActionList[i], &QAction::triggered, this, [this, i] { changeLanguage(i); });

    for (int i{ 0 }; i < themeActionList.size(); ++i)
        connect(themeActionList[i], &QAction::triggered, this, [this, i] { changeTheme(i); });

    for (QAction *const action: clipboardActionList)
        connect(action, &QAction::triggered, this,
                [this, action] { settings.clipboardSeconds = action->data().toInt(); });

    connect(generatePasswordAction, &QAction::triggered, this, &Window::newPasswordRequested);
    connect(cutPasswordAction, &QAction::triggered, this, &Window::cutPasswordRequested);
    connect(copyPasswordAction, &QAction::triggered, this, &Window::copyPasswordRequested);

    connect(customTitleBarAction, &QAction::triggered, this, [this] (bool checked) {
        settings.customTitleBar = checked;
        updateTitleBar();
        updateIcons();
        // Changing the window flags has hidden the window.
        showNormal();
    });

    connect(aboutAction, &QAction::triggered, this, &Window::about);
    connect(creditsAction, &QAction::triggered, this, &Window::credits);
    connect(aboutQtAction, &QAction::triggered, qApp, &QApplication::aboutQt);

    connect(exitAction, &QAction::triggered, this, &Window::quit);

    connect(minimizeButton, &QToolButton::clicked, this, &Window::showMinimized);
    connect(closeButton, &QToolButton::clicked, this, &Window::close);

    // The session ends: do not hold it up by hiding in the tray. Another program may still cancel it, so this is not
    // quit(): when the window is closed later, everything that belongs to quitting has yet to be done.
    connect(qApp, &QGuiApplication::commitDataRequest, this, [this] {
        sessionEnding = true;
        saveSettings();
    });

    if (myTrayIcon != nullptr) {
        connect(&trayWatch, &QTimer::timeout, this, &Window::showIfTrayIsLost);
        connect(myTrayIcon, &QSystemTrayIcon::activated, this, [this] (QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger)
                showWindow();
        });
        connect(showProgramAction, &QAction::triggered, this, &Window::showWindow);
        connect(newAndCopyPasswordAction, &QAction::triggered, this, &Window::newAndCopyPasswordRequested);
        connect(trayExitAction, &QAction::triggered, this, &Window::quit);
    }
}

void Window::showWindow()
{
    showNormal();
    raise();
    activateWindow();
}

void Window::showIfTrayIsLost()
{
    if (isVisible() || !startedWithTray) {
        trayWatch.stop();
        return;
    }
    // One look may fall into the moment in which the desktop starts its panel anew.
    const bool missing{ !QSystemTrayIcon::isSystemTrayAvailable() };
    if (missing && trayWasMissing) {
        trayWatch.stop();
        showWindow();
    }
    trayWasMissing = missing;
}

bool Window::saveSettings()
{
    emit aboutToSaveSettings();
    if (settings.save(settingsFileName))
        return true;
    qWarning("GenXPassword: cannot save the settings to %s", qUtf8Printable(settingsFileName));
    return false;
}

void Window::changeLanguage(int index)
{
    if (index == settings.indexLanguage)
        return;
    if (!applyLanguage(index))
        QMessageBox::warning(this, tr("Warning"), tr("Could not load translation file."));
    settings.indexLanguage = index;
    updateIcons();
}

void Window::changeTheme(int index)
{
    if (index == settings.indexTheme || !applyTheme(index))
        return;
    settings.indexTheme = index;
    updateIcons();
    emit themeChanged();
}

void Window::about()
{
    const QString appName{ QApplication::applicationName() };
    const QString description
        { tr("<div style=\"text-align: center\">"
               "<h1>%1</h1>"
               "<p>Version: %2</p>"
               "<p>%1 is a free password generator that helps you"
               " create random and customizable passwords. "
               "The program adds or removes characters in the "
               "following order:</p>"
               "<ol>"
               "<li>Numbers, Symbols, Lowercase letters, Uppercase letters</li>"
               "<li>Adds the letters that the user has specified</li>"
               "<li>Removes the letters that the user has specified</li>"
               "</ol>"
               "<p>For issues or contributions, visit the "
               "<a href=https://github.com/ibra-kdbra/CodeConjurer/tree/main/GenXPassword style=color:#0097CF>"
               "GitHub repository</a></p>"
               "<p>Copyright © 2024 - ibra-kdbra</p>"
               "<p>This program comes with NO WARRANTY OF ANY KIND.<br>"
               "See the <a href=https://github.com/ibra-kdbra/CodeConjurer/blob/main/LICENSE style=color:#0097CF>"
               "MIT License</a> for details.</p>"
               "</div>").arg(appName, QApplication::applicationVersion())
        };
    QMessageBox::about(this, tr("About %1").arg(appName), description);
}

void Window::credits()
{
    const QString description
        { tr("<div style=\"text-align: center\">"
               "<h1>%1</h1>"
               "<p>Created by <a href=https://github.com/ibra-kdbra style=color:#0097CF>ibra-kdbra</a></p>"
               "</div>").arg(QApplication::applicationName())
        };
    QMessageBox::about(this, tr("Credits"), description);
}
