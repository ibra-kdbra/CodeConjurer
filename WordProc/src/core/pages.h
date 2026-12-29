// The document on paper. Printer, preview and PDF use the same layout, so that lines and pages
// break at the same places.
#pragma once

#include "document.h"

#include <QBuffer>
#include <QPdfWriter>

#include <memory>

class QPainter;

namespace wordproc {

class Pages
{
public:
    // Works on a copy, so that the document does not change and may be closed meanwhile.
    explicit Pages(const Document &document);
    ~Pages();

    int count() const;
    const PageSetup &setup() const { return m_setup; }
    // Draws a page (the first one is 1) with its left upper corner at the origin of the painter.
    // `scale` is the number of units of the painter for one inch.
    void paint(QPainter &painter, int page, double scale) const;

    // The page on which the text at this position of the document is, and the first position of a
    // page.
    int pageOf(int position) const;
    int firstPosition(int page) const;

private:
    PageSetup m_setup;
    std::unique_ptr<QBuffer> m_nowhere;
    std::unique_ptr<QPdfWriter> m_device; // only tells the resolution
    std::unique_ptr<Document> m_document;
    double m_height = 0;
};

// Null after an error.
QByteArray writePdf(const Document &document);

} // namespace wordproc
