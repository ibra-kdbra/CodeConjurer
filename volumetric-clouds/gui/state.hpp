// The settings of the window. Whoever changes them tells it here, and everybody who shows them listens.
#pragma once

#include <QElapsedTimer>
#include <QObject>

#include "history.hpp"

namespace nimbus {

class State : public QObject {
    Q_OBJECT

public:
    explicit State(const Settings& settings) : settings_(settings) { clock_.start(); }

    const Settings& settings() const { return settings_; }
    // A change by the user, which can be undone.
    void change(const Settings& next) {
        history_.add(settings_, next, static_cast<double>(clock_.elapsed()) / 1000);
        become(next);
    }
    void change(Id id, double value) {
        Settings next = settings_;
        next.set(id, value);
        change(next);
    }
    // Flying and the passing of time.
    void move(const Settings& next) { become(next); }

    bool canUndo() const { return history_.canUndo(); }
    bool canRedo() const { return history_.canRedo(); }
    void undo() { step(&History::undo); }
    void redo() { step(&History::redo); }

signals:
    void changed();

private:
    void step(void (History::*way)(Settings&)) {
        Settings next = settings_;
        (history_.*way)(next);
        become(next);
    }
    void become(const Settings& next) {
        if (next == settings_) return;
        settings_ = next;
        emit changed();
    }

    Settings settings_;
    History history_;
    QElapsedTimer clock_;
};

}  // namespace nimbus
