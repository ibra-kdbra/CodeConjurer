#ifndef FRAMELESSWINDOW_H
#define FRAMELESSWINDOW_H

#include <QMainWindow>

class FramelessWindow: public QMainWindow
{
public:
    explicit FramelessWindow(QWidget *const parent = nullptr);
    virtual ~FramelessWindow() = default;

protected:
    virtual bool event(QEvent *const event) override;

    // Dragging this widget moves the window. nullptr: no such widget.
    void setTitleBar(QWidget *const widget);
    QWidget* getTitleBar() const;

private:
    Qt::Edges edgesAt(const QPoint &position) const;
    void updateCursor(const Qt::Edges &edges);

    QWidget *m_titleBar;
    Qt::Edges m_edges;
};

#endif
