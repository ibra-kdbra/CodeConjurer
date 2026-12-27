#include "appearance.h"
#include "passwordgenerator.h"
#include "switchbutton.h"
#include "unicode.h"
#include "version.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFile>
#include <QLabel>
#include <QLibraryInfo>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QTranslator>
#include <QXmlStreamReader>

#include <cstddef>
#include <memory>
#include <ostream>

#include <gtest/gtest.h>

// For readable messages of failed tests.
void PrintTo(const QString &text, std::ostream *out)
{
    *out << '"' << text.toStdString() << '"';
}

namespace {

QString clipboardText()
{
    return QApplication::clipboard()->text();
}

class Gui: public testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(folder.isValid());
        fileName = folder.filePath("sub/Settings.ini");
        QApplication::clipboard()->clear();
        open(Settings{ });
    }

    void TearDown() override
    {
        window.reset();
        QApplication::setQuitOnLastWindowClosed(true);
        applyLanguage(0);
        // Qt 5 remembers QApplication::quit() even if nothing was running, and every later event loop, that of a menu
        // for example, would return at once. Only another run of the application makes it forget.
        QTimer::singleShot(0, [] { QCoreApplication::exit(); });
        QCoreApplication::exec();
    }

    void open(const Settings &settings, bool useTray = false)
    {
        window.reset(new PasswordGenerator{ settings, fileName, useTray });
        window->show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(window.get()));
        window->activateWindow();
        static_cast<void>(QTest::qWaitForWindowActive(window.get()));
    }

    template <class T>
    T *child(const char *name) const
    {
        T *const found{ window->findChild<T *>(name) };
        EXPECT_NE(found, nullptr) << name;
        return found;
    }

    QString password() const { return child<QLineEdit>("password")->text(); }
    QString message() const { return child<QLabel>("strength")->text(); }
    void click(const char *name) const { child<QAbstractButton>(name)->click(); }

    QTemporaryDir folder;
    QString fileName;
    std::unique_ptr<PasswordGenerator> window;
};

} // namespace

TEST_F(Gui, GeneratesWithTheSelectedOptions)
{
    EXPECT_EQ(message(), "Next password: 209.7 bits, very strong");
    click("generate");
    EXPECT_EQ(password().size(), 32);
    EXPECT_EQ(message(), "This password: 209.7 bits, very strong");
    const QString first{ password() };
    click("generate");
    EXPECT_NE(password(), first);

    click("symbols");
    click("lowercase");
    click("uppercase");
    child<QSpinBox>("length")->setValue(20);
    EXPECT_EQ(child<QSlider>("lengthSlider")->value(), 20);
    EXPECT_EQ(message(), "Next password: 66.4 bits, fair");
    EXPECT_EQ(child<QProgressBar>("strengthBar")->value(), 66);
    click("generate");
    EXPECT_EQ(password().size(), 20);
    for (const QChar c: password())
        EXPECT_TRUE(c >= '0' && c <= '9');
}

TEST_F(Gui, UsesAddedAndRemovedCharacters)
{
    for (const char *const name: { "numeric", "symbols", "lowercase", "uppercase" })
        click(name);
    EXPECT_TRUE(message().startsWith("No characters have been selected"));
    click("generate");
    EXPECT_EQ(password(), "");

    // One character outside the basic plane: two QChars, but one character of the password.
    child<QLineEdit>("add")->setText(QString::fromUtf8("\xF0\x9F\x94\x92xy"));
    child<QLineEdit>("remove")->setText("y");
    child<QSpinBox>("length")->setValue(200);
    click("generate");
    const auto characters{ password().toUcs4() };
    EXPECT_EQ(characters.size(), 200);
    EXPECT_EQ(static_cast<int>(characters.count(0x1F512) + characters.count('x')), 200);

    child<QLineEdit>("add")->setText(QString{ QChar{ 0x200B } });
    EXPECT_TRUE(message().contains("U+200B")) << qPrintable(message());
}

TEST_F(Gui, ExplainsImpossibleRequests)
{
    click("generate");
    const QString before{ password() };
    child<QSpinBox>("length")->setValue(3);
    EXPECT_EQ(message(), "Too short to contain each of the 4 selected kinds of characters.");
    click("generate");
    EXPECT_EQ(password(), before);

    child<QSpinBox>("length")->setValue(12);
    child<QLineEdit>("remove")->setText("0123456789");
    EXPECT_EQ(message(), "All numbers are removed. Turn off \"Numeric characters\".");
    click("numeric");
    EXPECT_TRUE(message().startsWith("Next password:"));
}

TEST_F(Gui, MakesPassphrases)
{
    child<QSpinBox>("length")->setValue(40);
    click("passphrase");
    EXPECT_EQ(child<QSpinBox>("length")->value(), 7);
    EXPECT_EQ(message(), "Next password: 77.0 bits, strong");
    child<QLineEdit>("separator")->setText(" ");
    child<QSpinBox>("length")->setValue(8);
    click("generate");
    EXPECT_EQ(password().count(' '), 7);
    // Each mode keeps its own number.
    click("passphrase");
    EXPECT_EQ(child<QSpinBox>("length")->value(), 40);
    click("passphrase");
    EXPECT_EQ(child<QSpinBox>("length")->value(), 8);
}

TEST_F(Gui, HidesAndShowsThePassword)
{
    QLineEdit *const edit{ child<QLineEdit>("password") };
    EXPECT_EQ(edit->echoMode(), QLineEdit::Password);
    EXPECT_EQ(child<QToolButton>("show")->toolTip(), "Show Password");
    click("show");
    EXPECT_EQ(edit->echoMode(), QLineEdit::Normal);
    EXPECT_EQ(child<QToolButton>("show")->toolTip(), "Hide Password");
}

TEST_F(Gui, ReactsToShortcuts)
{
    QTest::keySequence(window.get(), QKeySequence{ QKeySequence::New });
    const QString made{ password() };
    ASSERT_EQ(made.size(), 32);

    QTest::keySequence(window.get(), QKeySequence{ QKeySequence::Copy });
    EXPECT_EQ(clipboardText(), made);
    EXPECT_EQ(password(), made);

    QApplication::clipboard()->clear();
    QTest::keySequence(window.get(), QKeySequence{ QKeySequence::Cut });
    EXPECT_EQ(clipboardText(), made);
    EXPECT_EQ(password(), "");

    // Nothing to copy: whatever is on the clipboard stays.
    QTest::keySequence(window.get(), QKeySequence{ QKeySequence::Copy });
    EXPECT_EQ(clipboardText(), made);
}

TEST_F(Gui, ClearsTheClipboardOnQuitOnlyIfItIsOurs)
{
    click("generate");
    click("copy");
    EXPECT_EQ(clipboardText(), password());
    window->quit();
    EXPECT_EQ(clipboardText(), "");

    open(Settings{ });
    click("generate");
    click("copy");
    QApplication::clipboard()->setText("something else");
    window->quit();
    EXPECT_EQ(clipboardText(), "something else");
}

// "Never" means never, quitting included.
TEST_F(Gui, LeavesTheClipboardAloneIfAskedTo)
{
    Settings settings;
    settings.clipboardSeconds = 0;
    open(settings);
    click("generate");
    click("copy");
    EXPECT_EQ(message(), "Copied.");
    const QString made{ password() };
    window->quit();
    EXPECT_EQ(clipboardText(), made);
}

#if defined(GENX_BROKEN_GETRANDOM)
// broken_getrandom.cpp is linked to this program and takes the place of the function of the system.
TEST_F(Gui, ShowsThatThereIsNoRandomness)
{
    click("generate");
    ASSERT_EQ(password().size(), 32);
    click("copy");
    qputenv("GENX_GETRANDOM", "fail");
    click("generate");
    qunsetenv("GENX_GETRANDOM");
    EXPECT_EQ(password(), "");
    EXPECT_TRUE(message().startsWith("No password could be generated: ")) << qPrintable(message());
    // The timer of the message about the copied password must not wipe out this one.
    QTest::qWait(2500);
    EXPECT_TRUE(message().startsWith("No password could be generated: ")) << qPrintable(message());

    click("generate");
    EXPECT_EQ(password().size(), 32);
}
#endif

// A text field with the focus keeps Ctrl+C and Ctrl+X for its own text. Ctrl+N works there nevertheless, so the user
// would believe that the new password has been copied.
TEST_F(Gui, ShortcutsWorkAfterTypingInAField)
{
    const auto press{ [] (QKeySequence::StandardKey key) {
        QTest::keySequence(QApplication::focusWidget(), QKeySequence{ key });
    } };
    for (const char *const name: { "length", "add", "remove" }) {
        SCOPED_TRACE(name);
        QWidget *const field{ child<QWidget>(name) };
        for (const QKeySequence::StandardKey key: { QKeySequence::Copy, QKeySequence::Cut }) {
            QApplication::clipboard()->setText("old");
            field->setFocus();
            ASSERT_EQ(QApplication::focusWidget(), field);
            QTest::keyClicks(field, "9");
            press(QKeySequence::SelectAll);
            press(QKeySequence::New);
            const QString made{ password() };
            ASSERT_FALSE(made.isEmpty());
            press(key);
            EXPECT_EQ(clipboardText(), made);
        }
    }
}

// The menu that Qt offers for a text field copies on its own, and nothing would clear the clipboard afterwards.
// With other text on the clipboard and without a new password in between.
TEST_F(Gui, CopyInAFieldWithoutASelectionMeansThePassword)
{
    click("generate");
    const QString made{ password() };
    for (const char *const name: { "add", "remove", "length" }) {
        SCOPED_TRACE(name);
        QWidget *const field{ child<QWidget>(name) };
        field->setFocus();
        QTest::keyClicks(field, "2");
        QApplication::clipboard()->setText("other");
        QTest::keyClick(field, Qt::Key_C, Qt::ControlModifier);
        EXPECT_EQ(clipboardText(), made);
    }
    // Selected text of a field is still copied and cut as usual.
    QLineEdit *const edit{ child<QLineEdit>("add") };
    edit->setText("xyz");
    edit->setFocus();
    edit->selectAll();
    QTest::keyClick(edit, Qt::Key_X, Qt::ControlModifier);
    EXPECT_EQ(clipboardText(), "xyz");
    EXPECT_EQ(edit->text(), "");
    EXPECT_EQ(password(), made);
    QTest::keyClick(edit, Qt::Key_X, Qt::ControlModifier);
    EXPECT_EQ(clipboardText(), made);
    EXPECT_EQ(password(), "");
}

TEST_F(Gui, SaysThatTheSettingsCannotBeSaved)
{
    QFile file{ folder.filePath("file") };
    ASSERT_TRUE(file.open(QFile::WriteOnly));
    fileName = folder.filePath("file/Settings.ini");
    open(Settings{ });
    QString shown;
    QTimer::singleShot(0, [&shown] {
        if (QMessageBox *const box{ qobject_cast<QMessageBox *>(QApplication::activeModalWidget()) }) {
            shown = box->text();
            box->close();
        }
    });
    window->close();
    EXPECT_TRUE(shown.contains("could not be saved")) << qPrintable(shown);
    EXPECT_FALSE(window->isVisible());
}

// Two entries with the same underlined letter: the key would only mark them, one after the other.
TEST_F(Gui, UnderlinedLettersOfAMenuAreUnique)
{
    for (int language{ 0 }; language < languageCount(); ++language) {
        SCOPED_TRACE(language);
        Settings settings;
        settings.indexLanguage = language;
        open(settings);
        for (const QMenu *const menu: window->findChildren<QMenu *>()) {
            QStringList letters;
            for (const QAction *const action: menu->actions()) {
                const QString letter{ QKeySequence::mnemonic(action->text()).toString() };
                if (!letter.isEmpty()) {
                    EXPECT_FALSE(letters.contains(letter)) << qPrintable(action->text());
                    letters.append(letter);
                }
            }
        }
    }
}

TEST_F(Gui, FindsTheTextsOfQtUnderBothNames)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QString source{ QLibraryInfo::path(QLibraryInfo::TranslationsPath) + "/qtbase_fr.qm" };
#else
    const QString source{ QLibraryInfo::location(QLibraryInfo::TranslationsPath) + "/qtbase_fr.qm" };
#endif
    if (!QFile::exists(source))
        GTEST_SKIP() << "the translations of Qt are not installed";
    for (const char *const name: { "qtbase_fr.qm", "qt_fr.qm" }) {
        SCOPED_TRACE(name);
        const QTemporaryDir texts;
        QTranslator translator;
        EXPECT_FALSE(loadTextsOfQt(translator, "fr", texts.path()));
        ASSERT_TRUE(QFile::copy(source, texts.filePath(name)));
        EXPECT_TRUE(loadTextsOfQt(translator, "fr", texts.path()));
        EXPECT_EQ(translator.translate("QWidgetTextControl", "Select All"), QString::fromUtf8("Tout sélectionner"));
    }
}

TEST_F(Gui, ContextMenuOfThePasswordUsesTheClipboardGuard)
{
    click("show");
    click("generate");
    QLineEdit *const edit{ child<QLineEdit>("password") };
    QTimer::singleShot(0, [] {
        QMenu *const menu{ qobject_cast<QMenu *>(QApplication::activePopupWidget()) };
        ASSERT_NE(menu, nullptr);
        for (QAction *const action: menu->actions())
            if (action->text().contains("Copy"))
                action->trigger();
        menu->close();
    });
    const QPoint inside{ 5, 5 };
    QContextMenuEvent request{ QContextMenuEvent::Mouse, inside, edit->mapToGlobal(inside) };
    QApplication::sendEvent(edit, &request);
    QCoreApplication::processEvents();
    EXPECT_EQ(clipboardText(), password());
    EXPECT_TRUE(message().startsWith("Copied. The clipboard will be cleared")) << qPrintable(message());
    window->quit();
    EXPECT_EQ(clipboardText(), "");
}

// Selected text goes to the primary selection of X11, where nothing would clear it.
TEST_F(Gui, ThePasswordCannotBeSelected)
{
    click("show");
    click("generate");
    QLineEdit *const edit{ child<QLineEdit>("password") };
    const QPoint left{ 15, edit->height() / 2 }, right{ edit->width() - 15, edit->height() / 2 };
    QTest::mousePress(edit, Qt::LeftButton, Qt::NoModifier, left);
    QTest::mouseMove(edit, right);
    EXPECT_EQ(edit->selectedText(), "");
    QTest::mouseRelease(edit, Qt::LeftButton, Qt::NoModifier, right);
    EXPECT_EQ(edit->selectedText(), "");
    QTest::mouseDClick(edit, Qt::LeftButton, Qt::NoModifier, left);
    EXPECT_EQ(edit->selectedText(), "");
}

// Somebody logs out, but another program stops it. The window is closed only later.
TEST_F(Gui, QuitsProperlyAfterACancelledLogOut)
{
    for (const bool tray: { false, true }) {
        SCOPED_TRACE(tray);
        open(Settings{ }, tray);
        click("generate");
        click("copy");
        // Only Qt can make a QSessionManager. Nobody looks at this one.
        alignas(std::max_align_t) static char noManager[64];
        emit qApp->commitDataRequest(*reinterpret_cast<QSessionManager *>(noManager));
        EXPECT_EQ(clipboardText(), password());
        child<QSpinBox>("length")->setValue(99);
        QSignalSpy leaving{ window.get(), &Window::aboutToQuit };
        EXPECT_TRUE(window->close());
        EXPECT_EQ(leaving.count(), 1);
        EXPECT_EQ(clipboardText(), "");
        EXPECT_EQ(Settings::load(fileName).length, 99);
    }
}

TEST_F(Gui, SavesAndRestoresSettings)
{
    child<QSpinBox>("length")->setValue(77);
    child<QLineEdit>("add")->setText(QString::fromUtf8("\xE2\x82\xAC, \"b\\"));
    child<QLineEdit>("remove")->setText("lI ");
    click("symbols");
    click("avoidAmbiguous");
    click("show");
    click("generate");
    const QString secret{ password() };
    window->close();

    QFile file{ fileName };
    ASSERT_TRUE(file.open(QFile::ReadOnly));
    EXPECT_FALSE(QString::fromUtf8(file.readAll()).contains(secret));

    open(Settings::load(fileName));
    EXPECT_EQ(child<QSpinBox>("length")->value(), 77);
    EXPECT_EQ(child<QLineEdit>("add")->text(), QString::fromUtf8("\xE2\x82\xAC, \"b\\"));
    EXPECT_EQ(child<QLineEdit>("remove")->text(), "lI ");
    EXPECT_FALSE(child<SwitchButton>("symbols")->isChecked());
    EXPECT_TRUE(child<SwitchButton>("numeric")->isChecked());
    EXPECT_TRUE(child<SwitchButton>("avoidAmbiguous")->isChecked());
    EXPECT_FALSE(child<QToolButton>("show")->isChecked());
    EXPECT_EQ(password(), "");
}

TEST_F(Gui, ClosingHidesInTheTrayButExitQuits)
{
    for (const char *const name: { "exit", "trayExit" }) {
        SCOPED_TRACE(name);
        open(Settings{ }, true);
        QSignalSpy leaving{ window.get(), &Window::aboutToQuit };
        EXPECT_FALSE(window->close());
        EXPECT_FALSE(window->isVisible());
        EXPECT_EQ(leaving.count(), 0);
        EXPECT_TRUE(QFile::exists(fileName));

        window->show();
        child<QAction>(name)->trigger();
        EXPECT_EQ(leaving.count(), 1);
        // QApplication::quit() asks the window to close. It must agree now.
        EXPECT_TRUE(window->close());
    }
}

TEST_F(Gui, NewAndCopyNeverHandsOutAnOldPassword)
{
    emit window->newAndCopyPasswordRequested();
    const QString made{ password() };
    EXPECT_EQ(made.size(), 32);
    EXPECT_EQ(clipboardText(), made);

    child<QSpinBox>("length")->setValue(2);
    QApplication::clipboard()->setText("something else");
    emit window->newAndCopyPasswordRequested();
    EXPECT_EQ(clipboardText(), "something else");
}

TEST_F(Gui, SwitchesThemeAndLanguageWhileRunning)
{
    click("generate");
    const QString before{ password() };
    const QList<QAction *> menu{ child<QToolButton>("menu")->menu()->actions() };
    menu[1]->menu()->actions().at(1)->trigger();
    EXPECT_TRUE(qApp->styleSheet().contains("#292A2D"));

    menu[0]->menu()->actions().at(1)->trigger();
    QCoreApplication::processEvents();
    EXPECT_EQ(child<SwitchButton>("lowercase")->text(), QString::fromUtf8("Letras min\xC3\xBAsculas"));
    EXPECT_EQ(password(), before);

    menu[0]->menu()->actions().at(4)->trigger();
    EXPECT_EQ(QApplication::layoutDirection(), Qt::RightToLeft);
    menu[0]->menu()->actions().at(0)->trigger();
    QCoreApplication::processEvents();
    EXPECT_EQ(QApplication::layoutDirection(), Qt::LeftToRight);
    EXPECT_EQ(child<SwitchButton>("lowercase")->text(), "Lowercase letters");

    window->close();
    EXPECT_EQ(Settings::load(fileName).indexTheme, 1);
    EXPECT_EQ(Settings::load(fileName).indexLanguage, 0);
}

TEST(SettingsFile, SurvivesMissingAndBrokenValues)
{
    QTemporaryDir folder;
    const QString fileName{ folder.filePath("Settings.ini") };
    const Settings standard;

    const Settings missing{ Settings::load(fileName) };
    EXPECT_EQ(missing.length, 32);
    EXPECT_TRUE(missing.numeric && missing.symbols && missing.lowercase && missing.uppercase);

    QFile file{ fileName };
    ASSERT_TRUE(file.open(QFile::WriteOnly));
    file.write("[Settings]\nIndexLanguage=99\nIndexTheme=-1\nLength=0\nNumeric=maybe\nSymbols=false\nWords=x\n"
               "ClipboardSeconds=-5\nAdd=a,b\n");
    file.close();
    const Settings broken{ Settings::load(fileName) };
    EXPECT_EQ(broken.indexLanguage, standard.indexLanguage);
    EXPECT_EQ(broken.indexTheme, standard.indexTheme);
    EXPECT_EQ(broken.length, standard.length);
    EXPECT_TRUE(broken.numeric);
    EXPECT_FALSE(broken.symbols);
    EXPECT_EQ(broken.words, standard.words);
    EXPECT_EQ(broken.clipboardSeconds, standard.clipboardSeconds);
    EXPECT_EQ(broken.add, "a,b");
}

TEST(SettingsFile, ReadsFilesOfOlderVersions)
{
    QTemporaryDir folder;
    QFile file{ folder.filePath("Settings.ini") };
    ASSERT_TRUE(file.open(QFile::WriteOnly));
    // As version 2.0.0 wrote it
    file.write("[Settings]\nAdd=tlpoey\nHidePassword=false\nIndexLanguage=2\nIndexTheme=1\nLength=12\nLowercase=true\n"
               "Numeric=true\nRemove=cnjiu\nSymbols=false\nUppercase=true\n");
    file.close();
    const Settings old{ Settings::load(file.fileName()) };
    EXPECT_EQ(old.add, "tlpoey");
    EXPECT_EQ(old.remove, "cnjiu");
    EXPECT_FALSE(old.hidePassword);
    EXPECT_EQ(old.indexLanguage, 2);
    EXPECT_EQ(old.indexTheme, 1);
    EXPECT_EQ(old.length, 12);
    EXPECT_FALSE(old.symbols);
    EXPECT_TRUE(old.customTitleBar);
    EXPECT_FALSE(old.passphrase);
}

// Written by hand, or by a program built with the other version of Qt. Read as anything else but UTF-8, one added
// character would become two that nobody has asked for.
TEST(SettingsFile, IsUtf8WithEveryVersionOfQt)
{
    QTemporaryDir folder;
    QFile file{ folder.filePath("Settings.ini") };
    ASSERT_TRUE(file.open(QFile::WriteOnly));
    file.write("[Settings]\nAdd=\xC3\xA4\xE2\x82\xAC\xF0\x9F\x94\x92\nRemove=\xC3\xA9\nSeparator=\" \xC2\xB7 \"\n");
    file.close();
    const Settings settings{ Settings::load(file.fileName()) };
    EXPECT_EQ(settings.add, QString::fromUtf8("\xC3\xA4\xE2\x82\xAC\xF0\x9F\x94\x92"));
    EXPECT_EQ(settings.remove, QString::fromUtf8("\xC3\xA9"));
    EXPECT_EQ(settings.separator, QString::fromUtf8(" \xC2\xB7 "));

    ASSERT_TRUE(settings.save(file.fileName()));
    EXPECT_EQ(Settings::load(file.fileName()).add, settings.add);
    EXPECT_EQ(Settings::load(file.fileName()).separator, settings.separator);

    // As Qt 5 writes it
    ASSERT_TRUE(file.open(QFile::WriteOnly));
    file.write("[Settings]\nAdd=\\xe4\\x20ac\\xd83d\\xdd12\n");
    file.close();
    EXPECT_EQ(Settings::load(file.fileName()).add, settings.add);
}

// config/Settings.ini has to list every setting with its standard value.
TEST(SettingsFile, SampleHoldsTheStandardSettings)
{
    QTemporaryDir folder;
    ASSERT_TRUE(Settings{ }.save(folder.filePath("Settings.ini")));
    const QSettings saved{ folder.filePath("Settings.ini"), QSettings::IniFormat };
    const QSettings sample{ QStringLiteral(GENX_SOURCE_DIR "/config/Settings.ini"), QSettings::IniFormat };
    EXPECT_EQ(sample.allKeys(), saved.allKeys());
    for (const QString &key: saved.allKeys())
        EXPECT_EQ(sample.value(key).toString(), saved.value(key).toString()) << key.toStdString();
}

TEST(ClipboardGuard, ClearsAfterTheDelay)
{
    ClipboardGuard guard;
    QSignalSpy cleared{ &guard, &ClipboardGuard::cleared };
    guard.copy("secret", 1);
    EXPECT_EQ(clipboardText(), "secret");
    EXPECT_TRUE(guard.holdsSecret());
    EXPECT_TRUE(cleared.count() == 1 || cleared.wait(5000));
    EXPECT_EQ(cleared.count(), 1);
    EXPECT_EQ(clipboardText(), "");
    EXPECT_FALSE(guard.holdsSecret());
}

TEST(ClipboardGuard, LeavesOtherContentAlone)
{
    ClipboardGuard guard;
    QSignalSpy cleared{ &guard, &ClipboardGuard::cleared };
    guard.copy("secret", 3600000);
    QApplication::clipboard()->setText("shopping list");
    EXPECT_FALSE(guard.holdsSecret());
    guard.clearIfOurs();
    EXPECT_EQ(clipboardText(), "shopping list");
    EXPECT_EQ(cleared.count(), 0);
    // Forgotten: the same text copied by the user later is not ours either.
    QApplication::clipboard()->setText("secret");
    guard.clearIfOurs();
    EXPECT_EQ(clipboardText(), "secret");

    // Without a delay it is for good, also if there was one the last time.
    guard.copy("secret", 3600000);
    guard.copy("secret", 0);
    EXPECT_FALSE(guard.holdsSecret());
    guard.clearIfOurs();
    EXPECT_EQ(clipboardText(), "secret");
    EXPECT_EQ(cleared.count(), 0);
}

TEST(SwitchButton, ReportsOnlyRealChanges)
{
    SwitchButton button{ "text", true };
    QSignalSpy changes{ &button, &SwitchButton::stateChanged };
    button.setChecked(false);
    EXPECT_EQ(changes.count(), 0);
    button.click();
    EXPECT_TRUE(button.isChecked());
    EXPECT_EQ(changes.count(), 1);
    button.setChecked(true);
    EXPECT_EQ(changes.count(), 1);
    button.setChecked(false);
    EXPECT_EQ(changes.count(), 2);
    button.setLayoutDirection(Qt::RightToLeft);
    EXPECT_FALSE(button.grab().isNull());
}

// The .qm files are checked in, so nothing else would notice one that is out of date, or a text without translation.
TEST(Translations, AreCompleteAndUpToDate)
{
    for (const char *const language: { "es", "fr", "ja", "ar" }) {
        SCOPED_TRACE(language);
        QTranslator translator;
        ASSERT_TRUE(translator.load(QStringLiteral(":/i18n/%1.qm").arg(language)));
        QFile file{ QStringLiteral(GENX_SOURCE_DIR "/i18n/%1.ts").arg(language) };
        ASSERT_TRUE(file.open(QFile::ReadOnly));

        QXmlStreamReader xml{ &file };
        QString context, source;
        int messages{ 0 };
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement)
                continue;
            if (xml.name() == QLatin1String("name")) {
                context = xml.readElementText();
            } else if (xml.name() == QLatin1String("source")) {
                source = xml.readElementText();
            } else if (xml.name() == QLatin1String("translation")) {
                EXPECT_FALSE(xml.attributes().hasAttribute("type")) << qPrintable(source);
                const QString translation{ xml.readElementText() };
                EXPECT_FALSE(translation.isEmpty()) << qPrintable(source);
                EXPECT_EQ(translator.translate(qUtf8Printable(context), qUtf8Printable(source)), translation)
                    << qPrintable(source);
                ++messages;
            }
        }
        EXPECT_FALSE(xml.hasError());
        EXPECT_GT(messages, 70);
    }
}

// isUsableCharacter() has its own table. Qt comes with one as well, so compare them. Characters that are newer than
// Unicode 13 are left out, because it depends on the version of Qt whether it knows them.
TEST(Unicode, UsableCharactersMatchTheCategoriesQtKnows)
{
    int refused{ 0 };
    for (char32_t c{ 0 }; c <= 0x10FFFF; ++c) {
        if (c == U' ' || QChar::unicodeVersion(c) > QChar::Unicode_13_0)
            continue;
        const bool usable{ genx::isUsableCharacter(c) };
        switch (QChar::category(c)) {
        case QChar::Mark_NonSpacing:
        case QChar::Mark_SpacingCombining:
        case QChar::Mark_Enclosing:
        case QChar::Separator_Space:
        case QChar::Separator_Line:
        case QChar::Separator_Paragraph:
        case QChar::Other_Control:
        case QChar::Other_Format:
        case QChar::Other_Surrogate:
            EXPECT_FALSE(usable) << genx::codePointName(c);
            break;
        case QChar::Other_NotAssigned:
        case QChar::Other_PrivateUse:
            break;
        default:
            refused += usable? 0: 1;
        }
        if (QChar::combiningClass(c) != 0) {
            EXPECT_FALSE(usable) << genx::codePointName(c);
        }
    }
    // 232 conjoining Hangul, 3 Hangul fillers, 1 empty braille pattern, 26 regional indicators, 5 skin tones
    EXPECT_EQ(refused, 267);
}

int main(int argc, char *argv[])
{
    testing::InitGoogleTest(&argc, argv);
    QApplication app{ argc, argv };
    app.setApplicationName("GenXPassword");
    app.setApplicationVersion(GENX_VERSION);
    // The program writes numbers as the system does. The tests must not depend on whether that is "77.5" or "77,5".
    QLocale::setDefault(QLocale::c());
    return RUN_ALL_TESTS();
}
