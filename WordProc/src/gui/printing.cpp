#include "printing.h"

#include "i18n.h"

#include <QFileInfo>
#include <QPainter>
#include <QPrinter>

namespace wordproc {

void setUpPrinter(QPrinter &printer, const Document &document)
{
    const PageSetup &setup = document.pageSetup();
    // Printers have names for upright papers only.
    QSizeF paper = setup.paper;
    if (setup.isLandscape())
        paper.transpose();
    printer.setPageSize(QPageSize(paper, QPageSize::Millimeter, QString(), QPageSize::FuzzyMatch));
    printer.setPageOrientation(setup.isLandscape() ? QPageLayout::Landscape : QPageLayout::Portrait);
    printer.setFullPage(true); // the document has margins of its own
    QString name = document.metaInformation(QTextDocument::DocumentTitle);
    if (name.isEmpty())
        name = QFileInfo(document.file.path).fileName();
    printer.setDocName(name.isEmpty() ? QStringLiteral("WordProc") : name);
    printer.setCreator(QStringLiteral("WordProc"));
}

QString printPages(const Pages &pages, QPrinter &printer)
{
    int first = 1, last = pages.count();
    if (printer.printRange() == QPrinter::PageRange && printer.fromPage() > 0) {
        first = printer.fromPage();
        last = qMin(last, printer.toPage());
    }
    if (first > last)
        return i18n("The document has only %n page(s).", pages.count());

    // Copies in the right order: 1 2 1 2 if they are sorted, otherwise 1 1 2 2.
    const int copies = printer.supportsMultipleCopies() ? 1 : qMax(1, printer.copyCount());
    const bool sorted = printer.collateCopies();
    QList<int> order;
    for (int outer = 0; outer < (sorted ? copies : 1); outer++)
        for (int page = first; page <= last; page++)
            for (int inner = 0; inner < (sorted ? 1 : copies); inner++)
                order << page;
    if (printer.pageOrder() == QPrinter::LastPageFirst)
        std::reverse(order.begin(), order.end());

    QPainter painter;
    if (!painter.begin(&printer))
        return i18n("The printer cannot be started.");
    for (int i = 0; i < order.size(); i++) {
        if (i > 0 && !printer.newPage())
            return i18n("The printer has stopped.");
        pages.paint(painter, order[i], printer.resolution());
        if (printer.printerState() == QPrinter::Error || printer.printerState() == QPrinter::Aborted)
            return i18n("The printer has stopped.");
    }
    if (!painter.end() || printer.printerState() == QPrinter::Error)
        return i18n("The printer has stopped.");
    return QString();
}

} // namespace wordproc
