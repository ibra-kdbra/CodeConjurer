#include "framelesswindow.h"

#include <QStyle>
#include <QHoverEvent>
#include <QWindow>

FramelessWindow::FramelessWindow(QWidget *const parent)
    : QMainWindow{ parent, Qt::FramelessWindowHint },
    m_titleBar{ nullptr }
{ }

bool FramelessWindow::event(QEvent *const event)
{
    if (windowFlags() & Qt::FramelessWindowHint) {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
            if (static_cast<QMouseEvent *>(event)->button() != Qt::LeftButton || windowHandle() == nullptr)
                break;
            // The edges come first, otherwise the part of them inside the title bar could not be used.
            if (m_edges)
                windowHandle()->startSystemResize(m_edges);
            else if ((m_titleBar != nullptr) && m_titleBar->underMouse())
                windowHandle()->startSystemMove();
            break;
        case QEvent::MouseButtonRelease:
            // Takes the focus out of the text fields, so that the shortcuts reach the window again.
            setFocus();
            break;
        case QEvent::HoverMove: {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            m_edges = edgesAt(static_cast<QHoverEvent *>(event)->position().toPoint());
#else
            m_edges = edgesAt(static_cast<QHoverEvent *>(event)->pos());
#endif
            updateCursor(m_edges);
            break;
        }
        case QEvent::HoverLeave:
            m_edges = Qt::Edges();
            updateCursor(m_edges);
            break;
        default:
            break;
        }
    }
    return QMainWindow::event(event);
}

void FramelessWindow::setTitleBar(QWidget *const widget)
{
    m_titleBar = widget;
}

QWidget* FramelessWindow::getTitleBar() const
{
    return m_titleBar;
}

Qt::Edges FramelessWindow::edgesAt(const QPoint &position) const
{
    const int margin{ style()->pixelMetric(QStyle::PM_LayoutTopMargin) };
    Qt::Edges edges;
    // No resize cursor in a direction in which the size is fixed.
    if (minimumWidth() != maximumWidth()) {
        if (position.x() < margin)
            edges |= Qt::LeftEdge;
        else if (position.x() > (width() - margin))
            edges |= Qt::RightEdge;
    }
    if (minimumHeight() != maximumHeight()) {
        if (position.y() < margin)
            edges |= Qt::TopEdge;
        else if (position.y() > (height() - margin))
            edges |= Qt::BottomEdge;
    }
    return edges;
}

void FramelessWindow::updateCursor(const Qt::Edges &edges)
{
    if (edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge))
        setCursor(Qt::SizeFDiagCursor);
    else if (edges == (Qt::RightEdge | Qt::TopEdge) || edges == (Qt::LeftEdge | Qt::BottomEdge))
        setCursor(Qt::SizeBDiagCursor);
    else if (edges & (Qt::LeftEdge | Qt::RightEdge))
        setCursor(Qt::SizeHorCursor);
    else if (edges & (Qt::TopEdge | Qt::BottomEdge))
        setCursor(Qt::SizeVerCursor);
    else
        unsetCursor();
}
