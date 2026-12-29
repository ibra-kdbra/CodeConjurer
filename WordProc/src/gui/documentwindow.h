// One open document: its text, its editor and what the main window has to know about it.
#pragma once

#include "document.h"
#include "editor.h"
#include "pages.h"

#include <QWidget>

#include <functional>
#include <memory>

namespace wordproc {

class DocumentWindow : public QWidget
{
    Q_OBJECT
public:
    DocumentWindow(std::unique_ptr<Document> document, int number, QWidget *parent = nullptr);
    ~DocumentWindow() override;

    Document &document() const { return *m_document; }
    Editor *editor() const { return m_editor; }
    int number() const { return m_number; } // never used again for another document

    // The name of the file without its directory, or "Untitled".
    QString name() const;
    bool isChanged() const;
    // New, without a name and without text: nothing would be lost.
    bool isUntouched() const;

    // The pages as they would be printed now. They are kept until the text changes.
    const Pages &pages();
    bool pagesAreKnown() const;

    // The user has been asked whether the format of the file may lose something.
    bool lossAccepted = false;
    // The state of the text of which a copy for recovery exists; -1: none.
    int copiedRevision = -1;
    PageSetup copiedPage;

    // Asked when the user closes the window at its frame; without it the window just closes.
    std::function<bool()> mayClose;

signals:
    void stateChanged(); // name, changed or not

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    std::unique_ptr<Document> m_document;
    Editor *m_editor;
    int m_number;
    std::unique_ptr<Pages> m_pages;
    int m_pagesRevision = -1;
};

} // namespace wordproc
