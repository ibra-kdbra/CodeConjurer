// The window, used through keys and the mouse, without a display.
#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QHelpEvent>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStyleFactory>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QToolBar>
#include <QToolTip>
#include <QWheelEvent>
#include <QXmlStreamReader>
#include <algorithm>
#include <map>
#include <memory>
#include <set>

#include "window/main_window.hpp"
#include "window/options.hpp"
#include "window/style.hpp"

#if defined(Q_OS_UNIX)
#include <sys/resource.h>

#include <csignal>
#endif

using namespace algo;

namespace {

class Window : public ::testing::Test {
protected:
    void SetUp() override {
        window = std::make_unique<MainWindow>(false);
        window->show();
        window->activateWindow();
        QApplication::setActiveWindow(window.get());
        QCoreApplication::processEvents();
        speed(0);
    }

    template <typename T>
    T* find(const char* name) {
        T* widget = window->findChild<T*>(QString::fromLatin1(name));
        EXPECT_NE(widget, nullptr) << name;
        return widget;
    }
    QLineEdit* field() { return find<QLineEdit>("value"); }
    QPushButton* operation(const std::string& id) { return find<QPushButton>(("operation:" + id).c_str()); }
    void speed(int value) { find<QSlider>("speed")->setValue(value); }
    void click(QWidget* widget) { QTest::mouseClick(widget, Qt::LeftButton); }

    // Types a text into the field and presses a button.
    void run(const std::string& id, const std::string& text = "") {
        field()->setText(toQt(text));
        click(operation(id));
    }
    void key(Qt::Key code, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QTest::keyClick(QApplication::focusWidget() != nullptr ? QApplication::focusWidget() : window.get(), code, modifiers);
    }
    QDialog* questions() { return window->findChild<QDialog*>("questions"); }
    void answer(QDialog* dialog, const std::vector<std::string>& texts, QDialogButtonBox::StandardButton button = QDialogButtonBox::Ok) {
        const QList<QLineEdit*> fields = dialog->findChildren<QLineEdit*>();
        ASSERT_EQ(static_cast<std::size_t>(fields.size()), texts.size());
        for (std::size_t i = 0; i < texts.size(); ++i) fields[static_cast<int>(i)]->setText(toQt(texts[i]));
        click(dialog->findChild<QDialogButtonBox*>()->button(button));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    int nodeWith(const std::string& text) {
        for (const PictureNode& node : window->canvas().picture().nodes)
            if (node.text == text) return node.id;
        ADD_FAILURE() << "no node " << text;
        return 0;
    }
    QPoint placeOf(int id) {
        for (const PictureNode& node : window->canvas().picture().nodes)
            if (node.id == id) return window->canvas().toScreen(node.x, node.y).toPoint();
        ADD_FAILURE() << "no node " << id;
        return {};
    }
    int nodeWithTip(const std::string& tip) {
        for (const PictureNode& node : window->canvas().picture().nodes)
            if (node.tip == tip) return node.id;
        ADD_FAILURE() << "no node with the tip " << tip;
        return 0;
    }
    void clickNode(int id) { QTest::mouseClick(&window->canvas(), Qt::LeftButton, Qt::NoModifier, placeOf(id)); }

    static std::vector<std::string> textsOf(const Picture& picture) {
        std::vector<std::string> texts;
        for (const PictureNode& node : picture.nodes) texts.push_back(node.text);
        for (const PictureLabel& label : picture.labels) texts.push_back(label.text);
        return texts;
    }
    // Drawing, status line and content belong together, and everything is visible.
    void expectAgreement(const std::string& name) {
        ASSERT_FALSE(window->isPlaying()) << name;
        const Page& page = window->page();
        EXPECT_EQ(textsOf(window->canvas().picture()), textsOf(page.picture())) << name;
        const QString content = find<QLabel>("contentText")->text();
        EXPECT_TRUE(content.startsWith(toQt(page.title() + ": " + page.countText()))) << name << ": " << content.toStdString();
        EXPECT_EQ(find<QLabel>("operationText")->text(), toQt(plural(page.operationCount(), "operation"))) << name;
        const Canvas& canvas = window->canvas();
        const QRectF area = QRectF(canvas.rect()).adjusted(-0.5, -0.5, 0.5, 0.5);
        for (const PictureNode& node : canvas.picture().nodes) {
            const QRectF box(canvas.toScreen(node.x - node.width / 2, node.y - node.height / 2),
                             canvas.toScreen(node.x + node.width / 2, node.y + node.height / 2));
            ASSERT_TRUE(area.contains(box)) << name << ": " << node.text << " is outside";
        }
    }

    std::unique_ptr<MainWindow> window;
};

QByteArray contentOf(const QString& path) {
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::ReadOnly)) << path.toStdString();
    return file.readAll();
}

void writeFile(const QString& path, const QByteArray& content) {
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(content);
}

} // namespace

TEST_F(Window, RunsEveryOperationOnEveryPage) {
    for (const std::string& kind : allKinds())
        for (const std::string content : {"empty", "one", "example", "random"})
            for (const std::string input : {"5", "7, 3 12", "0986", "word", ""}) {
                ASSERT_TRUE(window->setPage(kind));
                for (const Operation& each : window->page().operations()) {
                    window->clearPage();
                    if (content == "one") run(window->page().operations()[0].id, kind == "four-wheels" ? "0001" : "5");
                    if (content == "example") window->fillWithExample();
                    if (content == "random") window->fillWithRandom();
                    const std::string name = kind + ", " + content + ", " + each.id + ", \"" + input + "\"";
                    run(each.id, input);
                    if (!each.questions.empty()) {
                        QDialog* dialog = questions();
                        ASSERT_NE(dialog, nullptr) << name;
                        answer(dialog, std::vector<std::string>(each.questions.size(), input));
                        if (QDialog* open = questions()) { // refused: the reason is shown there
                            EXPECT_FALSE(open->findChild<QLabel*>("problem")->text().isEmpty()) << name;
                            answer(open, std::vector<std::string>(each.questions.size(), ""), QDialogButtonBox::Cancel);
                        }
                        ASSERT_EQ(questions(), nullptr) << name;
                    } else {
                        EXPECT_FALSE(window->lastMessage().isEmpty()) << name;
                    }
                    expectAgreement(name);
                }
            }
}

TEST_F(Window, KeepsAnInvalidEntryInTheField) {
    window->setPage("ring-queue");
    field()->setFocus();
    QTest::keyClicks(field(), "4 abc");
    key(Qt::Key_Return);
    EXPECT_EQ(field()->text(), "4 abc");
    EXPECT_EQ(find<QLabel>("caption")->text(), "Not done: \"abc\" is not a whole number.");
    EXPECT_EQ(window->page().count(), 0u);
    field()->setText("4 8 15");
    key(Qt::Key_Return); // the main operation
    EXPECT_EQ(field()->text(), "");
    EXPECT_EQ(window->page().asText(), "4,8,15");
    expectAgreement("after Enter");
    EXPECT_TRUE(find<QPlainTextEdit>("log")->toPlainText().contains("Enqueued: 4, 8, 15."));
}

TEST_F(Window, KeysWorkOutsideOfTextFields) {
    window->setPage("linked-list");
    window->canvas().setFocus();
    key(Qt::Key_M, Qt::ControlModifier);
    EXPECT_EQ(window->page().count(), 6u);
    key(Qt::Key_C, Qt::ControlModifier);
    EXPECT_EQ(window->page().count(), 0u);
    expectAgreement("clear");
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(window->page().count(), 6u);
    expectAgreement("undo");
    key(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(window->page().count(), 0u);
    key(Qt::Key_R, Qt::ControlModifier);
    EXPECT_EQ(window->page().count(), 9u);
    EXPECT_EQ(find<QSpinBox>("seed")->value(), 2);
    key(Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(QApplication::clipboard()->text(), toQt(window->page().asText()));

    for (std::size_t i = 1; i <= allKinds().size(); ++i) {
        key(Qt::Key_Tab, Qt::ControlModifier);
        EXPECT_EQ(window->page().kind(), allKinds()[i % allKinds().size()]);
    }
    key(Qt::Key_Tab, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(window->page().kind(), allKinds().back());
    window->setPage("linked-list");
    EXPECT_EQ(window->page().count(), 9u); // each page keeps its content

    for (std::size_t i = 1; i <= allThemes().size(); ++i) {
        key(Qt::Key_T, Qt::ControlModifier);
        EXPECT_EQ(window->theme().name, allThemes()[i % allThemes().size()].name);
    }
    const double fitted = window->canvas().scale();
    key(Qt::Key_Plus, Qt::ControlModifier);
    EXPECT_GT(window->canvas().scale(), fitted);
    key(Qt::Key_Minus, Qt::ControlModifier);
    key(Qt::Key_Minus, Qt::ControlModifier);
    EXPECT_LT(window->canvas().scale(), fitted);
    key(Qt::Key_0, Qt::ControlModifier);
    EXPECT_DOUBLE_EQ(window->canvas().scale(), fitted);

    key(Qt::Key_A, Qt::ControlModifier);
    QMessageBox* about = window->findChild<QMessageBox*>("about");
    ASSERT_NE(about, nullptr);
    delete about;
    window->activateWindow();
    window->canvas().setFocus();
    key(Qt::Key_F1);
    QTableWidget* keys = window->findChild<QTableWidget*>("keyTable");
    ASSERT_NE(keys, nullptr);
    QStringList listed;
    for (int row = 0; row < keys->rowCount(); ++row) listed << keys->item(row, 0)->text();
    const QString all = listed.join("\n");
    for (const char* expected : {"Ctrl+C", "Ctrl+E", "Ctrl+I", "Ctrl+A", "Ctrl+Q", "Ctrl+T", "Ctrl+Tab", "Ctrl+Shift+Tab", "Ctrl+Z",
                                 "Ctrl+Shift+Z", "Ctrl++", "Ctrl+-", "Ctrl+0", "F1", "F5", "F6", "F7"})
        EXPECT_TRUE(all.contains(expected)) << expected;
    delete window->findChild<QDialog*>("keys");
    window->activateWindow();
    window->canvas().setFocus();
    for (const auto& [code, name] : {std::pair<Qt::Key, const char*>{Qt::Key_I, "Import"}, {Qt::Key_E, "Export"}, {Qt::Key_P, "Save picture"}}) {
        key(code, Qt::ControlModifier);
        const QList<QDialog*> dialogs = window->findChildren<QDialog*>();
        ASSERT_EQ(dialogs.size(), 1) << name;
        EXPECT_EQ(dialogs[0]->windowTitle(), name);
        delete dialogs[0];
        window->activateWindow();
        window->canvas().setFocus();
    }
    key(Qt::Key_Q, Qt::ControlModifier);
    EXPECT_FALSE(window->isVisible());
}

TEST_F(Window, KeysHaveTheirUsualMeaningInTextFields) {
    window->setPage("stack");
    run("push", "1 2 3");
    field()->setFocus();
    QTest::keyClicks(field(), "456");
    key(Qt::Key_A, Qt::ControlModifier);
    EXPECT_EQ(field()->selectedText(), "456");
    EXPECT_EQ(window->findChild<QMessageBox*>("about"), nullptr);
    QApplication::clipboard()->clear();
    key(Qt::Key_C, Qt::ControlModifier);
    EXPECT_EQ(QApplication::clipboard()->text(), "456");
    EXPECT_EQ(window->page().count(), 3u);
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(field()->text(), "");
    EXPECT_EQ(window->page().count(), 3u);
    // Nothing is left to undo in the field, so the key is for the page.
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(window->page().count(), 0u);
}

TEST_F(Window, EverythingCanBeReachedWithTheKeyboard) {
    for (const std::string& kind : allKinds()) {
        window->setPage(kind);
        window->canvas().setFocus();
        std::set<QWidget*> reached;
        for (int i = 0; i < 80; ++i) {
            key(Qt::Key_Tab);
            reached.insert(QApplication::focusWidget());
        }
        std::vector<QWidget*> expected{field(), &window->canvas(), find<QComboBox>("page"), find<QSlider>("speed"), find<QPlainTextEdit>("log")};
        for (const Operation& each : window->page().operations()) expected.push_back(operation(each.id));
        for (QWidget* widget : expected) EXPECT_EQ(reached.count(widget), 1u) << kind << ": " << widget->objectName().toStdString();
        for (QWidget* widget : reached) {
            const auto* button = qobject_cast<QPushButton*>(widget);
            EXPECT_FALSE(widget->accessibleName().isEmpty() && (button == nullptr || button->text().isEmpty()))
                << kind << ": " << widget->objectName().toStdString() << " " << widget->metaObject()->className() << " has no name";
        }
    }
}

TEST_F(Window, ThemesReachEveryPart) {
    for (const Theme& theme : allThemes()) {
        ASSERT_TRUE(window->setTheme(theme.name));
        window->setPage("four-wheels");
        for (const QWidget* widget : window->findChildren<QWidget*>()) {
            EXPECT_EQ(widget->palette().color(QPalette::Window), colourOf(theme.window)) << theme.name << ": " << widget->metaObject()->className();
            EXPECT_EQ(widget->palette().color(QPalette::Base), colourOf(theme.field)) << theme.name;
            EXPECT_EQ(widget->palette().color(QPalette::Button), colourOf(theme.button)) << theme.name;
        }
        const QImage image = window->grab().toImage();
        // On a screen with scaling, the picture has more pixels than the window has points.
        const auto pixel = [&](const QWidget* widget, QPoint place) {
            return image.pixelColor((QPointF(widget->mapTo(window.get(), place)) * image.devicePixelRatio()).toPoint());
        };
        EXPECT_EQ(pixel(&window->canvas(), {20, 20}), colourOf(theme.canvas)) << theme.name;
        EXPECT_EQ(pixel(find<QPlainTextEdit>("log"), {200, 60}), colourOf(theme.field)) << theme.name;
        EXPECT_EQ(pixel(window->centralWidget(), {2, 2}), colourOf(theme.window)) << theme.name;
        EXPECT_EQ(find<QComboBox>("theme")->currentText(), toQt(theme.title));
    }
    EXPECT_FALSE(window->setTheme("pink"));
    // The line above the drawing changes its colour, too, whatever it tells.
    for (const Theme& next : allThemes())
        for (const std::string value : {"0001", "x"}) {
            window->setTheme(allThemes()[&next == &allThemes().front() ? 1 : 0].name);
            window->clearPage();
            run("forbid", value);
            window->setTheme(next.name);
            EXPECT_EQ(find<QLabel>("caption")->palette().color(QPalette::WindowText), colourOf(value == "x" ? next.warning : next.windowText))
                << next.name << ", " << value;
        }
}

TEST_F(Window, AnimationsCanBeControlled) {
    window->setPage("search-tree");
    window->fillWithExample();
    speed(1);
    click(operation("in-order"));
    EXPECT_TRUE(window->isPlaying());
    EXPECT_TRUE(find<QLabel>("caption")->text().contains("number 1 of 8"));
    click(find<QPushButton>("step"));
    EXPECT_TRUE(find<QLabel>("caption")->text().contains("number 2 of 8"));
    EXPECT_TRUE(find<QPushButton>("pause")->isChecked());
    EXPECT_EQ(window->canvas().marks().size(), 2u);
    for (int i = 0; i < 6; ++i) key(Qt::Key_F6);
    EXPECT_TRUE(find<QLabel>("caption")->text().contains("number 8 of 8"));
    key(Qt::Key_F6);
    EXPECT_FALSE(window->isPlaying());
    EXPECT_TRUE(find<QLabel>("caption")->text().startsWith("In-order: 10, 25"));
    expectAgreement("after stepping");

    // The way of a search that finds nothing ends with the same words as without an animation.
    run("find", "26");
    ASSERT_TRUE(window->isPlaying());
    click(find<QPushButton>("stop"));
    EXPECT_TRUE(find<QLabel>("caption")->text().startsWith("Not done: 26 is not in the tree; "));
    window->fillWithExample();

    // Every other action ends an animation.
    const std::vector<std::function<void()>> endings{[&] { click(find<QPushButton>("stop")); }, [&] { speed(0); },
                                                     [&] { window->undo(); window->redo(); },   [&] { run("find", "xyz"); },
                                                     [&] { window->setPage("stack"); window->setPage("search-tree"); },
                                                     [&] { window->clearPage(); }};
    for (std::size_t i = 0; i < endings.size(); ++i) {
        speed(1);
        click(operation("level-order"));
        ASSERT_TRUE(window->isPlaying()) << i;
        endings[i]();
        EXPECT_FALSE(window->isPlaying()) << i;
        window->canvas().fit();
        QTest::qWait(350); // the last movement
        expectAgreement("ending " + std::to_string(i));
    }
}

TEST_F(Window, AnimationsEndByThemselves) {
    window->setPage("heap");
    window->fillWithExample();
    speed(10);
    click(operation("extract"));
    ASSERT_TRUE(window->isPlaying());
    EXPECT_TRUE(QTest::qWaitFor([&] { return !window->isPlaying(); }, 5000));
    QTest::qWait(50);
    expectAgreement("after the animation");
    EXPECT_EQ(find<QLabel>("caption")->text(), "Extracted: 1.");
}

TEST_F(Window, CanBeClosedDuringAnAnimation) {
    for (const std::string kind : {"search-tree", "four-wheels"}) {
        window->setPage(kind);
        window->fillWithExample();
        speed(5);
        click(operation(kind == "four-wheels" ? "search" : "pre-order"));
        ASSERT_TRUE(window->isPlaying());
        QTest::qWait(30);
        window->close();
        EXPECT_FALSE(window->isPlaying());
        window->show();
        click(operation(kind == "four-wheels" ? "search" : "pre-order"));
        window = std::make_unique<MainWindow>(false); // the old one is destroyed while it plays
        window->show();
        QTest::qWait(30);
    }
}

TEST_F(Window, NodesCanBeChosenWithTheMouse) {
    window->setPage("binary-tree");
    window->fillWithExample();
    window->resize(900, 640);
    QCoreApplication::processEvents();
    clickNode(nodeWith("4"));
    clickNode(nodeWith("2"));
    EXPECT_EQ(window->canvas().marks().size(), 2u);
    click(operation("distance"));
    EXPECT_EQ(questions(), nullptr);
    EXPECT_TRUE(window->lastMessage().startsWith("The distance of 4 and 2 is 5 edges"));
    clickNode(nodeWith("4")); // no longer chosen
    click(operation("ancestor-climb"));
    ASSERT_NE(questions(), nullptr);
    answer(questions(), {"4", "99"});
    ASSERT_NE(questions(), nullptr);
    EXPECT_EQ(questions()->findChild<QLabel*>("problem")->text(), "99 is not in the tree");
    answer(questions(), {"4", "2"});
    EXPECT_EQ(questions(), nullptr);
    EXPECT_EQ(window->lastMessage(), "The lowest common ancestor of 4 and 2 is 8.");
    clickNode(nodeWith("5"));
    run("mirror");
    run("flatten");
    window->undo();
    EXPECT_EQ(window->canvas().marks().size(), 2u); // still the same nodes
    window->undo();
    run("show", "1,2,3,4,5,6");
    EXPECT_EQ(window->canvas().marks().size(), 0u); // other nodes, though some have the same values
    window->undo();
    clickNode(nodeWith("5"));
    click(operation("shared"));
    EXPECT_EQ(questions(), nullptr);
    EXPECT_TRUE(window->lastMessage().startsWith("2 nodes have a value that also occurs in the part below 5."))
        << window->lastMessage().toStdString();
}

TEST_F(Window, ShowsWhatWasTypedAsPlainText) {
    window->setPage("binary-tree");
    window->fillWithExample();
    run("distance");
    answer(questions(), {"<b>1</b>", "2"});
    ASSERT_NE(questions(), nullptr);
    const QLabel* problem = questions()->findChild<QLabel*>("problem");
    EXPECT_EQ(problem->text(), "\"<b>1</b>\" is not a whole number");
    EXPECT_EQ(problem->textFormat(), Qt::PlainText);
    answer(questions(), {"", ""}, QDialogButtonBox::Cancel);
    EXPECT_EQ(find<QLabel>("caption")->textFormat(), Qt::PlainText);

    window->setPage("trie");
    run("insert", "a<b>&");
    const QPoint place = placeOf(nodeWith("<"));
    QHelpEvent event(QEvent::ToolTip, place, window->canvas().mapToGlobal(place));
    QApplication::sendEvent(&window->canvas(), &event);
    EXPECT_EQ(QToolTip::text(), "<span>&quot;a&lt;&quot;</span>");
    QToolTip::hideText();
}

TEST_F(Window, CancelEndsAQuestion) {
    window->setPage("linked-list");
    window->fillWithExample();
    const std::string before = window->page().save();
    run("add-after", "77");
    ASSERT_NE(questions(), nullptr);
    answer(questions(), {"7"}, QDialogButtonBox::Cancel);
    EXPECT_EQ(questions(), nullptr);
    EXPECT_EQ(window->page().save(), before);
    EXPECT_EQ(field()->text(), "77");
    run("add-after", "77");
    answer(questions(), {"7"});
    EXPECT_EQ(window->page().asText(), "12,7,77,31,7,25,3");
    EXPECT_EQ(field()->text(), "");
}

TEST_F(Window, TheOfferToSortWorks) {
    window->setPage("binary-tree");
    run("sorted", "9,1,4");
    QPushButton* offer = find<QPushButton>("offer");
    ASSERT_TRUE(offer->isVisible());
    EXPECT_EQ(offer->text(), "Sort it");
    click(offer);
    EXPECT_FALSE(offer->isVisible());
    EXPECT_EQ(window->page().asText(), "4,1,9");
}

TEST_F(Window, WheelsCanBeTurnedAfterResizing) {
    window->setPage("four-wheels");
    for (const QSize size : {QSize(1200, 800), QSize(800, 600), QSize(1500, 700)}) {
        window->resize(size);
        window->clearPage();
        QCoreApplication::processEvents();
        clickNode(nodeWithTip("NOW, wheel 2: one digit up"));
        clickNode(nodeWithTip("NOW, wheel 4: one digit down"));
        EXPECT_NE(window->page().save().find("now: 0109\npresses: 2\n"), std::string::npos);
        clickNode(nodeWithTip("TARGET, wheel 1: one digit down"));
        EXPECT_NE(window->page().save().find("target: 9000\n"), std::string::npos);
    }
    const auto turn = [&](const std::string& tip, int angle) {
        const QPoint place = placeOf(nodeWithTip(tip));
        QWheelEvent event(place, window->canvas().mapToGlobal(place), QPoint(), QPoint(0, angle), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(&window->canvas(), &event);
    };
    turn("START, wheel 1 shows 0", 120);
    turn("START, wheel 1 shows 1", 60);
    turn("START, wheel 1 shows 1", 60);
    turn("START, wheel 2 shows 0", -120);
    EXPECT_NE(window->page().save().find("start: 2900\n"), std::string::npos);

    window->canvas().setFocus();
    key(Qt::Key_Left); // wheel 1 of the start
    for (const Qt::Key digit : {Qt::Key_0, Qt::Key_9, Qt::Key_8, Qt::Key_6}) key(digit);
    key(Qt::Key_Up);
    EXPECT_NE(window->page().save().find("start: 0987\n"), std::string::npos);
    expectAgreement("wheels");
}

TEST_F(Window, ThePuzzleCanBeSolvedFromBeginningToEnd) {
    window->setPage("four-wheels");
    run("target", "0003");
    QPlainTextEdit* notes = find<QPlainTextEdit>("notes");
    notes->setPlainText("0 0 0 1");
    click(find<QPushButton>("useNotes"));
    EXPECT_EQ(window->page().count(), 1u);
    const int up = nodeWithTip("NOW, wheel 4: one digit up");
    clickNode(up);
    EXPECT_EQ(find<QLabel>("caption")->text(), "Not done: 0001 is forbidden.");
    ASSERT_EQ(window->canvas().marks().size(), 1u);
    EXPECT_EQ(window->canvas().marks()[0].mark, Mark::Refused);
    clickNode(nodeWithTip("NOW, wheel 3: one digit up"));
    for (int i = 0; i < 3; ++i) clickNode(up);
    clickNode(nodeWithTip("NOW, wheel 3: one digit down"));
    EXPECT_TRUE(window->lastMessage().contains("This is the target!"));
    speed(1);
    click(operation("solve"));
    ASSERT_TRUE(window->isPlaying());
    for (int i = 0; i < 5; ++i) click(find<QPushButton>("step"));
    EXPECT_EQ(find<QLabel>("caption")->text(), "Press 5 of 5: 0003.");
    click(find<QPushButton>("step"));
    EXPECT_FALSE(window->isPlaying());
    notes->setPlainText("12");
    click(find<QPushButton>("useNotes"));
    EXPECT_EQ(notes->toPlainText(), "12");
    EXPECT_EQ(window->page().count(), 1u);
}

TEST_F(Window, TheDrawingCanBeMovedAndZoomedWithTheMouse) {
    window->setPage("heap");
    window->fillWithExample();
    Canvas& canvas = window->canvas();
    const QPoint before = placeOf(nodeWith("1"));
    // QTest::mouseMove of Qt 5 moves only the cursor, which sends no events without a screen.
    const auto drag = [&](const QPoint& place) {
        QMouseEvent event(QEvent::MouseMove, place, canvas.mapToGlobal(place), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&canvas, &event);
    };
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, {100, 100});
    drag({130, 100});
    drag({160, 120});
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, {160, 120});
    EXPECT_EQ(placeOf(nodeWith("1")) - before, QPoint(60, 20));
    const QPoint anchor = placeOf(nodeWith("9"));
    const double scale = canvas.scale();
    QWheelEvent event(anchor, canvas.mapToGlobal(anchor), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&canvas, &event);
    EXPECT_NEAR(canvas.scale(), scale * 1.2, 1e-9);
    EXPECT_LE((placeOf(nodeWith("9")) - anchor).manhattanLength(), 1);
    for (int i = 0; i < 100; ++i) QTest::keyClick(&canvas, Qt::Key_Left);
    canvas.fit();
    expectAgreement("fit");
}

// A part of the drawing was made larger, and then something else is drawn.
TEST_F(Window, NewContentIsVisibleAfterZooming) {
    std::string many = "0";
    for (int i = 1; i < 300; ++i) many += "," + std::to_string(i);
    Canvas& canvas = window->canvas();
    const auto lookAt = [&](const std::string& text) {
        canvas.fit();
        const QPoint anchor = placeOf(nodeWith(text));
        for (int i = 0; i < 12; ++i) {
            QWheelEvent event(anchor, canvas.mapToGlobal(anchor), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(&canvas, &event);
        }
        // The mouse is on a whole pixel, and enlarging also enlarges the distance from it to the node.
        ASSERT_TRUE(canvas.rect().adjusted(-10, -10, 10, 10).contains(placeOf(nodeWith(text))));
    };
    const auto visible = [&] {
        for (const PictureNode& node : canvas.picture().nodes)
            if (QRectF(canvas.rect()).intersects(QRectF(canvas.toScreen(node.x - node.width / 2, node.y - node.height / 2),
                                                        canvas.toScreen(node.x + node.width / 2, node.y + node.height / 2))))
                return true;
        return false;
    };
    for (const std::string kind : {"linked-list", "stack", "heap", "two-stacks", "binary-tree"}) {
        window->setPage(kind);
        const std::string first = window->page().operations()[0].id;
        run(first, "1,2,3");
        run(first, many);
        lookAt("299");
        const double scale = canvas.scale();
        run(first, "7");
        window->undo();
        EXPECT_TRUE(visible()) << kind;
        window->undo(); // only the first elements are left
        EXPECT_TRUE(visible()) << kind;
        window->redo();
        lookAt("299");
        EXPECT_DOUBLE_EQ(canvas.scale(), scale) << kind;
        window->clearPage();
        expectAgreement(kind + " cleared");
        window->undo();
        lookAt("299");
        window->resize(window->width() - 400, window->height() - 150);
        QCoreApplication::processEvents();
        EXPECT_TRUE(visible()) << kind << " in a smaller window";
        window->resize(window->width() + 400, window->height() + 150);
        QCoreApplication::processEvents();
    }
}

TEST_F(Window, ShowsATreeWithManyNodes) {
    std::string chain = "0";
    for (int i = 1; i < 10000; ++i) chain += ",null," + std::to_string(i);
    window->setPage("binary-tree");
    run("show", chain);
    EXPECT_EQ(window->page().count(), 10000u);
    expectAgreement("chain");
    EXPECT_FALSE(window->grab().isNull());
    run("mirror");
    run("diameter");
    EXPECT_TRUE(window->lastMessage().startsWith("The diameter is 9999 edges"));
    run("flatten");
    window->clearPage();
    EXPECT_EQ(window->page().count(), 0u);
}

TEST_F(Window, LargeTreesDoNotFadeAway) {
    std::string many = "0";
    for (int i = 1; i < 10000; ++i) many += "," + std::to_string(i * 7919 % 10000);
    for (const std::string kind : {"heap", "search-tree"}) {
        window->setPage(kind);
        run("insert", many);
        ASSERT_EQ(window->page().count(), 10000u);
        const QImage image = window->canvas().grab().toImage();
        const QColor background = colourOf(window->theme().canvas);
        int seen = 0;
        for (int y = 10; y < image.height() - 10; ++y)
            for (int x = 10; x < image.width() - 10; ++x)
                seen += std::abs(image.pixelColor(x, y).lightness() - background.lightness()) > 60 ? 1 : 0;
        EXPECT_GT(seen, image.width() / 2) << kind;
    }
}

// -- Files -------------------------------------------------------------------------------

TEST_F(Window, SavesAndOpensEveryPage) {
    QTemporaryDir directory;
    for (const std::string& kind : allKinds()) {
        window->setPage(kind);
        window->fillWithRandom();
        const std::string content = window->page().save();
        const QString path = directory.filePath(toQt(kind) + ".txt");
        EXPECT_TRUE(window->saveFile(path));
        EXPECT_EQ(contentOf(path).toStdString(), content);
        EXPECT_EQ(MainWindow::kindForFile(path), kind);
        window->clearPage();
        EXPECT_TRUE(window->openFile(path)) << window->lastMessage().toStdString();
        EXPECT_EQ(window->page().save(), content);
        expectAgreement(kind);
    }
}

TEST_F(Window, OffersThePageThatFitsToAFile) {
    QTemporaryDir directory;
    const QString path = directory.filePath("queue.txt");
    window->setPage("ring-queue");
    window->fillWithExample();
    const std::string content = window->page().save();
    ASSERT_TRUE(window->saveFile(path));
    window->setPage("stack");
    run("push", "1 2");
    EXPECT_FALSE(window->openFile(path));
    EXPECT_EQ(window->page().asText(), "1,2");
    QPushButton* offer = find<QPushButton>("offer");
    ASSERT_TRUE(offer->isVisible());
    click(offer);
    EXPECT_EQ(window->page().kind(), "ring-queue");
    EXPECT_EQ(window->page().save(), content);
}

TEST_F(Window, KeepsTheContentIfAFileCannotBeUsed) {
    QTemporaryDir directory;
    writeFile(directory.filePath("bad.txt"), "# list\nDATA:\n1,x\n");
    writeFile(directory.filePath("bytes.txt"), QByteArray("\x00\xFF\xFE\x01", 4));
    writeFile(directory.filePath("large.txt"), QByteArray(17 * 1024 * 1024, '1'));
    window->setPage("linked-list");
    run("add-back", "1 2 3");
    for (const QString& path : {directory.filePath("bad.txt"), directory.filePath("bytes.txt"), directory.filePath("large.txt"),
                                directory.filePath("missing.txt"), directory.path()}) {
        EXPECT_FALSE(window->openFile(path)) << path.toStdString();
        EXPECT_FALSE(window->lastMessage().isEmpty());
        EXPECT_EQ(window->page().asText(), "1,2,3");
        expectAgreement(path.toStdString());
    }
    EXPECT_FALSE(window->saveFile(directory.filePath("missing/file.txt")));
    EXPECT_FALSE(window->exportPicture(directory.filePath("missing/file.png")));
    EXPECT_FALSE(window->saveFile(directory.path()));
}

#if defined(Q_OS_UNIX)
TEST_F(Window, AFullDiskDoesNotDestroyTheOldFile) {
    QTemporaryDir directory;
    const QString path = directory.filePath("list.txt");
    window->setPage("linked-list");
    run("add-back", "1 2 3");
    ASSERT_TRUE(window->saveFile(path));
    const QByteArray old = contentOf(path);
    std::string many = "0";
    for (int i = 1; i < 5000; ++i) many += "," + std::to_string(i);
    run("add-back", many);
    // Writing more than this fails, as on a full disk.
    rlimit before{};
    ASSERT_EQ(getrlimit(RLIMIT_FSIZE, &before), 0);
    rlimit small = before;
    small.rlim_cur = 1000;
    const auto handler = std::signal(SIGXFSZ, SIG_IGN);
    ASSERT_EQ(setrlimit(RLIMIT_FSIZE, &small), 0);
    const bool saved = window->saveFile(path);
    const bool drawn = window->exportPicture(directory.filePath("list.svg"));
    setrlimit(RLIMIT_FSIZE, &before);
    std::signal(SIGXFSZ, handler);
    EXPECT_FALSE(saved);
    EXPECT_FALSE(drawn);
    EXPECT_TRUE(window->lastMessage().contains("cannot be written")) << window->lastMessage().toStdString();
    EXPECT_EQ(contentOf(path), old);
    EXPECT_EQ(QDir(directory.path()).entryList(QDir::Files), QStringList{"list.txt"});
}

TEST_F(Window, AFullDiskIsNoticedForSmallFilesToo) {
    // A few bytes stay in a buffer until the file is closed.
    QTemporaryDir directory;
    window->setPage("linked-list");
    run("add-back", "1 2 3");
    const QStringList names{"list.txt", "list.svg", "list.png"};
    const auto save = [&](const QString& name) {
        const QString path = directory.filePath(name);
        return name.endsWith(".txt") ? window->saveFile(path) : window->exportPicture(path);
    };
    std::map<QString, QByteArray> old;
    for (const QString& name : names) {
        ASSERT_TRUE(save(name));
        old[name] = contentOf(directory.filePath(name));
    }
    run("add-back", "4 5 6");
    rlimit before{};
    ASSERT_EQ(getrlimit(RLIMIT_FSIZE, &before), 0);
    const auto handler = std::signal(SIGXFSZ, SIG_IGN);
    std::map<QString, bool> saved;
    QStringList messages;
    for (const rlim_t limit : {0, 5}) {
        rlimit small = before;
        small.rlim_cur = limit;
        ASSERT_EQ(setrlimit(RLIMIT_FSIZE, &small), 0);
        for (const QString& name : names) {
            saved[name] = saved[name] || save(name);
            messages << window->lastMessage();
        }
        saved["window"] = saved["window"] || window->saveScreenshot(directory.filePath("window.png"));
        setrlimit(RLIMIT_FSIZE, &before);
    }
    std::signal(SIGXFSZ, handler);
    for (const auto& [name, good] : saved) EXPECT_FALSE(good) << name.toStdString();
    for (const QString& message : messages) EXPECT_TRUE(message.contains("cannot be written")) << message.toStdString();
    for (const QString& name : names) EXPECT_EQ(contentOf(directory.filePath(name)), old[name]) << name.toStdString();
    EXPECT_EQ(QDir(directory.path()).entryList(QDir::Files).size(), 3);
}
#endif

TEST_F(Window, SavesOnlyToFiles) {
    QTemporaryDir directory;
    window->setPage("linked-list");
    EXPECT_FALSE(window->saveFile(directory.path()));
    EXPECT_TRUE(window->lastMessage().endsWith("cannot be written: it is not a file")) << window->lastMessage().toStdString();
    EXPECT_FALSE(window->exportPicture(directory.path()));
}

TEST_F(Window, SavesPictures) {
    QTemporaryDir directory;
    for (const std::string& kind : allKinds()) {
        window->setPage(kind);
        window->fillWithExample();
        const QString png = directory.filePath("picture.png");
        const QString svg = directory.filePath("picture.svg");
        ASSERT_TRUE(window->exportPicture(png));
        const Rect box = window->canvas().picture().bounds();
        EXPECT_NEAR(QImage(png).width(), 2 * (box.right - box.left), 2) << kind;
        ASSERT_TRUE(window->exportPicture(svg));
        QXmlStreamReader reader(contentOf(svg));
        std::multiset<std::string> texts;
        while (!reader.atEnd())
            if (reader.readNext() == QXmlStreamReader::StartElement && reader.name() == QLatin1String("text"))
                texts.insert(fromQt(reader.readElementText()));
        EXPECT_FALSE(reader.hasError()) << reader.errorString().toStdString();
        for (const std::string& text : textsOf(window->canvas().picture()))
            EXPECT_TRUE(text.empty() || texts.count(text) > 0) << kind << ": " << text;
    }
}

// -- Settings, words and arguments -------------------------------------------------------

TEST(Settings, AreRememberedAndNotNeeded) {
    QTemporaryDir directory;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    {
        MainWindow window(true);
        EXPECT_EQ(window.theme().name, "blue");
        window.setTheme("dark");
        window.findChild<QSlider*>("speed")->setValue(7);
        window.close();
    }
    {
        MainWindow window(true);
        EXPECT_EQ(window.theme().name, "dark");
        EXPECT_EQ(window.canvas().palette().color(QPalette::Window), colourOf(findTheme("dark")->window));
        EXPECT_EQ(window.findChild<QSlider*>("speed")->value(), 7);
    }
    // A file in place of the directory: nothing can be read or written there.
    writeFile(directory.filePath("file"), "x");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.filePath("file/below"));
    MainWindow window(true);
    EXPECT_TRUE(window.setTheme("green"));
    window.fillWithExample();
    EXPECT_EQ(window.page().count(), 6u);
    window.close();
}

TEST(Words, AreFoldedInAllScripts) {
    EXPECT_EQ(foldWord(U"CAR"), U"car");
    EXPECT_EQ(foldWord(U"\x00C4\x00D6"), U"\x00E4\x00F6");
    EXPECT_EQ(foldWord(U"\x0394\x03A3"), U"\x03B4\x03C3"); // Greek
    EXPECT_EQ(foldWord(U"\x0416"), U"\x0436");             // Cyrillic
    EXPECT_EQ(foldWord(U"\x10400"), U"\x10428");           // Deseret, beyond 16 bits
    EXPECT_EQ(foldWord(U"e\x0301"), foldWord(U"\x00C9"));  // two ways to write the same letter
    EXPECT_NE(foldWord(U"stra\x00DF" U"e"), foldWord(U"strasse")); // two different words
    for (char32_t c = 1; c < 0x20000; ++c) {
        // No characters, and the byte order mark, which Qt drops; the trie refuses it before.
        if ((c >= 0xD800 && c < 0xE000) || c == 0xFEFF) continue;
        const std::u32string once = foldWord(std::u32string(1, c));
        ASSERT_EQ(foldWord(once), once) << std::hex << static_cast<unsigned>(c);
        ASSERT_FALSE(once.empty());
    }
}

TEST(Arguments, AreChecked) {
    const Options good = parseOptions({"--page", "heap", "--theme=dark", "--open", "a b.txt", "--screenshot", "x.png", "--size", "800x600", "--example"});
    EXPECT_EQ(good.error, "");
    EXPECT_EQ(good.page, "heap");
    EXPECT_EQ(good.theme, "dark");
    EXPECT_EQ(good.open, "a b.txt");
    EXPECT_EQ(good.screenshot, "x.png");
    EXPECT_EQ(good.width, 800);
    EXPECT_EQ(good.height, 600);
    EXPECT_TRUE(good.example);
    EXPECT_EQ(parseOptions({}).width, 0);
    EXPECT_TRUE(parseOptions({"-h"}).help);
    EXPECT_TRUE(parseOptions({"--version"}).version);
    const std::vector<std::vector<std::string>> wrong{
        {"--unknown"}, {"heap"},          {"-x"},         {"--page"},          {"--page", "poem"},   {"--theme", "pink"},    {"--theme="},
        {"--size", "1"}, {"--size", "10x10"}, {"--size=99999x99999"}, {"--size=800x"}, {"--size=axb"}, {"--open", ""}, {""}};
    for (const std::vector<std::string>& arguments : wrong) EXPECT_NE(parseOptions(arguments).error, "") << arguments[0];
    for (const std::string& kind : allKinds()) EXPECT_NE(usage().find(kind), std::string::npos);
}

int main(int argc, char** argv) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    ::testing::InitGoogleTest(&argc, argv);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
    QApplication application(argc, argv);
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    return RUN_ALL_TESTS();
}
