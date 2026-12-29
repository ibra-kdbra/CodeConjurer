#include "editor.h"

#include "editing.h"
#include "encoding.h"
#include "html.h"
#include "i18n.h"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QImage>
#include <QKeyEvent>
#include <QMimeData>
#include <QTextDocumentFragment>
#include <QTextList>
#include <QTextTable>
#include <QUrl>

namespace wordproc {

Editor::Editor(Document *document, QWidget *parent) : QTextEdit(parent), m_document(document)
{
    setDocument(document);
    // The cursor that Qt has made ignores the format of the text at the start.
    setTextCursor(QTextCursor(document));
    setAcceptRichText(true);
    setFrameShape(QFrame::NoFrame);
    // The page is white in dark mode too: text without a colour is black on paper, and a colour
    // that somebody has chosen for paper must be readable as well.
    QPalette page = palette();
    page.setColor(QPalette::Base, Qt::white);
    page.setColor(QPalette::Text, Qt::black);
    page.setColor(QPalette::Highlight, QColor(0x2a, 0x6c, 0xc4));
    page.setColor(QPalette::HighlightedText, Qt::white);
    page.setColor(QPalette::Inactive, QPalette::Highlight, QColor(0xb8, 0xcc, 0xe8));
    page.setColor(QPalette::Inactive, QPalette::HighlightedText, Qt::black);
    setPalette(page);
}

bool Editor::moveInTable(bool forward)
{
    QTextCursor cursor = textCursor();
    QTextTable *table = cursor.currentTable();
    if (!table)
        return false;
    const QTextTableCell cell = table->cellAt(cursor);
    int row = cell.row(), column = cell.column() + (forward ? cell.columnSpan() - 1 : 0);
    // Cells that are covered by another one belong to that one and are passed over.
    do {
        column += forward ? 1 : -1;
        if (column >= table->columns()) {
            column = 0;
            row++;
        } else if (column < 0) {
            column = table->columns() - 1;
            row--;
        }
        if (row < 0)
            return true;
        if (row >= table->rows())
            table->appendRows(1);
    } while (table->cellAt(row, column).row() != row || table->cellAt(row, column).column() != column);
    setTextCursor(table->cellAt(row, column).firstCursorPosition());
    return true;
}

// Text that is typed at the end of a link does not belong to it.
void Editor::leaveLink()
{
    const QTextCursor cursor = textCursor();
    QTextCharFormat format = cursor.charFormat();
    if (cursor.hasSelection() || !format.isAnchor() || isInsideLink(cursor))
        return;
    clearLink(format);
    setCurrentCharFormat(format);
}

void Editor::inputMethodEvent(QInputMethodEvent *event)
{
    if (!event->commitString().isEmpty() || !event->preeditString().isEmpty())
        leaveLink();
    QTextEdit::inputMethodEvent(event);
}

void Editor::keyPressEvent(QKeyEvent *event)
{
    const bool plain = !(event->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier));
    QTextCursor cursor = textCursor();

    if (plain && (event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab)) {
        const bool forward = event->key() == Qt::Key_Tab;
        if (cursor.currentList() && (cursor.hasSelection() || cursor.atBlockStart())) {
            changeIndent(cursor, forward ? 1 : -1);
            return;
        }
        if (!cursor.hasSelection() && moveInTable(forward))
            return;
        if (!forward)
            return; // nothing to take back here, and leaving the text would be a surprise
    }
    if (plain && event->key() == Qt::Key_Backspace && !cursor.hasSelection() &&
        cursor.currentList() && cursor.atBlockStart()) {
        // The item becomes an ordinary paragraph; Qt would leave it indented.
        toggleList(cursor, isNumbered(cursor.currentList()->format().style()));
        return;
    }
    if (!event->text().isEmpty() && event->key() != Qt::Key_Backspace &&
        event->key() != Qt::Key_Delete) {
        leaveLink();
        cursor = textCursor();
    }
    if (plain && !(event->modifiers() & Qt::ShiftModifier) &&
        (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        if (cursor.currentList() && cursor.block().length() == 1) {
            // Enter in an empty item ends the list.
            changeIndent(cursor, -1);
            return;
        }
        const bool heading = styleOf(cursor.blockFormat()) != ParagraphStyle::Text;
        if (heading && !cursor.hasSelection() && cursor.atBlockEnd() && cursor.block().length() > 1) {
            // Text follows a heading, not another heading.
            QTextBlockFormat format = cursor.blockFormat();
            const QTextBlockFormat style = styleBlockFormat(ParagraphStyle::Text);
            for (int property : {int(titleProperty), int(QTextFormat::HeadingLevel),
                                 int(QTextFormat::BlockTopMargin),
                                 int(QTextFormat::BlockBottomMargin),
                                 int(QTextFormat::PageBreakPolicy)})
                format.clearProperty(property);
            cursor.insertBlock(format, styleCharFormat(style));
            setTextCursor(cursor);
            ensureCursorVisible();
            return;
        }
    }
    QTextEdit::keyPressEvent(event);
}

QMimeData *Editor::createMimeDataFromSelection() const
{
    const QTextCursor cursor = textCursor();
    const std::unique_ptr<Document> part = m_document->copy(&cursor);
    auto *data = new QMimeData;
    data->setText(plainText(*part));
    data->setHtml(QString::fromUtf8(writeHtml(*part)));
    return data;
}

bool Editor::canInsertFromMimeData(const QMimeData *source) const
{
    // Files are opened by the main window.
    if (source->hasUrls())
        for (const QUrl &url : source->urls())
            if (url.isLocalFile())
                return false;
    return source->hasText() || source->hasHtml() || source->hasImage();
}

void Editor::insertFromMimeData(const QMimeData *source)
{
    QTextCursor cursor = textCursor();
    if (isReadOnly())
        return;

    if (source->hasHtml() && !source->html().trimmed().isEmpty()) {
        // The document has no directory: pictures that the text names are not looked for, neither
        // on the disk nor in the network.
        Document other;
        if (readHtml(source->html(), other).isEmpty()) {
            cursor.beginEditBlock();
            cursor.removeSelectedText();
            m_document->insert(cursor, other);
            cursor.endEditBlock();
            setTextCursor(cursor);
            ensureCursorVisible();
            return;
        }
    }
    if (source->hasImage() && !source->hasText()) {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        qvariant_cast<QImage>(source->imageData()).save(&buffer, "PNG");
        const QString name = m_document->addPicture(data);
        if (!name.isEmpty()) {
            QTextImageFormat format;
            format.setName(name);
            cursor.insertImage(format);
            setTextCursor(cursor);
        }
        return;
    }
    QString text = source->text();
    unifyLineEnds(text);
    cursor.insertText(withoutControls(text));
    setTextCursor(cursor);
    ensureCursorVisible();
}

bool Editor::canPasteAsText() const
{
    const QMimeData *data = QApplication::clipboard()->mimeData();
    return data && (data->hasText() || data->hasHtml());
}

void Editor::pasteAsText()
{
    const QMimeData *data = QApplication::clipboard()->mimeData();
    if (!data)
        return;
    QString text = data->text();
    if (text.isEmpty() && data->hasHtml())
        text = QTextDocumentFragment::fromHtml(data->html()).toPlainText();
    unifyLineEnds(text);
    QTextCursor cursor = textCursor();
    cursor.insertText(withoutControls(text)); // takes the format at the cursor
    setTextCursor(cursor);
    ensureCursorVisible();
}

} // namespace wordproc
