// The window: controls around the canvas, and the player for animations.
#pragma once

#include <QLineEdit>
#include <QMainWindow>
#include <QTimer>
#include <memory>
#include <vector>

#include "pages/page.hpp"
#include "pages/theme.hpp"
#include "window/canvas.hpp"

class QAction;
class QComboBox;
class QDialog;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QVBoxLayout;

namespace algo {

// A text field that leaves undo and redo to the window when it has nothing to undo itself.
class ValueField : public QLineEdit {
    Q_OBJECT
public:
    using QLineEdit::QLineEdit;

protected:
    bool event(QEvent* event) override;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    // Without settings the window neither reads nor writes any.
    explicit MainWindow(bool useSettings);
    ~MainWindow() override;

    bool setPage(const std::string& kind);
    bool setTheme(const std::string& name);
    // Opens a file on the current page. Both return false and show a message if it fails.
    bool openFile(const QString& path);
    bool saveFile(const QString& path);
    // PNG or SVG, depending on the end of the name.
    bool exportPicture(const QString& path);
    // The whole window as PNG, or only the drawing as SVG.
    bool saveScreenshot(const QString& path);
    // The kind of page that fits to a file; empty if it cannot be read.
    static std::string kindForFile(const QString& path);

    Page& page() { return *pages_[current_]; }
    Canvas& canvas() { return *canvas_; }
    const Theme& theme() const { return *theme_; }
    QString lastMessage() const { return lastMessage_; }
    bool isPlaying() const { return playing_; }

public slots:
    void fillWithExample();
    void fillWithRandom();
    void clearPage();
    void undo();
    void redo();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    struct FileText {
        bool good = false;
        std::string text;
        QString error;
        bool markdown = false;
    };
    static FileText readText(const QString& path);

    void buildActions();
    void buildPanel();
    void buildCenter();
    void showPage(std::size_t index);
    void nextPage(int step);
    void nextTheme();
    void refresh(); // everything that depends on the content of the page

    void runOperation(const Operation& operation);
    void askAndRun(const Operation& operation);
    void present(const Outcome& outcome);
    void offer(const Offer& offer);
    void say(const std::string& message, bool good); // a result, also for the list of messages
    void setCaption(const QString& text, bool refused); // the line above the drawing
    void chooseFileToOpen();
    void chooseFileToSave(bool picture);
    void showKeys();
    void showAbout();

    // -- Player
    void play(Animation animation);
    void showFrame();
    void step();
    void stopPlaying(); // shows the content of the page
    int interval() const;
    void showContent(int duration);
    std::vector<NodeMark> selectionMarks() const;
    void nodeClicked(int id);
    void updatePlayer();

    std::vector<std::unique_ptr<Page>> pages_;
    std::vector<QString> fieldTexts_; // of the pages that are not shown
    std::size_t current_ = 0;
    const Theme* theme_;
    bool useSettings_;
    QString lastMessage_;
    QString result_; // the last message as it is shown, while an animation uses the caption
    bool refused_ = false;
    bool captionRefused_ = false;

    std::vector<int> selection_; // nodes that were clicked on
    std::vector<NodeMark> resultMarks_;
    std::string pendingFile_; // waits for a click on the offer to switch the page
    bool pendingMarkdown_ = false;
    std::string shownNotes_;

    Animation animation_;
    std::size_t frame_ = 0;
    bool playing_ = false;
    QTimer timer_;

    Canvas* canvas_ = nullptr;
    QComboBox* pageBox_ = nullptr;
    QComboBox* themeBox_ = nullptr;
    QSpinBox* seedBox_ = nullptr;
    QLabel* fieldTitle_ = nullptr;
    ValueField* field_ = nullptr;
    QWidget* operations_ = nullptr;
    QVBoxLayout* operationsLayout_ = nullptr;
    QWidget* choicePart_ = nullptr;
    QLabel* choiceTitle_ = nullptr;
    QComboBox* choiceBox_ = nullptr;
    QWidget* notesPart_ = nullptr;
    QLabel* notesTitle_ = nullptr;
    QPlainTextEdit* notes_ = nullptr;
    QLabel* hint_ = nullptr;
    QLabel* caption_ = nullptr;
    QPushButton* offerButton_ = nullptr;
    QPushButton* pauseButton_ = nullptr;
    QPushButton* stepButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;
    QSlider* speed_ = nullptr;
    QLabel* speedText_ = nullptr;
    QPlainTextEdit* log_ = nullptr;
    QLabel* contentText_ = nullptr;
    QLabel* operationText_ = nullptr;
    QLabel* zoomText_ = nullptr;
    QAction* undoAction_ = nullptr;
    QAction* redoAction_ = nullptr;
    QList<QAction*> listedActions_; // in the list of keys
};

} // namespace algo
