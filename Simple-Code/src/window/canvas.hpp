// Canvas: shows a picture, with zooming, moving, tips and clicks on nodes.
#pragma once

#include <QVariantAnimation>
#include <QWidget>
#include <memory>
#include <vector>

#include "pages/page.hpp"
#include "pages/sketch.hpp"
#include "pages/theme.hpp"

namespace algo {

class Canvas : public QWidget {
    Q_OBJECT
public:
    explicit Canvas(QWidget* parent = nullptr);

    void setTheme(const Theme& theme);
    // Nodes that were shown before move to their new places during `duration` milliseconds.
    void showPicture(std::shared_ptr<const Picture> picture, std::vector<NodeMark> marks, int duration);
    // The arrow keys and digits go to the page instead of moving the picture.
    void setKeysForPage(bool wanted) { keysForPage_ = wanted; }

    const Picture& picture() const { return *picture_; }
    const std::vector<NodeMark>& marks() const { return marks_; }
    const Sketch& sketch() const { return sketch_; }

    void fit(); // everything visible; stays so until the user zooms or moves the picture
    void zoom(double factor);
    double scale() const { return scale_; }
    QPointF toScreen(double x, double y) const { return {(x - left_) * scale_, (y - top_) * scale_}; }
    // The id of the node at a place on the screen, or `none`.
    int nodeAt(const QPointF& place, int none) const;

    QSize sizeHint() const override { return {800, 500}; }
    QSize minimumSizeHint() const override { return {240, 160}; }

signals:
    void nodeClicked(int id);
    void nodeTurned(int id, int direction, bool& used); // mouse wheel over a node
    void keyPressed(algo::Key key);
    void digitPressed(int digit);
    void viewChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool event(QEvent* event) override;

private:
    void rebuild(const Picture& picture);
    void updateView();
    // A part of the drawing was chosen, and now something else is there or the window is smaller.
    void fitIfNothingIsVisible();
    void zoomAt(double factor, const QPointF& anchor);
    void moveBy(const QPointF& distance);

    const Theme* theme_;
    std::shared_ptr<const Picture> picture_;
    std::vector<NodeMark> marks_;
    Picture before_; // where a movement began
    Picture shown_;  // what is on the screen at the moment
    Sketch sketch_;
    QVariantAnimation movement_;

    bool fitted_ = true;
    double scale_ = 1;
    double left_ = 0; // the point of the picture in the upper left corner
    double top_ = 0;

    bool keysForPage_ = false;
    bool pressed_ = false;
    bool dragging_ = false;
    QPointF pressPlace_;
    QPointF lastPlace_;
    int wheelRest_ = 0;
};

} // namespace algo
