// algoview: a window that draws data structures and what happens to them.
#include <QApplication>
#include <QStyleFactory>
#include <iostream>

#include "window/main_window.hpp"
#include "window/options.hpp"
#include "window/style.hpp"

using namespace algo;

namespace {

constexpr int kWrongUse = 2;
constexpr int kFileError = 3;

int takeScreenshot(MainWindow& window, const QString& path) {
    if (window.saveScreenshot(path)) return 0;
    std::cerr << "algoview: " << fromQt(path) << " cannot be written\n";
    return kFileError;
}

} // namespace

int main(int argc, char** argv) {
    const Options options = parseOptions(std::vector<std::string>(argv + 1, argv + argc));
    if (!options.error.empty()) {
        std::cerr << "algoview: " << options.error << "\nTry: algoview --help\n";
        return kWrongUse;
    }
    if (options.help) std::cout << usage();
    else if (options.version) std::cout << "algoview " ALGO_VERSION "\n";
    if (options.help || options.version) {
        std::cout.flush();
        return std::cout ? 0 : kFileError;
    }

    const bool screenshot = !options.screenshot.empty();
    // A screenshot needs no display. The variable is not touched if somebody has set it.
    if (screenshot && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
    int one = 1; // all arguments are for this program, none for Qt
    QApplication application(one, argv);
    QApplication::setApplicationName("algoview");
    QApplication::setApplicationVersion(ALGO_VERSION);
    QApplication::setStyle(QStyleFactory::create("Fusion")); // follows the colours of the themes everywhere

    MainWindow window(!screenshot);
    if (!options.theme.empty()) window.setTheme(options.theme);
    const QString file = QString::fromLocal8Bit(options.open.c_str());
    if (!options.page.empty()) window.setPage(options.page);
    else if (!file.isEmpty()) window.setPage(MainWindow::kindForFile(file));
    if (options.example) window.fillWithExample();
    if (!file.isEmpty() && !window.openFile(file) && screenshot) {
        std::cerr << "algoview: " << fromQt(window.lastMessage()) << "\n";
        return kFileError;
    }
    if (options.width > 0) window.resize(options.width, options.height);
    if (screenshot) return takeScreenshot(window, QString::fromLocal8Bit(options.screenshot.c_str()));
    window.show();
    return QApplication::exec();
}
