#include "pages.h"

#include "i18n.h"

#include <QAbstractTextDocumentLayout>
#include <QFileInfo>
#include <QPageLayout>
#include <QPainter>
#include <QTextBlock>
#include <QTextFrame>
#include <QTextLayout>

namespace wordproc {

namespace {

// Fine enough that rounding has no influence on the width of the lines.
constexpr int layoutResolution = 1200;

} // namespace

Pages::Pages(const Document &document)
    : m_setup(document.pageSetup()), m_nowhere(new QBuffer), m_device(new QPdfWriter(m_nowhere.get())),
      m_document(document.copy())
{
    m_device->setResolution(layoutResolution);
    const double unit = layoutResolution / 25.4;
    const QSizeF text((m_setup.paper.width() - m_setup.margins.left() - m_setup.margins.right()) * unit,
                      (m_setup.paper.height() - m_setup.margins.top() - m_setup.margins.bottom()) *
                          unit);
    m_height = text.height();
    // The layout scales fonts, lists and pictures to the resolution, but not these three lengths.
    const double enlarged = layoutResolution / 96.0;
    QTextCursor cursor(m_document.get());
    cursor.beginEditBlock();
    for (QTextBlock block = m_document->begin(); block.isValid(); block = block.next()) {
        const QTextBlockFormat old = block.blockFormat();
        QTextBlockFormat format = old;
        for (int property : {QTextFormat::BlockLeftMargin, QTextFormat::BlockRightMargin,
                             QTextFormat::TextIndent})
            if (old.doubleProperty(property) != 0)
                format.setProperty(property, old.doubleProperty(property) * enlarged);
        if (format != old)
            QTextCursor(block).setBlockFormat(format);
    }
    cursor.endEditBlock();
    m_document->documentLayout()->setPaintDevice(m_device.get());
    m_document->setDocumentMargin(0);
    m_document->setPageSize(text);
}

Pages::~Pages() = default;

int Pages::count() const
{
    return qMax(1, m_document->pageCount());
}

void Pages::paint(QPainter &painter, int page, double scale) const
{
    const double unit = layoutResolution / 25.4;
    const QRectF shown(0, (page - 1) * m_height, m_document->pageSize().width(), m_height);

    painter.save();
    painter.scale(scale / layoutResolution, scale / layoutResolution);
    painter.save();
    painter.translate(m_setup.margins.left() * unit, m_setup.margins.top() * unit - shown.top());
    // Tables may be wider than the text; they are cut off at the edge of the paper only.
    painter.setClipRect(QRectF(-m_setup.margins.left() * unit, shown.top(),
                               m_setup.paper.width() * unit, m_height));
    QAbstractTextDocumentLayout::PaintContext context;
    context.clip = shown;
    // Black, whatever colours the screen uses.
    context.palette = QPalette(Qt::black, Qt::white, Qt::white, Qt::black, Qt::gray, Qt::black,
                               Qt::white);
    m_document->documentLayout()->draw(&painter, context);
    painter.restore();

    if (m_setup.pageNumbers) {
        QFont font = defaultFont();
        // In the units of the layout, so that the painter only has to scale.
        font.setPixelSize(int(10 / 72.0 * layoutResolution));
        painter.setFont(font);
        painter.setPen(Qt::black);
        const double paperHeight = m_setup.paper.height() * unit;
        const double margin = m_setup.margins.bottom() * unit;
        painter.drawText(QRectF(0, paperHeight - margin, m_setup.paper.width() * unit, margin),
                         Qt::AlignCenter, QString::number(page));
    }
    painter.restore();
}

int Pages::pageOf(int position) const
{
    const QTextBlock block =
        m_document->findBlock(qBound(0, position, m_document->characterCount() - 1));
    const QAbstractTextDocumentLayout *layout = m_document->documentLayout();
    double y = layout->blockBoundingRect(block).top();
    if (const QTextLayout *lines = block.layout()) {
        const QTextLine line = lines->lineForTextPosition(position - block.position());
        if (line.isValid())
            y = lines->position().y() + line.y() + line.height() / 2;
    }
    return qBound(1, int(y / m_height) + 1, count());
}

int Pages::firstPosition(int page) const
{
    // Positions only grow with the pages, so that halving finds the place.
    int low = 0, high = m_document->characterCount() - 1;
    if (page <= 1)
        return 0;
    while (low < high) {
        const int middle = low + (high - low) / 2;
        if (pageOf(middle) < page)
            low = middle + 1;
        else
            high = middle;
    }
    return low;
}

QByteArray writePdf(const Document &document)
{
    const Pages pages(document);
    const PageSetup &setup = pages.setup();
    QBuffer buffer;

    buffer.open(QIODevice::WriteOnly);
    {
        QPdfWriter writer(&buffer);
        QString title = document.metaInformation(QTextDocument::DocumentTitle);
        if (title.isEmpty())
            title = QFileInfo(document.file.path).completeBaseName();
        if (title.isEmpty())
            title = i18n("Document");
        writer.setTitle(title);
        writer.setCreator(QStringLiteral("WordProc"));
        writer.setResolution(layoutResolution);
        // The exact size: names of paper sizes would be rounded and could be turned.
        writer.setPageLayout(QPageLayout(
            QPageSize(setup.paper, QPageSize::Millimeter, QString(), QPageSize::ExactMatch),
            QPageLayout::Portrait, QMarginsF(0, 0, 0, 0)));
        QPainter painter;
        if (!painter.begin(&writer))
            return QByteArray();
        for (int page = 1; page <= pages.count(); page++) {
            if (page > 1 && !writer.newPage())
                return QByteArray();
            pages.paint(painter, page, layoutResolution);
        }
        if (!painter.end())
            return QByteArray();
    }
    return buffer.data();
}

} // namespace wordproc
