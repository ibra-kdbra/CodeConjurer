// The window and the renderer of the graphics card. Needs a display; a virtual one with Mesa is enough.
#include <gtest/gtest.h>

#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFocusEvent>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTimer>
#include <cstdio>

#include "card.hpp"
#include "presets.hpp"
#include "render.hpp"
#include "window.hpp"

using namespace nimbus;

// For the leak checker of the sanitizers: the message bus of the system keeps a buffer until the end.
extern "C" const char* __lsan_default_suppressions() { return "leak:libdbus"; }

namespace {

void wait(int milliseconds) {
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < milliseconds) QApplication::processEvents(QEventLoop::AllEvents, 20);
}

void waitForPicture(Window& window) {
    QElapsedTimer clock;
    clock.start();
    while ((!window.supply().isReady() || window.view().pictures() < 2) && clock.elapsed() < 60000) wait(20);
    wait(300);
}

Settings quick() {
    Settings s;
    s.set(Id::ShapeSize, 48);
    s.set(Id::DetailSize, 24);
    s.set(Id::Steps, 32);
    s.set(Id::LightSteps, 3);
    return s;
}

double difference(const QImage& a, const QImage& b) {
    double sum = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y);
            const QRgb q = b.pixel(x, y);
            sum += std::abs(qRed(p) - qRed(q)) + std::abs(qGreen(p) - qGreen(q)) + std::abs(qBlue(p) - qBlue(q));
        }
    return sum / (3.0 * 255 * a.width() * a.height());
}

TEST(Card, AgreesWithTheProcessor) {
    std::string problem;
    const std::unique_ptr<Card> card = Card::open(problem);
    ASSERT_TRUE(card) << problem;
    Workshop workshop(4, 128);
    for (const Preset& p : builtInPresets()) {
        Settings s = p.settings;
        s.set(Id::ShapeSize, 64);
        s.set(Id::DetailSize, 32);
        s.set(Id::Steps, 64);
        const Scene scene = workshop.scene(s);
        const auto slow = renderRows(scene, 160, 90, 0, 90, 4);
        const auto fast = card->rows(scene, 160, 90, 0, 90);
        double sum = 0;
        for (std::size_t i = 0; i < slow.size(); ++i) {
            const Vec3 a = developed(scene, slow[i]);
            const Vec3 b = developed(scene, fast[i]);
            sum += std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z);
        }
        const double mean = sum / (3.0 * static_cast<double>(slow.size()));
        std::printf("%s: mean difference %.4f\n", p.name, mean);
        EXPECT_LT(mean, 0.03) << p.name;
    }
}

TEST(WindowTest, ShowsCloudsResizesAndTakesEveryControl) {
    Window window(quick(), 4, true);
    window.view().checkErrors(true);
    window.resize(800, 500);
    window.show();
    waitForPicture(window);
    window.view().playClouds(false);
    wait(1500);
    const QImage with = window.view().grabFramebuffer();
    window.state().change(Id::Coverage, 0);
    wait(1500);
    const QImage without = window.view().grabFramebuffer();
    EXPECT_GT(difference(with, without), 0.005) << "no clouds are visible";

    for (int i = 0; i < 10; ++i) {
        window.resize(640 + 37 * i, 480 + 23 * ((i * 3) % 7));
        wait(150);
    }
    window.showPanel(false);
    wait(200);
    window.showPanel(true);

    // Each change draws a picture: a small one, so that the software renderer is quick.
    window.resize(640, 480);
    window.view().setQuality(4);
    for (const Setting& s : allSettings()) {
        auto* const slider = window.panel().findChild<QSlider*>(QString("slider:") + s.key);
        ASSERT_TRUE(slider) << s.key;
        const double old = window.state().settings()[s.id];
        slider->setValue(slider->value() < slider->maximum() ? slider->value() + 1 : slider->value() - 1);
        EXPECT_NE(window.state().settings()[s.id], old) << s.key;
        auto* const field = window.panel().findChild<Field*>(QString("field:") + s.key);
        EXPECT_EQ(field->text().toStdString(), writeNumber(window.state().settings()[s.id])) << s.key;
        wait(5);
        window.state().change(s.id, old);
    }
    wait(500);
    EXPECT_EQ(window.view().problems(), "") << window.view().problems().toStdString();
}

TEST(WindowTest, FieldsTakeACommaAndKeysStopWithoutFocus) {
    Window window(quick(), 4, false);
    window.resize(800, 500);
    window.show();
    window.activateWindow();
    waitForPicture(window);

    auto* const field = window.panel().findChild<Field*>("field:cloud.density");
    field->setFocus();
    field->selectAll();
    for (const QChar c : QString("2,5")) {
        QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(c));
        QApplication::sendEvent(field, &press);
    }
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(field, &enter);
    EXPECT_EQ(window.state().settings()[Id::Density], 2.5);

    window.view().setFocus();
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, " ");
    QApplication::sendEvent(&window.view(), &press);
    EXPECT_TRUE(window.view().flight().isMoving());
    wait(100);
    field->setFocus();
    wait(50);
    EXPECT_FALSE(window.view().flight().isMoving());
    const double y = window.state().settings()[Id::CameraY];
    wait(300);
    EXPECT_EQ(window.state().settings()[Id::CameraY], y);

    const QString path = QString::fromStdString(testing::TempDir()) + "window.ppm";
    EXPECT_TRUE(window.savePicture(path, 64, 36));
    EXPECT_EQ(QImage(path).width(), 64);
}

TEST(WindowTest, ControlForACommandDoesNotMoveTheCamera) {
    Window window(quick(), 4, false);
    window.resize(400, 300);
    window.show();
    window.activateWindow();
    waitForPicture(window);
    window.view().setFocus();
    // Nothing can be undone here, and still Ctrl+Z is a command.
    const auto send = [&](QEvent::Type type, int key, Qt::KeyboardModifiers with = Qt::NoModifier) {
        QKeyEvent event(type, key, with);
        QApplication::sendEvent(&window.view(), &event);
    };
    const auto height = [&] { return window.state().settings()[Id::CameraY]; };
    Settings high = window.state().settings();
    high.set(Id::CameraY, 3);
    window.state().move(high);

    // Pressed for a command.
    send(QEvent::KeyPress, Qt::Key_Control);
    for (int i = 0; i < 1000 && height() == 3; ++i) wait(20);
    EXPECT_LT(height(), 3);
    send(QEvent::ShortcutOverride, Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(height(), 3);
    wait(200);
    EXPECT_EQ(height(), 3);
    send(QEvent::KeyRelease, Qt::Key_Control);

    // Held for flying: the way stays, also with a command at the end.
    send(QEvent::KeyPress, Qt::Key_Control);
    for (int i = 0; i < 1000 && height() > 3 - 1.3 * View::longestPress; ++i) wait(20);
    const double low = height();
    EXPECT_LT(low, 3 - View::longestPress);
    send(QEvent::ShortcutOverride, Qt::Key_Z, Qt::ControlModifier);
    EXPECT_LE(height(), low);
    send(QEvent::KeyRelease, Qt::Key_Control);

    // C flies down as well, but Ctrl+C does nothing.
    const double before = height();
    send(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier);
    EXPECT_FALSE(window.view().flight().isMoving());
    send(QEvent::KeyPress, Qt::Key_C);
    for (int i = 0; i < 1000 && height() == before; ++i) wait(20);
    send(QEvent::KeyRelease, Qt::Key_C);
    EXPECT_LT(height(), before);
    EXPECT_FALSE(window.view().flight().isMoving());

    // While a number is typed, Ctrl belongs to copying and pasting.
    auto* const field = window.panel().findChild<Field*>("field:cloud.density");
    field->setFocus();
    QKeyEvent control(QEvent::KeyPress, Qt::Key_Control, Qt::NoModifier);
    QApplication::sendEvent(field, &control);
    EXPECT_FALSE(window.view().flight().isMoving());
}

TEST(WindowTest, APictureInWorkIsGivenUpWhenTheProgramStops) {
    Window window(quick(), 4, false);
    window.show();
    waitForPicture(window);
    const QString path = QString::fromStdString(testing::TempDir()) + "stopped.ppm";
    std::remove(path.toUtf8());
    QTimer::singleShot(0, &window, &Window::stop);
    EXPECT_FALSE(window.savePicture(path, 1600, 1600));
    EXPECT_FALSE(QFile::exists(path));
}

// Run a second time with a display scaling of 150 %: terrain and clouds must still fit together and fill the picture.
TEST(Scaling, TheWindowShowsWhatIsSaved) {
    Window window(quick(), 4, false);
    window.resize(720, 500);
    window.show();
    window.view().setQuality(1);
    window.view().playClouds(false);
    waitForPicture(window);
    wait(2000);
    const QImage shown = window.view().grabFramebuffer().convertToFormat(QImage::Format_RGB32);
    EXPECT_NEAR(shown.width(), window.view().width() * window.view().devicePixelRatioF(), 2);
    const QString path = QString::fromStdString(testing::TempDir()) + "scaled.ppm";
    ASSERT_TRUE(window.savePicture(path, shown.width(), shown.height()));
    EXPECT_LT(difference(shown, QImage(path).convertToFormat(QImage::Format_RGB32)), 0.02);
}

}  // namespace

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    {
        const DisplayTest display;
        if (!display.isPassed()) {
            std::puts("NO DISPLAY: the tests of the window are left out");
            return 0;
        }
    }
    QSurfaceFormat::setDefaultFormat(wantedFormat());
    QApplication application(argc, argv);
    return RUN_ALL_TESTS();
}
