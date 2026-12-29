#include "preview.h"

#include "i18n.h"
#include "icons.h"
#include "names.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace wordproc {

namespace {

constexpr int gap = 16; // between the pages

} // namespace

PagesView::PagesView(const Pages &pages, QWidget *parent) : QWidget(parent), m_pages(pages)
{
    setZoom(1);
}

QRect PagesView::pageRect(int page) const
{
    const double unit = 96 / 25.4 * m_zoom;
    const QSize size = (m_pages.setup().paper * unit).toSize();
    return QRect(QPoint(gap, gap + (page - 1) * (size.height() + gap)), size);
}

QSize PagesView::sizeHint() const
{
    const QRect last = pageRect(m_pages.count());
    return QSize(last.right() + 1 + gap, last.bottom() + 1 + gap);
}

void PagesView::setZoom(double zoom)
{
    m_zoom = qBound(0.25, zoom, 4.0);
    setFixedSize(sizeHint());
    update();
}

void PagesView::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.fillRect(event->rect(), QColor(0x80, 0x80, 0x80));
    const int height = pageRect(1).height() + gap;
    const int first = qMax(1, event->rect().top() / height);
    for (int page = first; page <= m_pages.count(); page++) {
        const QRect place = pageRect(page);
        if (place.top() > event->rect().bottom())
            break;
        painter.fillRect(place, Qt::white);
        painter.save();
        painter.setClipRect(place);
        painter.translate(place.topLeft());
        m_pages.paint(painter, page, 96 * m_zoom);
        painter.restore();
    }
}

PreviewDialog::PreviewDialog(const Pages &pages, const QString &name, QWidget *parent)
    : QDialog(parent), m_pages(pages)
{
    setWindowTitle(i18n("Print preview: %1").arg(forTitle(shownName(name))));
    m_view = new PagesView(pages);
    m_view->setAccessibleName(i18n("Pages"));
    m_area = new QScrollArea;
    m_area->setWidget(m_view);
    m_area->setAlignment(Qt::AlignHCenter);
    m_area->setFocusPolicy(Qt::StrongFocus);
    m_position = new QLabel;

    auto *row = new QHBoxLayout;
    const auto button = [&](const QString &text) {
        auto *b = new QPushButton(text);
        b->setAutoDefault(false);
        row->addWidget(b);
        return b;
    };
    connect(button(i18n("Print...")), &QPushButton::clicked, this, &PreviewDialog::printRequested);
    connect(button(i18n("Export as PDF...")), &QPushButton::clicked, this,
            &PreviewDialog::exportRequested);
    row->addStretch();
    const auto tool = [&](Icon which, const QString &text) {
        auto *b = new QToolButton;
        b->setIcon(icon(which));
        b->setToolTip(text);
        b->setAccessibleName(text);
        row->addWidget(b);
        return b;
    };
    connect(tool(Icon::Previous, i18n("Previous page")), &QToolButton::clicked, this,
            [this] { showPage(currentPage() - 1); });
    row->addWidget(m_position);
    connect(tool(Icon::Next, i18n("Next page")), &QToolButton::clicked, this,
            [this] { showPage(currentPage() + 1); });
    row->addStretch();
    connect(button(i18n("Smaller")), &QPushButton::clicked, this,
            [this] { m_view->setZoom(m_view->zoom() / 1.25); });
    connect(button(i18n("Larger")), &QPushButton::clicked, this,
            [this] { m_view->setZoom(m_view->zoom() * 1.25); });
    connect(button(i18n("Close")), &QPushButton::clicked, this, &QDialog::accept);

    auto *all = new QVBoxLayout(this);
    all->addLayout(row);
    all->addWidget(m_area);
    connect(m_area->verticalScrollBar(), &QScrollBar::valueChanged, this,
            &PreviewDialog::showPosition);
    showPosition();
    resize(900, 700);
}

int PreviewDialog::currentPage() const
{
    const int height = m_view->pageRect(1).height() + gap;
    return qBound(1, m_area->verticalScrollBar()->value() / height + 1, m_pages.count());
}

void PreviewDialog::showPage(int page)
{
    m_area->verticalScrollBar()->setValue(
        m_view->pageRect(qBound(1, page, m_pages.count())).top() - gap);
}

void PreviewDialog::showPosition()
{
    m_position->setText(i18n("Page %1 of %2").arg(currentPage()).arg(m_pages.count()));
}

} // namespace wordproc
