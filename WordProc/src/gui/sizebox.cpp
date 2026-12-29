#include "sizebox.h"

#include "editing.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>

namespace wordproc {

namespace {

// Reads "10.5" and "10,5" in every language; 0 if it is not a size.
double toSize(QString text)
{
    bool ok;
    const double value = text.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    return ok && value >= smallestSize && value <= largestSize ? qRound(value * 2) / 2.0 : 0;
}

} // namespace

SizeBox::SizeBox(QWidget *parent) : QAbstractSpinBox(parent)
{
    // Tab reaches the field. A click on its arrows must not take the focus away from the text, but
    // a click into the field has to.
    setFocusPolicy(Qt::StrongFocus);
    setCorrectionMode(QAbstractSpinBox::CorrectToPreviousValue);
    lineEdit()->setMaxLength(8);
}

void SizeBox::setSize(double size)
{
    // Not while a new size is being typed.
    if (lineEdit()->hasFocus() && lineEdit()->isModified())
        return;
    if (qAbs(size - m_size) < 0.001 && !lineEdit()->isModified())
        return;
    m_size = size;
    show();
}

void SizeBox::show()
{
    lineEdit()->setText(m_size > 0 ? QLocale().toString(qRound(m_size * 100) / 100.0, 'g', 6)
                                   : QString());
    lineEdit()->setModified(false);
}

bool SizeBox::takeText()
{
    if (!lineEdit()->isModified())
        return true;
    const double size = toSize(lineEdit()->text());
    if (size <= 0) {
        const bool empty = lineEdit()->text().trimmed().isEmpty();
        show();
        if (!empty)
            emit refused();
        return empty;
    }
    m_size = size;
    show();
    emit chosen(size);
    return true;
}

void SizeBox::stepBy(int steps)
{
    if (lineEdit()->isModified() && toSize(lineEdit()->text()) > 0)
        m_size = toSize(lineEdit()->text());
    const double from = m_size > 0 ? m_size : defaultSizeForSteps;
    const double next = qBound(smallestSize, from + steps, largestSize);
    if (next == m_size) {
        show();
        return;
    }
    m_size = next;
    show();
    emit chosen(next);
}

QAbstractSpinBox::StepEnabled SizeBox::stepEnabled() const
{
    StepEnabled enabled = StepNone;
    if (m_size < largestSize)
        enabled |= StepUpEnabled;
    if (m_size > smallestSize || m_size <= 0)
        enabled |= StepDownEnabled;
    return enabled;
}

QValidator::State SizeBox::validate(QString &text, int &) const
{
    for (const QChar c : text)
        if (!c.isDigit() && c != QLatin1Char('.') && c != QLatin1Char(',') && c != QLatin1Char(' '))
            return QValidator::Invalid;
    return toSize(text) > 0 ? QValidator::Acceptable : QValidator::Intermediate;
}

QSize SizeBox::sizeHint() const
{
    QSize size = QAbstractSpinBox::sizeHint();
    size.setWidth(fontMetrics().horizontalAdvance(QStringLiteral("0000.0")) + 40);
    return size;
}

void SizeBox::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        takeText();
        emit finished();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        show();
        emit finished();
        return;
    }
    QAbstractSpinBox::keyPressEvent(event);
}

void SizeBox::focusOutEvent(QFocusEvent *event)
{
    // The menu of the field takes the focus only for a moment.
    if (event->reason() != Qt::PopupFocusReason)
        takeText();
    QAbstractSpinBox::focusOutEvent(event);
}

} // namespace wordproc
