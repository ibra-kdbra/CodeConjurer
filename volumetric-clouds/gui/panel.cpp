#include "panel.hpp"

#include <QEvent>
#include <QGridLayout>
#include <QKeyEvent>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>
#include <stdexcept>

namespace nimbus {

// --- Field ---

Field::Field(const Setting& setting, QWidget* parent) : QLineEdit(parent), setting_(setting) {
    setObjectName(QString("field:") + setting.key);
    setMaxLength(40);
    connect(this, &QLineEdit::textEdited, this, [this] { setStyleSheet(typed() ? "" : "color: #c02020"); });
    connect(this, &QLineEdit::editingFinished, this, &Field::finish);
}

std::optional<double> Field::typed() const {
    const auto value = readNumber(text().trimmed().replace(',', '.').toStdString());
    return value && setting_.allows(*value) ? value : std::nullopt;
}

void Field::show(double value) {
    value_ = value;
    if (hasFocus() && isModified()) return;
    setText(QString::fromStdString(writeNumber(value)));
    setCursorPosition(0);
    setStyleSheet("");
}

void Field::finish() {
    if (!isModified()) return;
    const std::optional<double> value = typed();
    if (!value) {
        try {
            readValue(setting_, text().toStdString());
        } catch (const std::invalid_argument& error) {
            emit refused(QString::fromStdString(error.what()));
        }
    }
    setModified(false);
    show(value.value_or(value_));
    if (value) emit entered(*value);
}

bool Field::event(QEvent* event) {
    // In a field Tab goes to the next one instead of hiding the panel.
    if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Tab) {
        event->accept();
        return true;
    }
    return QLineEdit::event(event);
}

// --- Scale ---

Scale::Scale(const Setting& setting) : setting_(setting) {
    const double range = setting.largest - setting.smallest;
    if (setting.whole && range <= 2000) {
        kind_ = Kind::Whole;
        steps_ = static_cast<int>(range);
    } else if (setting.smallest > 0 && setting.largest / setting.smallest >= 50) {
        kind_ = Kind::Powers;
    } else {
        kind_ = setting.smallest == 0 && range > 1000 ? Kind::Cubic : Kind::Even;
    }
}

int Scale::positionOf(double value) const {
    const double part = kind_ == Kind::Powers ? std::log(value / setting_.smallest) / std::log(setting_.largest / setting_.smallest)
                                              : (value - setting_.smallest) / (setting_.largest - setting_.smallest);
    return static_cast<int>(std::lround((kind_ == Kind::Cubic ? std::cbrt(part) : part) * steps_));
}

double Scale::valueAt(int position) const {
    if (position <= 0) return setting_.smallest;
    if (position >= steps_) return setting_.largest;
    const double part = static_cast<double>(position) / steps_;
    double value = 0;
    if (kind_ == Kind::Powers)
        value = setting_.smallest * std::pow(setting_.largest / setting_.smallest, part);
    else
        value = setting_.smallest + (setting_.largest - setting_.smallest) * (kind_ == Kind::Cubic ? part * part * part : part);
    if (kind_ == Kind::Whole) return std::round(value);
    // Only as many digits as the slider can tell apart.
    const double step = kind_ == Kind::Even ? (setting_.largest - setting_.smallest) / steps_ : std::abs(value) / 1000;
    const double digit = std::pow(10, std::floor(std::log10(step)));
    return setting_.fit(digit < 1 ? std::round(value / digit) / std::round(1 / digit) : std::round(value / digit) * digit);
}

// --- Panel ---

Panel::Panel(State& state, QWidget* parent) : QScrollArea(parent), state_(state), top_(new QWidget) {
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* const content = new QWidget;
    auto* const column = new QVBoxLayout(content);
    column->setSpacing(2);
    column->addWidget(top_);

    const char* group = nullptr;
    QGridLayout* grid = nullptr;
    for (const Setting& s : allSettings()) {
        if (group != s.group) {
            group = s.group;
            auto* const head = new QToolButton;
            auto* const body = new QWidget;
            const bool isOpen = QString(group) == "Clouds" || QString(group) == "Sun";
            head->setObjectName(QString("group:") + group);
            head->setText(group);
            head->setCheckable(true);
            head->setChecked(isOpen);
            head->setAutoRaise(true);
            head->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            head->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            head->setArrowType(isOpen ? Qt::DownArrow : Qt::RightArrow);
            body->setVisible(isOpen);
            connect(head, &QToolButton::toggled, body, [head, body](bool open) {
                head->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
                body->setVisible(open);
            });
            grid = new QGridLayout(body);
            grid->setContentsMargins(8, 0, 0, 6);
            grid->setVerticalSpacing(2);
            grid->setColumnStretch(1, 1);
            column->addWidget(head);
            column->addWidget(body);
        }
        const QString unit = *s.unit ? QString(" [%1]").arg(s.unit) : QString();
        const QString help = QString("<p>%1</p><p>%2 to %3, start value %4. A double click on the name gives it back.<br>%5</p>")
                                 .arg(QString(s.help).toHtmlEscaped(), QString::fromStdString(writeNumber(s.smallest)), QString::fromStdString(writeNumber(s.largest)),
                                      QString::fromStdString(writeNumber(s.start)), s.key);
        auto* const name = new Name(s.name + unit);
        auto* const slider = new QSlider(Qt::Horizontal);
        auto* const field = new Field(s);
        for (QWidget* const w : {static_cast<QWidget*>(name), static_cast<QWidget*>(slider), static_cast<QWidget*>(field)}) w->setToolTip(help);
        field->setFixedWidth(field->fontMetrics().horizontalAdvance("0000000000"));
        slider->setObjectName(QString("slider:") + s.key);
        slider->setMinimumWidth(80);
        const Scale scale(s);
        slider->setRange(0, scale.steps());
        slider->setPageStep(std::max(1, scale.steps() / 20));
        connect(slider, &QSlider::valueChanged, this, [this, id = s.id, scale](int position) { state_.change(id, scale.valueAt(position)); });
        connect(field, &Field::entered, this, [this, id = s.id](double value) { state_.change(id, value); });
        connect(field, &Field::refused, this, &Panel::refused);
        connect(name, &Name::doubleClicked, this, [this, id = s.id, start = s.start] { state_.change(id, start); });
        const int row = grid->rowCount();
        grid->addWidget(name, row, 0);
        grid->addWidget(slider, row, 1);
        grid->addWidget(field, row, 2);
        rows_[static_cast<std::size_t>(s.id)] = {name, slider, field};
    }
    column->addStretch();
    setWidget(content);
    setMinimumWidth(320);
    show(state_.settings());
    connect(&state_, &State::changed, this, [this] { show(state_.settings()); });
}

void Panel::show(const Settings& settings) {
    for (const Setting& s : allSettings()) {
        const Row& row = rows_[static_cast<std::size_t>(s.id)];
        const double value = settings[s.id];
        // The slider only stands near the value; it must not change it.
        const QSignalBlocker quiet(row.slider);
        row.slider->setValue(Scale(s).positionOf(value));
        row.field->show(value);
    }
}

void Panel::unfold(const QString& group) {
    if (auto* const head = findChild<QToolButton*>("group:" + group)) head->setChecked(true);
}

}  // namespace nimbus
