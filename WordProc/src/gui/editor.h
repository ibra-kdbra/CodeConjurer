// The text of a document on the screen.
#pragma once

#include "document.h"

#include <QTextEdit>

namespace wordproc {

class Editor : public QTextEdit
{
    Q_OBJECT
public:
    // The document must live longer than the editor.
    explicit Editor(Document *document, QWidget *parent = nullptr);

    Document *text() const { return m_document; }
    void pasteAsText();
    bool canPasteAsText() const;

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    QMimeData *createMimeDataFromSelection() const override;
    bool canInsertFromMimeData(const QMimeData *source) const override;
    void insertFromMimeData(const QMimeData *source) override;

private:
    bool moveInTable(bool forward);
    void leaveLink();

    Document *m_document;
};

} // namespace wordproc
