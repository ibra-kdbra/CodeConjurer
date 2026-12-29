#include "start.hpp"

#include <QApplication>
#include <QSocketNotifier>
#include <iostream>

#include "card.hpp"
#include "presets.hpp"
#include "window.hpp"

namespace nimbus {
namespace {

const char* const noDisplay = "there is no display, or it cannot be used";

// Qt wants a program object even without a window.
class OfflineCard : public PictureRenderer {
public:
    static std::unique_ptr<OfflineCard> open(std::string& problem) {
        const DisplayTest display;
        if (!display.isPassed()) {
            problem = noDisplay;
            return nullptr;
        }
        std::unique_ptr<OfflineCard> offline(new OfflineCard);
        offline->card_ = Card::open(problem);
        if (!offline->card_) return nullptr;
        return offline;
    }
    std::vector<Vec3> rows(const Scene& scene, int width, int height, int first, int last) override { return card_->rows(scene, width, height, first, last); }
    std::string name() const override { return card_->name(); }
    std::string description() { return card_->description(); }

private:
    OfflineCard() : application_(argc_, argv_) {}

    int argc_ = 1;
    char name_[18] = "volumetric-clouds";
    char* argv_[2] = {name_, nullptr};
    QGuiApplication application_;
    std::unique_ptr<Card> card_;
};

std::unique_ptr<PictureRenderer> openCard(std::string& problem) { return OfflineCard::open(problem); }

int info() {
    std::string problem;
    const std::unique_ptr<OfflineCard> card = OfflineCard::open(problem);
    if (!card) {
        std::cout << "The window cannot be used: " << problem << ".\n" << hintToProcessor() << "\n";
        return 1;
    }
    std::cout << card->description() << "This is enough for the window and for --renderer gpu.\n";
    return 0;
}

Settings lastSettings(const std::string& path, bool& isFirstStart) {
    std::vector<std::string> warnings;
    try {
        Settings settings = readSettingsFile(path, warnings);
        for (const std::string& w : warnings) std::cerr << "volumetric-clouds: " << w << "\n";
        return settings;
    } catch (const FileError& error) {
        isFirstStart = ::access(path.c_str(), F_OK) != 0;
        if (!isFirstStart) std::cerr << "volumetric-clouds: the last settings cannot be used: " << error.what() << "\n";
        return Settings();
    }
}

int window(const Options& options, int argc, char** argv) {
    std::string problem;
    const std::string lastPath = lastSettingsPath(problem);
    if (!problem.empty()) std::cerr << "volumetric-clouds: " << problem << "\n";
    bool isFirstStart = lastPath.empty();
    const Settings last = lastPath.empty() ? Settings() : lastSettings(lastPath, isFirstStart);
    std::vector<std::string> warnings;
    const Settings start = settingsFrom(options, last, warnings);
    for (const std::string& w : warnings) std::cerr << "volumetric-clouds: " << w << "\n";

    auto display = std::make_unique<DisplayTest>();
    if (!display->isPassed()) {
        std::cerr << "volumetric-clouds: " << noDisplay << "\n" << hintToProcessor() << "\n";
        return 1;
    }
    QSurfaceFormat::setDefaultFormat(wantedFormat());
    QApplication application(argc, argv);
    display.reset();
    QApplication::setApplicationName("volumetric-clouds");
    QApplication::setDesktopFileName("volumetric-clouds");
    if (!Card::open(problem)) {
        std::cerr << "volumetric-clouds: " << problem << "\n" << hintToProcessor() << "\n";
        return 1;
    }

    watchSignals();
    Window window(start, processorThreads(options), isFirstStart);
    QObject::connect(&window, &Window::failed, &window, [&](const QString& reason) {
        std::cerr << "volumetric-clouds: " << reason.toStdString() << "\n" << hintToProcessor() << "\n";
        QApplication::exit(1);
    }, Qt::QueuedConnection);
    std::unique_ptr<QSocketNotifier> stop;
    if (signalFile() >= 0) {
        stop = std::make_unique<QSocketNotifier>(signalFile(), QSocketNotifier::Read);
        QObject::connect(stop.get(), &QSocketNotifier::activated, &application, [&] {
            stop->setEnabled(false);
            window.stop();
            QApplication::exit(0);
        });
    }
    const auto [width, height] = options.size.value_or(std::pair{1280, 720});
    window.resize(width, height);
    window.show();
    const int status = QApplication::exec();
    if (status == 0 && !lastPath.empty()) {
        try {
            saveLastSettings(lastPath, window.state().settings());
        } catch (const FileError& error) {
            std::cerr << "volumetric-clouds: the settings were not kept: " << error.what() << "\n";
        }
    }
    return status;
}

}  // namespace

GraphicsCard graphicsCard() { return {openCard, info, window}; }

}  // namespace nimbus
