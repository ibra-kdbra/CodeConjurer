#include "documentwindow.h"

#include "i18n.h"

#include <QCloseEvent>
#include <QFileInfo>
#include <QVBoxLayout>

namespace wordproc {

DocumentWindow::DocumentWindow(std::unique_ptr<Document> document, int number, QWidget *parent)
    : QWidget(parent), m_document(std::move(document)), m_number(number)
{
    auto *layout = new QVBoxLayout(this);
    m_editor = new Editor(m_document.get(), this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_editor);
    setFocusProxy(m_editor);

    connect(m_document.get(), &QTextDocument::modificationChanged, this,
            &DocumentWindow::stateChanged);
    connect(m_document.get(), &Document::pageSetupChanged, this, [this] {
        m_pages.reset();
        emit stateChanged();
    });
}

DocumentWindow::~DocumentWindow()
{
    // The editor uses the document until its end.
    m_document->disconnect(this);
    delete m_editor;
}

void DocumentWindow::closeEvent(QCloseEvent *event)
{
    if (mayClose && !mayClose())
        event->ignore();
    else
        event->accept();
}

QString DocumentWindow::name() const
{
    const QString file = QFileInfo(m_document->file.path).fileName();
    return file.isEmpty() ? i18n("Untitled") : file;
}

bool DocumentWindow::isChanged() const
{
    return m_document->isChanged() && !isUntouched();
}

bool DocumentWindow::isUntouched() const
{
    return m_document->file.path.isEmpty() && m_document->characterCount() <= 1;
}

bool DocumentWindow::pagesAreKnown() const
{
    return m_pages && m_pagesRevision == m_document->revision();
}

const Pages &DocumentWindow::pages()
{
    if (!pagesAreKnown()) {
        m_pages = std::make_unique<Pages>(*m_document);
        m_pagesRevision = m_document->revision();
    }
    return *m_pages;
}

} // namespace wordproc
