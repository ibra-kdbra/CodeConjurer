// The settings as sliders and fields, made from the table in core/settings.def.
#pragma once

#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QSlider>
#include <array>

#include "state.hpp"

namespace nimbus {

// The name of a setting. A double click gives the start value back.
class Name : public QLabel {
    Q_OBJECT

public:
    using QLabel::QLabel;

signals:
    void doubleClicked();

protected:
    void mouseDoubleClickEvent(QMouseEvent*) override { emit doubleClicked(); }
};

// A field for a number, with a point or a comma whatever the language of the system is.
class Field : public QLineEdit {
    Q_OBJECT

public:
    explicit Field(const Setting& setting, QWidget* parent = nullptr);
    // Does not disturb somebody who is typing.
    void show(double value);

signals:
    void entered(double value);
    void refused(const QString& reason);

protected:
    bool event(QEvent* event) override;

private:
    std::optional<double> typed() const;
    void finish();

    const Setting& setting_;
    double value_ = 0;
};

// Whole numbers of the slider against the values of a setting: evenly, or finer for small values if the range is large.
class Scale {
public:
    explicit Scale(const Setting& setting);
    int steps() const { return steps_; }
    int positionOf(double value) const;
    double valueAt(int position) const;

private:
    const Setting& setting_;
    enum class Kind { Whole, Even, Powers, Cubic } kind_;
    int steps_ = 1000;
};

class Panel : public QScrollArea {
    Q_OBJECT

public:
    explicit Panel(State& state, QWidget* parent = nullptr);

    QWidget* top() { return top_; }  // for buttons above the settings
    QSlider& slider(Id id) { return *rows_[static_cast<std::size_t>(id)].slider; }
    Field& field(Id id) { return *rows_[static_cast<std::size_t>(id)].field; }
    Name& name(Id id) { return *rows_[static_cast<std::size_t>(id)].name; }
    void unfold(const QString& group);

signals:
    void refused(const QString& reason);

private:
    void show(const Settings& settings);

    struct Row {
        Name* name;
        QSlider* slider;
        Field* field;
    };
    State& state_;
    QWidget* top_;
    std::array<Row, settingCount> rows_{};
};

}  // namespace nimbus
