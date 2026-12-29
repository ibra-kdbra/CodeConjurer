// The window: picture, panel, menus and the line with the state.
#pragma once

#include <QAction>
#include <QComboBox>
#include <QMainWindow>

#include "panel.hpp"
#include "supply.hpp"
#include "view.hpp"

namespace nimbus {

class Window : public QMainWindow {
    Q_OBJECT

public:
    // `isFirstStart`: the most important keys are shown in the picture.
    Window(const Settings& start, int threads, bool isFirstStart);
    ~Window() override;

    State& state() { return state_; }
    View& view() { return *view_; }
    Panel& panel() { return *panel_; }
    Supply& supply() { return supply_; }

    // What the menus do after their dialogs. If something goes wrong, notice() says what.
    bool openPreset(const QString& nameOrFile);
    bool savePreset(const QString& path);
    bool savePicture(const QString& path, int width, int height);
    void stop() { isStopping_ = true; }  // the program ends: a picture in work is given up
    void loadTerrain(const QString& path);
    void showPanel(bool isShown);

    void notice(const QString& text);
    QString noticeText() const { return noticeText_->text(); }

signals:
    void failed(const QString& reason);

protected:
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;

private:
    QAction* act(QMenu* menu, const QString& text, const QList<QKeySequence>& keys, const std::function<void()>& work);
    void makeMenus();
    void makeTop();
    void newsFromSupply();
    void askForPicture();

    State state_;
    Supply supply_;
    View* view_;
    Panel* panel_;
    QWidget* noticeBar_;
    QLabel* noticeText_;
    QLabel* statusText_;
    QAction* undo_ = nullptr;
    QAction* redo_ = nullptr;
    QAction* showPanel_ = nullptr;
    QAction* playClouds_ = nullptr;
    QAction* playSun_ = nullptr;
    QString lastGoodTerrain_;
    bool isSaving_ = false;
    bool isStopping_ = false;
};

}  // namespace nimbus
