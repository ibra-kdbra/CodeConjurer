#include "window/main_window.hpp"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QTableWidget>
#include <QToolBar>
#include <QToolTip>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "window/style.hpp"

namespace algo {
namespace {

constexpr qint64 kLargestFile = 16 * 1024 * 1024;

QSettings settings() { return QSettings(QSettings::IniFormat, QSettings::UserScope, "algoview", "algoview"); }

// A tip with the keys of the action behind it.
QString withKeys(const QString& text, const QList<QKeySequence>& keys) {
    if (keys.isEmpty()) return text;
    return text + " (" + keys.first().toString(QKeySequence::NativeText) + ")";
}

QByteArray pngOf(const QImage& image) {
    QBuffer buffer;
    return buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG") ? buffer.data() : QByteArray();
}

// The file appears completely or not at all: the bytes go to a temporary one, which is exchanged at the end. The last
// bytes only leave the buffer in flush(), and commit() does not tell if the disk had no room for them.
bool writeWhole(const QString& path, const QByteArray& bytes, QString& error) {
    const QFileInfo old(path);
    if (old.exists() && !old.isFile()) {
        error = QObject::tr("it is not a file");
        return false;
    }
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush() && file.commit()) return true;
    error = file.errorString();
    return false;
}

} // namespace

bool ValueField::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if ((key->matches(QKeySequence::Undo) && !isUndoAvailable()) || (key->matches(QKeySequence::Redo) && !isRedoAvailable())) {
            event->ignore();
            return true;
        }
    }
    return QLineEdit::event(event);
}

MainWindow::MainWindow(bool useSettings)
    : pages_(makeAllPages(measureText, foldWord)), fieldTexts_(pages_.size()), theme_(&allThemes().front()),
      useSettings_(useSettings) {
    setWindowIcon(programIcon());
    setObjectName("mainWindow");
    buildActions();
    buildPanel();
    buildCenter();

    contentText_ = new QLabel;
    contentText_->setObjectName("contentText");
    operationText_ = new QLabel;
    operationText_->setObjectName("operationText");
    zoomText_ = new QLabel;
    zoomText_->setObjectName("zoomText");
    statusBar()->addWidget(contentText_, 1);
    statusBar()->addPermanentWidget(operationText_);
    statusBar()->addPermanentWidget(zoomText_);

    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &MainWindow::step);
    connect(canvas_, &Canvas::viewChanged, this,
            [this] { zoomText_->setText(tr("Zoom %1 %").arg(canvas_->scale() * 100, 0, 'f', canvas_->scale() < 0.1 ? 2 : 0)); });

    resize(1200, 800);
    std::string theme = theme_->name;
    if (useSettings_) {
        QSettings stored = settings();
        theme = fromQt(stored.value("theme").toString());
        speed_->setValue(stored.value("speed", speed_->value()).toInt());
        if (!restoreGeometry(stored.value("geometry").toByteArray()))
            resize(size().boundedTo(QGuiApplication::primaryScreen()->availableSize()));
    }
    if (!setTheme(theme)) setTheme(allThemes().front().name);
    showPage(0);
    updatePlayer();
}

MainWindow::~MainWindow() = default;

// -- Building ----------------------------------------------------------------------------

void MainWindow::buildActions() {
    const auto add = [this](QMenu* menu, const QString& title, const QString& tip, const QList<QKeySequence>& keys, auto run) {
        QAction* action = menu->addAction(title);
        action->setShortcuts(keys);
        action->setToolTip(withKeys(tip, keys));
        action->setStatusTip(tip);
        connect(action, &QAction::triggered, this, run);
        listedActions_ << action;
        return action;
    };
    const auto key = [](const char* text) { return QKeySequence(QString::fromLatin1(text)); };

    QMenu* file = menuBar()->addMenu(tr("&File"));
    QAction* open = add(file, tr("&Import ..."), tr("Open a file on this page"), {key("Ctrl+I"), key("Ctrl+O")}, [this] { chooseFileToOpen(); });
    QAction* save = add(file, tr("&Export ..."), tr("Save the content of this page as a file"), {key("Ctrl+E"), key("Ctrl+S")},
                        [this] { chooseFileToSave(false); });
    add(file, tr("Save &picture ..."), tr("Save the drawing as PNG or SVG"), {key("Ctrl+P")}, [this] { chooseFileToSave(true); });
    add(file, tr("Copy content as &text"), tr("Copy the content in the form that the field takes"), {key("Ctrl+Shift+C")}, [this] {
        QApplication::clipboard()->setText(toQt(page().asText()));
        say("The content was copied as text.", true);
    });
    file->addSeparator();
    add(file, tr("&Quit"), tr("Close the window"), {key("Ctrl+Q")}, [this] { close(); });

    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    undoAction_ = add(edit, tr("&Undo"), tr("Undo the last change of this page"), {key("Ctrl+Z")}, [this] { undo(); });
    redoAction_ = add(edit, tr("&Redo"), tr("Do the change again"), {key("Ctrl+Shift+Z"), key("Ctrl+Y")}, [this] { redo(); });
    QAction* clear = add(edit, tr("&Clear"), tr("Empty this page; this can be undone"), {key("Ctrl+C")}, [this] { clearPage(); });
    edit->addSeparator();
    QAction* example = add(edit, tr("E&xample"), tr("Fill this page with an example"), {key("Ctrl+M")}, [this] { fillWithExample(); });
    QAction* random = add(edit, tr("Ra&ndom"), tr("Fill this page with random content; the same seed gives the same content"),
                          {key("Ctrl+R")}, [this] { fillWithRandom(); });

    QMenu* view = menuBar()->addMenu(tr("&View"));
    add(view, tr("Zoom &in"), tr("Draw larger"), {key("Ctrl++"), key("Ctrl+=")}, [this] { canvas_->zoom(1.25); });
    add(view, tr("Zoom &out"), tr("Draw smaller"), {key("Ctrl+-")}, [this] { canvas_->zoom(0.8); });
    add(view, tr("&Fit"), tr("Show the whole drawing"), {key("Ctrl+0")}, [this] { canvas_->fit(); });
    view->addSeparator();
    add(view, tr("Next &page"), tr("Go to the next page"), {key("Ctrl+Tab")}, [this] { nextPage(1); });
    add(view, tr("Previous p&age"), tr("Go to the previous page"), {key("Ctrl+Shift+Tab"), key("Ctrl+Shift+Backtab")}, [this] { nextPage(-1); });
    add(view, tr("Next &theme"), tr("Change all colours"), {key("Ctrl+T")}, [this] { nextTheme(); });
    view->addSeparator();
    add(view, tr("Pa&use or go on"), tr("Stop at the current step of an animation, or go on"), {key("F5")}, [this] { pauseButton_->click(); });
    add(view, tr("&Single step"), tr("Show the next step of an animation"), {key("F6")}, [this] { stepButton_->click(); });
    add(view, tr("&End the animation"), tr("Show the result at once"), {key("F7")}, [this] { stopButton_->click(); });

    QMenu* help = menuBar()->addMenu(tr("&Help"));
    add(help, tr("&Keys"), tr("Show all keys"), {key("F1")}, [this] { showKeys(); });
    add(help, tr("&About"), tr("Show what this program is"), {key("Ctrl+A")}, [this] { showAbout(); });

    QToolBar* bar = addToolBar(tr("Tools"));
    bar->setObjectName("tools");
    bar->setMovable(false);
    bar->setContextMenuPolicy(Qt::PreventContextMenu);
    bar->addActions({open, save});
    bar->addSeparator();
    bar->addActions({undoAction_, redoAction_, clear});
    bar->addSeparator();
    bar->addActions({example, random});
    QLabel* seedTitle = new QLabel(tr(" Seed "));
    bar->addWidget(seedTitle);
    seedBox_ = new QSpinBox;
    seedBox_->setObjectName("seed");
    seedBox_->setAccessibleName(tr("Seed for random content"));
    seedBox_->setToolTip(tr("The start of the random numbers for the next \"Random\""));
    seedBox_->setRange(0, 999999999);
    seedBox_->setValue(1);
    seedBox_->setWrapping(true);
    bar->addWidget(seedBox_);
    bar->addSeparator();
    bar->addWidget(new QLabel(tr(" Theme ")));
    themeBox_ = new QComboBox;
    themeBox_->setObjectName("theme");
    themeBox_->setAccessibleName(tr("Theme"));
    themeBox_->setToolTip(tr("Colours of the window (Ctrl+T)"));
    for (const Theme& theme : allThemes()) themeBox_->addItem(toQt(theme.title));
    connect(themeBox_, QOverload<int>::of(&QComboBox::activated), this,
            [this](int index) { setTheme(allThemes()[static_cast<std::size_t>(index)].name); });
    bar->addWidget(themeBox_);
}

void MainWindow::buildPanel() {
    QWidget* panel = new QWidget;
    QVBoxLayout* layout = new QVBoxLayout(panel);

    QLabel* pageTitle = new QLabel(tr("&Page"));
    pageBox_ = new QComboBox;
    pageBox_->setObjectName("page");
    pageBox_->setAccessibleName(tr("Page"));
    pageBox_->setToolTip(tr("The structure that is shown (Ctrl+Tab)"));
    for (const auto& page : pages_) pageBox_->addItem(toQt(page->title()));
    pageBox_->setMaxVisibleItems(20);
    pageTitle->setBuddy(pageBox_);
    connect(pageBox_, QOverload<int>::of(&QComboBox::activated), this, [this](int index) { showPage(static_cast<std::size_t>(index)); });
    layout->addWidget(pageTitle);
    layout->addWidget(pageBox_);
    layout->addSpacing(8);

    fieldTitle_ = new QLabel;
    field_ = new ValueField;
    field_->setObjectName("value");
    field_->setMaxLength(4000000);
    field_->setClearButtonEnabled(true);
    fieldTitle_->setBuddy(field_);
    connect(field_, &QLineEdit::returnPressed, this, [this] { runOperation(page().operations().front()); });
    layout->addWidget(fieldTitle_);
    layout->addWidget(field_);

    operations_ = new QWidget;
    operationsLayout_ = new QVBoxLayout(operations_);
    operationsLayout_->setContentsMargins(0, 0, 0, 0);
    operationsLayout_->setSpacing(4);
    layout->addWidget(operations_);

    choicePart_ = new QWidget;
    QHBoxLayout* choiceLayout = new QHBoxLayout(choicePart_);
    choiceLayout->setContentsMargins(0, 8, 0, 0);
    choiceTitle_ = new QLabel;
    choiceBox_ = new QComboBox;
    choiceBox_->setObjectName("choice");
    choiceTitle_->setBuddy(choiceBox_);
    choiceLayout->addWidget(choiceTitle_);
    choiceLayout->addWidget(choiceBox_, 1);
    connect(choiceBox_, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        stopPlaying();
        present(page().choose(static_cast<std::size_t>(index)));
    });
    layout->addWidget(choicePart_);

    notesPart_ = new QWidget;
    QVBoxLayout* notesLayout = new QVBoxLayout(notesPart_);
    notesLayout->setContentsMargins(0, 8, 0, 0);
    notesTitle_ = new QLabel;
    notes_ = new QPlainTextEdit;
    notes_->setObjectName("notes");
    notes_->setTabChangesFocus(true);
    notes_->setMinimumHeight(110);
    notesTitle_->setBuddy(notes_);
    QPushButton* apply = new QPushButton(tr("Use this list"));
    apply->setObjectName("useNotes");
    apply->setToolTip(tr("Replace the list by the text above"));
    connect(apply, &QPushButton::clicked, this, [this] {
        stopPlaying();
        present(page().setNotes(fromQt(notes_->toPlainText())));
    });
    notesLayout->addWidget(notesTitle_);
    notesLayout->addWidget(notes_);
    notesLayout->addWidget(apply);
    layout->addWidget(notesPart_);

    hint_ = new QLabel;
    hint_->setWordWrap(true);
    layout->addSpacing(8);
    layout->addWidget(hint_);
    layout->addStretch(1);

    QScrollArea* scroll = new QScrollArea;
    scroll->setObjectName("panel");
    scroll->setWidget(panel);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->setFixedWidth(250);

    QWidget* center = new QWidget;
    QHBoxLayout* centerLayout = new QHBoxLayout(center);
    centerLayout->setContentsMargins(4, 4, 8, 4);
    centerLayout->addWidget(scroll);
    setCentralWidget(center);
}

void MainWindow::buildCenter() {
    QVBoxLayout* layout = new QVBoxLayout;
    static_cast<QHBoxLayout*>(centralWidget()->layout())->addLayout(layout, 1);

    canvas_ = new Canvas;
    canvas_->setObjectName("canvas");
    canvas_->setAccessibleName(tr("Drawing"));
    layout->addWidget(canvas_, 1);
    connect(canvas_, &Canvas::nodeClicked, this, &MainWindow::nodeClicked);
    connect(canvas_, &Canvas::nodeTurned, this, [this](int id, int direction, bool& used) {
        if (!page().takesKeys()) return;
        stopPlaying();
        const std::optional<Outcome> outcome = page().turn(id, direction);
        used = outcome.has_value();
        if (outcome) present(*outcome);
    });
    connect(canvas_, &Canvas::keyPressed, this, [this](Key key) {
        stopPlaying();
        if (const std::optional<Outcome> outcome = page().key(key)) present(*outcome);
    });
    connect(canvas_, &Canvas::digitPressed, this, [this](int digit) {
        stopPlaying();
        if (const std::optional<Outcome> outcome = page().digit(digit)) present(*outcome);
    });

    QHBoxLayout* messages = new QHBoxLayout;
    caption_ = new QLabel;
    caption_->setObjectName("caption");
    caption_->setTextFormat(Qt::PlainText);
    caption_->setWordWrap(true);
    caption_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    caption_->setFixedHeight(QFontMetrics(font()).lineSpacing() * 2 + 4);
    offerButton_ = new QPushButton;
    offerButton_->setObjectName("offer");
    offerButton_->hide();
    messages->addWidget(caption_, 1);
    messages->addWidget(offerButton_);
    layout->addLayout(messages);

    QHBoxLayout* player = new QHBoxLayout;
    const auto button = [&](const char* name, const QString& title, const QString& tip) {
        QPushButton* added = new QPushButton(title);
        added->setObjectName(name);
        added->setToolTip(tip);
        player->addWidget(added);
        return added;
    };
    pauseButton_ = button("pause", tr("Pause"), tr("Stop at each step; animations wait for \"Step\" then (F5)"));
    pauseButton_->setCheckable(true);
    connect(pauseButton_, &QPushButton::toggled, this, [this](bool paused) {
        if (playing_ && !paused) timer_.start(interval());
        if (paused) timer_.stop();
        updatePlayer();
    });
    stepButton_ = button("step", tr("Step"), tr("Show the next step (F6)"));
    connect(stepButton_, &QPushButton::clicked, this, [this] {
        if (!playing_) return;
        pauseButton_->setChecked(true);
        step();
    });
    stopButton_ = button("stop", tr("End"), tr("End the animation and show the result (F7)"));
    connect(stopButton_, &QPushButton::clicked, this, &MainWindow::stopPlaying);
    QLabel* speedTitle = new QLabel(tr("Spee&d"));
    speed_ = new QSlider(Qt::Horizontal);
    speed_->setObjectName("speed");
    speed_->setAccessibleName(tr("Speed of the animations"));
    speed_->setToolTip(tr("Speed of the animations; 0 shows the result at once"));
    speed_->setRange(0, 10);
    speed_->setValue(4);
    speed_->setPageStep(1);
    speed_->setTickPosition(QSlider::TicksBelow);
    speed_->setMinimumWidth(80);
    speed_->setMaximumWidth(220);
    speedTitle->setBuddy(speed_);
    speedText_ = new QLabel;
    speedText_->setMinimumWidth(QFontMetrics(font()).horizontalAdvance(tr("at once")) + 8);
    connect(speed_, &QSlider::valueChanged, this, [this](int value) {
        speedText_->setText(value == 0 ? tr("at once") : QString::number(value));
        if (value == 0) stopPlaying();
        else if (timer_.isActive()) timer_.start(interval());
    });
    speedText_->setText(QString::number(speed_->value()));
    player->addSpacing(12);
    player->addWidget(speedTitle);
    player->addWidget(speed_, 1);
    player->addWidget(speedText_);
    player->addStretch(1);
    layout->addLayout(player);

    log_ = new QPlainTextEdit;
    log_->setObjectName("log");
    log_->setAccessibleName(tr("Messages"));
    log_->setReadOnly(true);
    log_->setTabChangesFocus(true);
    log_->setMaximumBlockCount(2000);
    log_->setFixedHeight(QFontMetrics(font()).lineSpacing() * 6 + 10);
    layout->addWidget(log_);
}

// -- Pages and themes --------------------------------------------------------------------

bool MainWindow::setPage(const std::string& kind) {
    for (std::size_t i = 0; i < pages_.size(); ++i)
        if (pages_[i]->kind() == kind) {
            showPage(i);
            return true;
        }
    return false;
}

void MainWindow::nextPage(int step) {
    const int size = static_cast<int>(pages_.size());
    showPage(static_cast<std::size_t>((static_cast<int>(current_) + step + size) % size));
}

void MainWindow::showPage(std::size_t index) {
    stopPlaying();
    fieldTexts_[current_] = field_->text();
    current_ = index;
    selection_.clear();
    resultMarks_.clear();
    offerButton_->hide();
    setCaption(QString(), false);

    const Page& shown = page();
    pageBox_->setCurrentIndex(static_cast<int>(index));
    setWindowTitle(toQt(shown.title()) + " - algoview");
    fieldTitle_->setText("&" + toQt(shown.fieldTitle()));
    field_->setAccessibleName(toQt(shown.fieldTitle()));
    field_->setPlaceholderText(toQt(shown.fieldHint()));
    field_->setToolTip(toQt(shown.fieldHint()) + tr(" (Enter: %1)").arg(toQt(shown.operations().front().title)));
    field_->setText(fieldTexts_[index]);

    qDeleteAll(operations_->findChildren<QPushButton*>(QString(), Qt::FindDirectChildrenOnly));
    QWidget* before = field_;
    for (const Operation& operation : shown.operations()) {
        QPushButton* button = new QPushButton(toQt(operation.title));
        button->setObjectName("operation:" + toQt(operation.id));
        button->setToolTip(toQt(operation.tip));
        button->setAccessibleDescription(toQt(operation.tip));
        connect(button, &QPushButton::clicked, this, [this, operation] { runOperation(operation); });
        operationsLayout_->addWidget(button);
        button->show(); // the layout would do this later, and until then no key would reach it
        setTabOrder(before, button);
        before = button;
    }
    if (const std::optional<Choice> choice = shown.choice()) {
        choiceTitle_->setText(toQt(choice->title));
        choiceBox_->setAccessibleName(toQt(choice->title));
        choiceBox_->clear();
        for (const std::string& value : choice->values) choiceBox_->addItem(toQt(value));
    }
    choicePart_->setVisible(shown.choice().has_value());
    notesPart_->setVisible(!shown.notesTitle().empty());
    notesTitle_->setText(toQt(shown.notesTitle()));
    notes_->setAccessibleName(toQt(shown.notesTitle()));
    notes_->setPlainText(toQt(shown.notes()));
    shownNotes_ = shown.notes();
    hint_->setText(shown.selectsNodes() ? tr("Click on two nodes to choose them for the ancestor and the distance, or on one for "
                                             "the shared values. Without a choice you are asked.")
                   : shown.takesKeys()  ? tr("In the drawing: click on + and -, turn the mouse wheel over a digit, or choose a wheel with "
                                             "the left and right arrow and turn it with up and down. Digits set the start and the target.")
                                        : QString());
    canvas_->setKeysForPage(shown.takesKeys());
    canvas_->fit();
    refresh();
    showContent(0);
}

bool MainWindow::setTheme(const std::string& name) {
    const Theme* theme = findTheme(name);
    if (theme == nullptr) return false;
    theme_ = theme;
    const QPalette palette = paletteOf(*theme);
    QApplication::setPalette(palette);
    QToolTip::setPalette(palette);
    // Menus and dialogs are windows of their own and would keep the old colours.
    setPalette(palette);
    for (QWidget* widget : findChildren<QWidget*>())
        if (widget->isWindow()) widget->setPalette(palette);
    canvas_->setTheme(*theme);
    themeBox_->setCurrentIndex(static_cast<int>(theme - allThemes().data()));
    setCaption(caption_->text(), captionRefused_);
    if (useSettings_) settings().setValue("theme", toQt(name));
    return true;
}

void MainWindow::nextTheme() {
    const std::size_t next = (static_cast<std::size_t>(theme_ - allThemes().data()) + 1) % allThemes().size();
    setTheme(allThemes()[next].name);
}

void MainWindow::refresh() {
    const Page& shown = page();
    contentText_->setText(toQt(shown.title() + ": " + shown.countText()));
    operationText_->setText(toQt(plural(shown.operationCount(), "operation")));
    undoAction_->setEnabled(shown.canUndo());
    redoAction_->setEnabled(shown.canRedo());
    if (const std::optional<Choice> choice = shown.choice()) choiceBox_->setCurrentIndex(static_cast<int>(choice->current));
    // An unfinished text of the user stays as long as the list itself did not change.
    if (shown.notes() != shownNotes_) {
        shownNotes_ = shown.notes();
        notes_->setPlainText(toQt(shownNotes_));
    }
    canvas_->setAccessibleDescription(toQt(shown.title() + ", " + shown.countText() + ": " + shown.asText().substr(0, 500)));
}

// -- Operations --------------------------------------------------------------------------

void MainWindow::runOperation(const Operation& operation) {
    if (operation.questions.empty() || (operation.asksForNodes && selection_.size() == operation.questions.size())) {
        stopPlaying();
        std::vector<Argument> arguments;
        if (operation.usesField) arguments.push_back({fromQt(field_->text()), std::nullopt});
        if (!operation.questions.empty())
            for (const int id : selection_) arguments.push_back({"", id});
        const Outcome outcome = page().run(operation.id, arguments);
        if (operation.usesField && outcome.done && !outcome.keepInput) field_->setText(QString());
        if (operation.usesField && !outcome.done) field_->selectAll();
        present(outcome);
        return;
    }
    askAndRun(operation);
}

void MainWindow::askAndRun(const Operation& operation) {
    if (findChild<QDialog*>("questions") != nullptr) return;
    QDialog* dialog = new QDialog(this);
    dialog->setObjectName("questions");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(toQt(operation.title));
    QVBoxLayout* layout = new QVBoxLayout(dialog);
    QLabel* tip = new QLabel(toQt(operation.tip));
    tip->setWordWrap(true);
    layout->addWidget(tip);
    QFormLayout* form = new QFormLayout;
    std::vector<QLineEdit*> fields;
    for (const std::string& question : operation.questions) {
        QLineEdit* field = new QLineEdit;
        field->setMaxLength(4000000);
        field->setMinimumWidth(260);
        field->setAccessibleName(toQt(question));
        form->addRow(toQt(question), field);
        fields.push_back(field);
    }
    // One node was chosen, but two are needed.
    if (operation.asksForNodes && !selection_.empty() && operation.questions.size() == 2)
        for (const PictureNode& node : canvas_->picture().nodes)
            if (node.id == selection_[0]) {
                fields[0]->setText(toQt(node.text));
                fields[1]->setFocus();
            }
    layout->addLayout(form);
    QLabel* problem = new QLabel;
    problem->setObjectName("problem");
    problem->setTextFormat(Qt::PlainText);
    problem->setWordWrap(true);
    QPalette warning = problem->palette();
    warning.setColor(QPalette::WindowText, colourOf(theme_->warning));
    problem->setPalette(warning);
    layout->addWidget(problem);
    QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [this, dialog, operation, fields, problem] {
        stopPlaying();
        std::vector<Argument> arguments;
        if (operation.usesField) arguments.push_back({fromQt(field_->text()), std::nullopt});
        for (const QLineEdit* field : fields) arguments.push_back({fromQt(field->text()), std::nullopt});
        const Outcome outcome = page().run(operation.id, arguments);
        if (!outcome.done) {
            // The entries stay, so that a slip can be corrected.
            problem->setText(toQt(outcome.message));
            return;
        }
        dialog->accept();
        if (operation.usesField && !outcome.keepInput) field_->setText(QString());
        present(outcome);
    });
    dialog->open();
}

void MainWindow::present(const Outcome& outcome) {
    offerButton_->hide();
    if (!outcome.message.empty()) say(outcome.message, outcome.done);
    if (outcome.offer) offer(*outcome.offer);
    // The nodes that were chosen may be gone.
    const Picture now = page().picture();
    selection_.erase(std::remove_if(selection_.begin(), selection_.end(),
                                    [&](int id) {
                                        return std::none_of(now.nodes.begin(), now.nodes.end(),
                                                            [&](const PictureNode& node) { return node.id == id; });
                                    }),
                     selection_.end());
    resultMarks_ = outcome.marks;
    refresh();
    if (outcome.animation.size > 0 && speed_->value() > 0) play(outcome.animation);
    else showContent(std::min(300, interval()));
}

void MainWindow::offer(const Offer& offer) {
    offerButton_->setText(toQt(offer.title));
    offerButton_->disconnect();
    connect(offerButton_, &QPushButton::clicked, this, [this, offer] {
        offerButton_->hide();
        stopPlaying();
        if (offer.page.empty()) {
            present(page().run(offer.operation, offer.arguments));
            return;
        }
        setPage(offer.page);
        present(page().load(pendingFile_, pendingMarkdown_));
        pendingFile_.clear();
    });
    offerButton_->show();
}

void MainWindow::say(const std::string& message, bool good) {
    const QString text = toQt(message);
    const QString shown = good ? text : tr("Not done: %1.").arg(text);
    // The same refusal again and again would fill the list of messages.
    if (good || text != lastMessage_ || !captionRefused_) log_->appendPlainText(shown);
    lastMessage_ = text;
    result_ = shown;
    refused_ = !good;
    setCaption(shown, refused_);
}

void MainWindow::setCaption(const QString& text, bool refused) {
    captionRefused_ = refused;
    // The colour repeats what the words say.
    QPalette palette = QApplication::palette();
    if (refused) palette.setColor(QPalette::WindowText, colourOf(theme_->warning));
    caption_->setPalette(palette);
    QFont font = QApplication::font();
    font.setBold(refused);
    caption_->setFont(font);
    caption_->setText(text);
    caption_->setToolTip(text.size() > 150 ? asRichText(text.left(2000)) : QString());
}

void MainWindow::nodeClicked(int id) {
    if (page().selectsNodes()) {
        stopPlaying();
        resultMarks_.clear();
        const auto known = std::find(selection_.begin(), selection_.end(), id);
        if (known != selection_.end()) selection_.erase(known);
        else selection_.push_back(id);
        if (selection_.size() > 2) selection_.erase(selection_.begin());
        showContent(0);
        return;
    }
    if (!page().takesKeys()) return;
    stopPlaying();
    if (const std::optional<Outcome> outcome = page().press(id)) present(*outcome);
}

void MainWindow::fillWithExample() {
    stopPlaying();
    canvas_->fit();
    present(page().example());
}

void MainWindow::fillWithRandom() {
    stopPlaying();
    canvas_->fit();
    const Outcome outcome = page().random(static_cast<std::uint64_t>(seedBox_->value()));
    seedBox_->stepUp();
    present(outcome);
}

void MainWindow::clearPage() {
    stopPlaying();
    present(page().clear());
}

void MainWindow::undo() {
    stopPlaying();
    present(page().undo());
}

void MainWindow::redo() {
    stopPlaying();
    present(page().redo());
}

// -- Player ------------------------------------------------------------------------------

int MainWindow::interval() const {
    // From 2 seconds for each step down to 20 milliseconds.
    return speed_->value() == 0 ? 0 : static_cast<int>(std::lround(2000 * std::pow(0.6, speed_->value() - 1)));
}

void MainWindow::play(Animation animation) {
    animation_ = std::move(animation);
    frame_ = 0;
    playing_ = true;
    showFrame();
    updatePlayer();
}

void MainWindow::showFrame() {
    const Frame frame = animation_.frame(frame_);
    canvas_->showPicture(frame.picture, frame.marks, std::min(300, interval() * 2 / 3));
    setCaption(toQt(frame.caption), false);
    if (!pauseButton_->isChecked()) timer_.start(interval());
}

void MainWindow::step() {
    if (!playing_) return;
    ++frame_;
    if (frame_ >= animation_.size) stopPlaying();
    else showFrame();
}

void MainWindow::stopPlaying() {
    if (!playing_) return;
    playing_ = false;
    timer_.stop();
    animation_ = {};
    setCaption(result_, refused_); // instead of the words for the last step
    showContent(std::min(300, interval()));
    updatePlayer();
}

void MainWindow::updatePlayer() {
    pauseButton_->setText(pauseButton_->isChecked() ? tr("Go on") : tr("Pause"));
    stepButton_->setEnabled(playing_);
    stopButton_->setEnabled(playing_);
}

std::vector<NodeMark> MainWindow::selectionMarks() const {
    std::vector<NodeMark> marks;
    for (std::size_t i = 0; i < selection_.size(); ++i)
        marks.push_back({selection_[i], i == 0 ? Mark::First : Mark::Second, i == 0 ? "A" : "B"});
    return marks;
}

void MainWindow::showContent(int duration) {
    canvas_->showPicture(std::make_shared<Picture>(page().picture()), resultMarks_.empty() ? selectionMarks() : resultMarks_, duration);
}

// -- Files -------------------------------------------------------------------------------

MainWindow::FileText MainWindow::readText(const QString& path) {
    FileText result;
    const QFileInfo info(path);
    result.markdown = info.suffix().compare("md", Qt::CaseInsensitive) == 0;
    QFile file(path);
    if (info.isDir()) {
        result.error = tr("this is a directory");
    } else if (!file.open(QIODevice::ReadOnly)) {
        result.error = file.errorString();
    } else {
        // One byte more than allowed is enough to see that a file is too large; the size that the
        // system tells is not true for devices.
        const QByteArray bytes = file.read(kLargestFile + 1);
        if (file.error() != QFileDevice::NoError) result.error = file.errorString();
        else if (bytes.size() > kLargestFile) result.error = tr("the file has more than 16 MB");
        else result.good = true;
        result.text = bytes.toStdString();
    }
    return result;
}

std::string MainWindow::kindForFile(const QString& path) {
    const FileText file = readText(path);
    if (!file.good) return "";
    if (file.markdown && kindOfFile(file.text).empty()) return "binary-tree";
    return guessKind(file.text);
}

bool MainWindow::openFile(const QString& path) {
    stopPlaying();
    const FileText file = readText(path);
    if (!file.good) {
        present(Outcome::refused(fromQt(tr("%1 cannot be read: %2").arg(path, file.error))));
        return false;
    }
    canvas_->fit();
    const Outcome outcome = page().load(file.text, file.markdown);
    if (outcome.offer) {
        pendingFile_ = file.text;
        pendingMarkdown_ = file.markdown;
    }
    present(outcome);
    return outcome.done;
}

bool MainWindow::saveFile(const QString& path) {
    QString error;
    const bool good = writeWhole(path, QByteArray::fromStdString(page().save()), error);
    if (good) say(fromQt(tr("Saved as %1.").arg(path)), true);
    else say(fromQt(tr("%1 cannot be written: %2").arg(path, error)), false);
    return good;
}

bool MainWindow::exportPicture(const QString& path) {
    stopPlaying();
    const Sketch sketch = makeSketch(canvas_->picture(), canvas_->marks(), *theme_);
    QByteArray bytes;
    QString error;
    if (path.endsWith(".svg", Qt::CaseInsensitive)) bytes = QByteArray::fromStdString(toSvg(sketch));
    else bytes = pngOf(imageOf(sketch));
    if (bytes.isEmpty()) error = tr("there is not enough memory for the picture");
    const bool good = !bytes.isEmpty() && writeWhole(path, bytes, error);
    if (good) say(fromQt(tr("The picture was saved as %1.").arg(path)), true);
    else say(fromQt(tr("%1 cannot be written: %2").arg(path, error)), false);
    return good;
}

bool MainWindow::saveScreenshot(const QString& path) {
    if (path.endsWith(".svg", Qt::CaseInsensitive)) return exportPicture(path);
    QString error;
    const QByteArray bytes = pngOf(grab().toImage());
    return !bytes.isEmpty() && writeWhole(path, bytes, error);
}

void MainWindow::chooseFileToOpen() {
    QFileDialog* dialog = new QFileDialog(this, tr("Import"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFileMode(QFileDialog::ExistingFile);
    dialog->setNameFilters({tr("Lists and trees (*.txt *.md)"), tr("All files (*)")});
    connect(dialog, &QFileDialog::fileSelected, this, [this](const QString& path) { openFile(path); });
    dialog->open();
}

void MainWindow::chooseFileToSave(bool picture) {
    QFileDialog* dialog = new QFileDialog(this, picture ? tr("Save picture") : tr("Export"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setAcceptMode(QFileDialog::AcceptSave);
    dialog->setNameFilters(picture ? QStringList{tr("PNG picture (*.png)"), tr("SVG drawing (*.svg)")}
                                   : QStringList{tr("Text (*.txt)"), tr("All files (*)")});
    dialog->setDefaultSuffix(picture ? "png" : "txt");
    if (picture)
        connect(dialog, &QFileDialog::filterSelected, dialog,
                [dialog](const QString& filter) { dialog->setDefaultSuffix(filter.contains("svg") ? "svg" : "png"); });
    dialog->selectFile(toQt(page().kind()) + (picture ? ".png" : ".txt"));
    connect(dialog, &QFileDialog::fileSelected, this, [this, picture](const QString& path) {
        if (picture) exportPicture(path);
        else saveFile(path);
    });
    dialog->open();
}

// -- Help --------------------------------------------------------------------------------

void MainWindow::showKeys() {
    if (findChild<QDialog*>("keys") != nullptr) return;
    QDialog* dialog = new QDialog(this);
    dialog->setObjectName("keys");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Keys"));
    std::vector<std::pair<QString, QString>> rows;
    for (const QAction* action : listedActions_) {
        QStringList keys;
        for (const QKeySequence& key : action->shortcuts()) keys << key.toString(QKeySequence::NativeText);
        if (keys.size() > 1 && keys[1].contains("Backtab")) keys.removeLast();
        rows.push_back({keys.join(tr(" or ")), action->statusTip()});
    }
    rows.push_back({tr("Enter"), tr("In the value field: run the first operation of the page")});
    rows.push_back({tr("Tab, Shift+Tab"), tr("Go to the next or previous control")});
    rows.push_back({tr("Arrow keys"), tr("In the drawing: move it; on the page \"Four wheels\": choose and turn a wheel")});
    rows.push_back({tr("0 to 9"), tr("In the drawing of the page \"Four wheels\": set a digit of the start or the target")});
    rows.push_back({tr("Ctrl+mouse wheel"), tr("In the drawing: zoom")});
    rows.push_back({tr("Ctrl+C, Ctrl+A, Ctrl+Z"), tr("In a text field: copy, select all and undo the typing, as everywhere")});
    QTableWidget* table = new QTableWidget(static_cast<int>(rows.size()), 2);
    table->setObjectName("keyTable");
    table->setAccessibleName(tr("Keys"));
    table->setHorizontalHeaderLabels({tr("Key"), tr("What it does")});
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    for (std::size_t row = 0; row < rows.size(); ++row) {
        table->setItem(static_cast<int>(row), 0, new QTableWidgetItem(rows[row].first));
        table->setItem(static_cast<int>(row), 1, new QTableWidgetItem(rows[row].second));
    }
    table->resizeColumnsToContents();
    table->horizontalHeader()->setStretchLastSection(true);
    QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    QVBoxLayout* layout = new QVBoxLayout(dialog);
    layout->addWidget(table);
    layout->addWidget(buttons);
    dialog->resize(720, 560);
    dialog->show();
}

void MainWindow::showAbout() {
    if (findChild<QMessageBox*>("about") != nullptr) return;
    QMessageBox* box = new QMessageBox(QMessageBox::NoIcon, tr("About algoview"),
                                       tr("algoview %1\n\nDraws data structures, operations on binary trees and a puzzle with four wheels, so "
                                          "that you can see what each step does.\n\nThe console program algo solves classic problems with the "
                                          "same methods.\n\nBuilt with Qt %2.")
                                           .arg(QApplication::applicationVersion(), qVersion()),
                                       QMessageBox::Close, this);
    box->setObjectName("about");
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setIconPixmap(programIcon().pixmap(64, 64));
    box->open();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    stopPlaying();
    if (useSettings_) {
        QSettings stored = settings();
        stored.setValue("speed", speed_->value());
        stored.setValue("geometry", saveGeometry());
    }
    event->accept();
}

} // namespace algo
