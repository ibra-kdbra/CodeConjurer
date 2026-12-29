#include "window.hpp"

#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenuBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <iostream>

#include "card.hpp"
#include "presets.hpp"
#include "render.hpp"

namespace nimbus {

Window::Window(const Settings& start, int threads, bool isFirstStart)
    : state_(start),
      // The news come from another thread; Qt brings them into this one.
      supply_(threads, [this] { QMetaObject::invokeMethod(this, [this] { newsFromSupply(); }, Qt::QueuedConnection); }),
      view_(new View(state_, supply_)),
      panel_(new Panel(state_)),
      noticeBar_(new QWidget),
      noticeText_(new QLabel),
      statusText_(new QLabel),
      lastGoodTerrain_(QString::fromStdString(start.terrainFile)) {
    setWindowTitle("Volumetric Clouds");
    setMinimumSize(640, 480);

    noticeBar_->setStyleSheet("background: #fff0b0; color: black");
    noticeText_->setWordWrap(true);
    noticeText_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* const close = new QPushButton("Close");
    close->setFocusPolicy(Qt::NoFocus);
    connect(close, &QPushButton::clicked, noticeBar_, &QWidget::hide);
    auto* const bar = new QHBoxLayout(noticeBar_);
    bar->addWidget(noticeText_, 1);
    bar->addWidget(close);
    noticeBar_->hide();

    auto* const splitter = new QSplitter;
    splitter->addWidget(view_);
    splitter->addWidget(panel_);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setCollapsible(0, false);
    splitter->setCollapsible(1, false);
    auto* const middle = new QWidget;
    auto* const column = new QVBoxLayout(middle);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(noticeBar_);
    column->addWidget(splitter, 1);
    setCentralWidget(middle);
    statusBar()->addWidget(statusText_, 1);

    makeMenus();
    makeTop();

    connect(view_, &View::status, statusText_, &QLabel::setText);
    connect(view_, &View::notice, this, &Window::notice);
    connect(view_, &View::failed, this, &Window::failed);
    connect(panel_, &Panel::refused, this, &Window::notice);
    connect(&state_, &State::changed, this, [this] {
        undo_->setEnabled(state_.canUndo());
        redo_->setEnabled(state_.canRedo());
        supply_.request(state_.settings());
    });
    // Whoever holds a key while something else gets the keyboard must not fly on for ever.
    connect(qApp, &QApplication::focusChanged, view_, &View::releaseKeys);
    supply_.request(start);
    view_->setFocus();
    if (isFirstStart) view_->showHint("Drag the picture to look around, fly with W A S D, Space and C. Tab hides the settings, F1 shows all keys.");
}

Window::~Window() { disconnect(qApp, nullptr, view_, nullptr); }

QAction* Window::act(QMenu* menu, const QString& text, const QList<QKeySequence>& keys, const std::function<void()>& work) {
    auto* const action = new QAction(text, this);
    action->setShortcuts(keys);
    connect(action, &QAction::triggered, this, [this, work] {
        view_->commandStarts();
        work();
    });
    menu->addAction(action);
    addAction(action);  // so that its keys also work while the menus are hidden
    return action;
}

void Window::makeMenus() {
    QMenu* const file = menuBar()->addMenu("&File");
    const QString presetFiles = "Presets (*.preset);;All files (*)";
    act(file, "&Open preset...", {QKeySequence::Open}, [=, this] {
        const QString path = QFileDialog::getOpenFileName(this, "Open preset", {}, presetFiles);
        if (!path.isEmpty()) openPreset(path);
    });
    act(file, "&Save preset...", {QKeySequence::Save}, [=, this] {
        QFileDialog dialog(this, "Save preset", {}, presetFiles);
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix("preset");
        if (dialog.exec() == QDialog::Accepted) savePreset(dialog.selectedFiles().value(0));
    });
    act(file, "Save &picture...", {QKeySequence("Ctrl+P")}, [this] { askForPicture(); });
    file->addSeparator();
    act(file, "Load &terrain...", {}, [this] {
        const QString path = QFileDialog::getOpenFileName(this, "Load a picture of heights", {}, "Grey pictures (*.pgm);;All files (*)");
        if (!path.isEmpty()) loadTerrain(path);
    });
    act(file, "&Hills from the seed", {}, [this] {
        Settings next = state_.settings();
        next.terrainFile.clear();
        state_.change(next);
    });
    file->addSeparator();
    act(file, "&Quit", {QKeySequence("Ctrl+Q")}, [this] { close(); });

    QMenu* const presets = menuBar()->addMenu("&Presets");
    for (const Preset& p : builtInPresets()) act(presets, p.title, {}, [this, name = QString(p.name)] { openPreset(name); });

    QMenu* const edit = menuBar()->addMenu("&Edit");
    undo_ = act(edit, "&Undo", {QKeySequence("Ctrl+Z")}, [this] { state_.undo(); });
    redo_ = act(edit, "&Redo", {QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z")}, [this] { state_.redo(); });
    undo_->setEnabled(false);
    redo_->setEnabled(false);

    QMenu* const show = menuBar()->addMenu("&View");
    showPanel_ = act(show, "&Settings, menus and state", {QKeySequence(Qt::Key_Tab)}, [this] { showPanel(showPanel_->isChecked()); });
    showPanel_->setCheckable(true);
    showPanel_->setChecked(true);
    act(show, "Camera back to the &start", {QKeySequence(Qt::Key_R)}, [this] {
        Settings next = state_.settings();
        for (const Id id : {Id::CameraX, Id::CameraY, Id::CameraZ, Id::CameraYaw, Id::CameraPitch, Id::CameraView}) next.set(id, settingOf(id).start);
        state_.change(next);
    });
    show->addSeparator();
    playClouds_ = act(show, "&Clouds move", {QKeySequence(Qt::Key_P)}, [this] { view_->playClouds(playClouds_->isChecked()); });
    playClouds_->setCheckable(true);
    playClouds_->setChecked(true);
    playSun_ = act(show, "Sun &travels", {QKeySequence(Qt::Key_T)}, [this] { view_->playSun(playSun_->isChecked()); });
    playSun_->setCheckable(true);
    show->addSeparator();
    auto* const pixels = new QActionGroup(this);
    for (const auto& [text, perPixel] : {std::pair{"Pixels of the clouds: &automatic", 0}, {"100 %", 1}, {"50 %", 2}, {"25 %", 4}}) {
        QAction* const action = act(show, text, {}, [this, n = perPixel] { view_->setQuality(n); });
        action->setCheckable(true);
        action->setChecked(perPixel == 0);
        pixels->addAction(action);
    }

    QMenu* const help = menuBar()->addMenu("&Help");
    act(help, "&Keys", {QKeySequence(Qt::Key_F1), QKeySequence("?")}, [this] { view_->showHelp(!view_->helpIsShown()); });
}

// The most important commands stand above the settings.
void Window::makeTop() {
    auto* const grid = new QGridLayout(panel_->top());
    grid->setContentsMargins(0, 0, 0, 6);
    auto* const presets = new QComboBox;
    presets->setObjectName("presets");
    presets->addItem("Choose a preset...");
    for (const Preset& p : builtInPresets()) presets->addItem(p.title, QString(p.name));
    connect(presets, &QComboBox::activated, this, [this, presets](int index) {
        if (index > 0) openPreset(presets->itemData(index).toString());
        // It is a menu, not a state: every later change would make the shown name wrong.
        presets->setCurrentIndex(0);
        view_->setFocus();
    });
    grid->addWidget(presets, 0, 0, 1, 2);
    int next = 2;
    for (QAction* const action : actions()) {
        const QString text = action->text();
        if (text != "&Save preset..." && text != "Save &picture..." && action != playClouds_ && action != playSun_) continue;
        auto* const button = new QToolButton;
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setFocusPolicy(Qt::NoFocus);
        grid->addWidget(button, next / 2, next % 2);
        ++next;
    }
}

void Window::newsFromSupply() {
    if (const auto problem = supply_.takeProblem()) {
        notice(QString::fromStdString(*problem));
        // The old ground stays, in the settings too.
        Settings next = state_.settings();
        next.terrainFile = lastGoodTerrain_.toStdString() == next.terrainFile ? "" : lastGoodTerrain_.toStdString();
        state_.move(next);
    } else if (supply_.isReady()) {
        lastGoodTerrain_ = QString::fromStdString(state_.settings().terrainFile);
    }
    view_->partsChanged();
}

void Window::notice(const QString& text) {
    std::cerr << "volumetric-clouds: " << text.toStdString() << std::endl;
    noticeText_->setText(text);
    noticeBar_->show();
}

bool Window::openPreset(const QString& nameOrFile) {
    std::vector<std::string> warnings;
    Settings next;
    try {
        next = loadPreset(nameOrFile.toStdString(), warnings);
    } catch (const std::runtime_error& error) {
        notice(error.what());
        return false;
    }
    noticeBar_->hide();
    if (!warnings.empty()) notice(QString::fromStdString(warnings.front()) + (warnings.size() > 1 ? QString(" (and %1 more)").arg(warnings.size() - 1) : QString()));
    state_.change(next);
    return true;
}

bool Window::savePreset(const QString& path) {
    try {
        replaceFile(path.toStdString(), writeSettings(state_.settings()));
    } catch (const std::runtime_error& error) {
        notice(error.what());
        return false;
    }
    statusText_->setText("Saved " + path);
    return true;
}

void Window::loadTerrain(const QString& path) {
    Settings next = state_.settings();
    try {
        next.terrainFile = terrainName(path.toStdString());
    } catch (const std::runtime_error& error) {
        notice(error.what());
        return;
    }
    state_.change(next);
}

void Window::askForPicture() {
    const double scale = view_->devicePixelRatioF();
    QDialog dialog(this);
    dialog.setWindowTitle("Save picture");
    auto* const form = new QFormLayout(&dialog);
    auto* const width = new QSpinBox;
    auto* const height = new QSpinBox;
    for (QSpinBox* const box : {width, height}) {
        box->setRange(1, longestSide);
        box->setSuffix(" pixels");
    }
    width->setValue(qRound(view_->width() * scale));
    height->setValue(qRound(view_->height() * scale));
    form->addRow("Width", width);
    form->addRow("Height", height);
    auto* const buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    QFileDialog files(this, "Save picture", {}, pngIsPossible() ? "Pictures (*.png *.ppm *.pfm)" : "Pictures (*.ppm *.pfm)");
    files.setAcceptMode(QFileDialog::AcceptSave);
    files.setDefaultSuffix(pngIsPossible() ? "png" : "ppm");
    if (files.exec() == QDialog::Accepted) savePicture(files.selectedFiles().value(0), width->value(), height->value());
}

// The same way as --render, so the picture is the same too.
bool Window::savePicture(const QString& path, int width, int height) {
    if (isSaving_) return false;
    isSaving_ = true;
    const Settings settings = state_.settings();
    QProgressDialog progress("Drawing the picture...", "Cancel", 0, height, this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(500);
    bool isWritten = false;
    try {
        // The textures of these settings may still be in work.
        while (!supply_.isReady() && !progress.wasCanceled() && !isStopping_) {
            progress.setValue(0);
            QApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        const Parts parts = supply_.parts();
        const Scene scene = Workshop::assemble(settings, parts.shape, parts.detail, parts.field);
        std::string problem;
        const std::unique_ptr<Card> card = Card::open(problem);
        if (!card) throw std::runtime_error(problem);
        isWritten = writePicture(
            path.toStdString(), scene, width, height, [&](int first, int last) { return card->rows(scene, width, height, first, last); },
            [&, done = 0]() mutable {
                progress.setValue(std::min(done, height - 1));
                done += std::max(1, height / 50);
                return !progress.wasCanceled() && !isStopping_;
            });
        if (isWritten) statusText_->setText("Saved " + path);
    } catch (const std::exception& error) {
        notice(error.what());
    }
    isSaving_ = false;
    return isWritten;
}

void Window::showPanel(bool isShown) {
    showPanel_->setChecked(isShown);
    panel_->setVisible(isShown);
    menuBar()->setVisible(isShown);
    statusBar()->setVisible(isShown);
    if (!isShown) view_->setFocus();
}

bool Window::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) view_->keyBefore(*static_cast<QKeyEvent*>(event));
    return QMainWindow::event(event);
}

// Keys that a slider does not want belong to the camera, but not those of a field for text: there Ctrl belongs to copying.
void Window::keyPressEvent(QKeyEvent* event) {
    if (qobject_cast<QLineEdit*>(focusWidget()) || !view_->key(event, true)) QMainWindow::keyPressEvent(event);
}
void Window::keyReleaseEvent(QKeyEvent* event) {
    if (!view_->key(event, false)) QMainWindow::keyReleaseEvent(event);
}

}  // namespace nimbus
