// The pages as they will be printed.
#pragma once

#include "pages.h"

#include <QDialog>

class QLabel;
class QScrollArea;

namespace wordproc {

// Draws all pages below each other.
class PagesView : public QWidget
{
    Q_OBJECT
public:
    explicit PagesView(const Pages &pages, QWidget *parent = nullptr);

    void setZoom(double zoom); // 1 is the real size on a screen of 96 dots for an inch
    double zoom() const { return m_zoom; }
    QRect pageRect(int page) const;
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    const Pages &m_pages;
    double m_zoom = 1;
};

class PreviewDialog : public QDialog
{
    Q_OBJECT
public:
    // The pages must live longer than the window.
    PreviewDialog(const Pages &pages, const QString &name, QWidget *parent = nullptr);
    PagesView *view() const { return m_view; }

signals:
    void printRequested();
    void exportRequested();

private:
    void showPage(int page);
    int currentPage() const;
    void showPosition();

    const Pages &m_pages;
    PagesView *m_view;
    QScrollArea *m_area;
    QLabel *m_position;
};

} // namespace wordproc
