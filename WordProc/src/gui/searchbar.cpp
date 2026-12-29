#include "searchbar.h"

#include "i18n.h"
#include "icons.h"

#include <QCheckBox>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace wordproc {

SearchBar::SearchBar(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("searchBar"));
    m_findLabel = new QLabel;
    m_replaceLabel = new QLabel;
    m_note = new QLabel;
    m_find = new QLineEdit;
    m_replace = new QLineEdit;
    m_case = new QCheckBox;
    m_words = new QCheckBox;
    m_expression = new QCheckBox;
    m_selection = new QCheckBox;
    m_previous = new QToolButton;
    m_next = new QToolButton;
    m_close = new QToolButton;
    m_replaceOne = new QPushButton;
    m_replaceAll = new QPushButton;
    m_findLabel->setBuddy(m_find);
    m_replaceLabel->setBuddy(m_replace);
    m_previous->setIcon(icon(Icon::Previous));
    m_next->setIcon(icon(Icon::Next));
    m_close->setIcon(icon(Icon::Close));
    for (QToolButton *button : {m_previous, m_next, m_close}) {
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::TabFocus);
    }
    m_find->setObjectName(QStringLiteral("find"));
    m_replace->setObjectName(QStringLiteral("replace"));
    m_note->setObjectName(QStringLiteral("note"));
    m_note->setTextFormat(Qt::PlainText); // it can contain what the user typed

    auto *top = new QHBoxLayout;
    top->addWidget(m_find, 1);
    top->addWidget(m_previous);
    top->addWidget(m_next);
    top->addWidget(m_case);
    top->addWidget(m_words);
    top->addWidget(m_expression);
    top->addWidget(m_close);
    m_replaceRow = new QWidget;
    auto *bottom = new QHBoxLayout(m_replaceRow);
    bottom->setContentsMargins(0, 0, 0, 0);
    bottom->addWidget(m_replace, 1);
    bottom->addWidget(m_replaceOne);
    bottom->addWidget(m_replaceAll);
    bottom->addWidget(m_selection);
    auto *grid = new QGridLayout;
    grid->addWidget(m_findLabel, 0, 0);
    grid->addLayout(top, 0, 1);
    grid->addWidget(m_replaceLabel, 1, 0);
    grid->addWidget(m_replaceRow, 1, 1);
    auto *all = new QVBoxLayout(this);
    all->setContentsMargins(6, 4, 6, 4);
    all->addLayout(grid);
    all->addWidget(m_note);

    connect(m_next, &QToolButton::clicked, this, &SearchBar::next);
    connect(m_previous, &QToolButton::clicked, this, &SearchBar::previous);
    connect(m_replaceOne, &QPushButton::clicked, this, &SearchBar::replace);
    connect(m_replaceAll, &QPushButton::clicked, this, &SearchBar::replaceAll);
    connect(m_close, &QToolButton::clicked, this, &SearchBar::closed);
    connect(m_find, &QLineEdit::textChanged, this, [this] { setNote(QString()); });
    m_find->installEventFilter(this);
    m_replace->installEventFilter(this);
    retranslate();
    hide();
}

void SearchBar::open(bool withReplace, const QString &text)
{
    m_replaceRow->setVisible(withReplace);
    m_replaceLabel->setVisible(withReplace);
    if (!text.isEmpty())
        m_find->setText(text);
    setNote(QString());
    show();
    m_find->setFocus();
    m_find->selectAll();
}

Query SearchBar::query() const
{
    Query query;
    query.text = m_find->text();
    query.caseSensitive = m_case->isChecked();
    query.wholeWords = m_words->isChecked();
    query.regularExpression = m_expression->isChecked();
    return query;
}

QString SearchBar::replacement() const
{
    return m_replace->text();
}

bool SearchBar::onlyInSelection() const
{
    return m_selection->isChecked();
}

void SearchBar::setReplaceEnabled(bool enabled)
{
    for (QWidget *w : {static_cast<QWidget *>(m_previous), static_cast<QWidget *>(m_next),
                       static_cast<QWidget *>(m_replaceOne), static_cast<QWidget *>(m_replaceAll)})
        w->setEnabled(enabled);
}

void SearchBar::setNote(const QString &note)
{
    m_note->setText(note);
    m_note->setVisible(!note.isEmpty());
}

bool SearchBar::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            if (object == m_replace)
                emit replace();
            else if (key->modifiers() & Qt::ShiftModifier)
                emit previous();
            else
                emit next();
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}

void SearchBar::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape)
        emit closed();
    else
        QWidget::keyPressEvent(event);
}

void SearchBar::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::LanguageChange)
        retranslate();
    QWidget::changeEvent(event);
}

void SearchBar::retranslate()
{
    m_findLabel->setText(i18n("Find:"));
    m_replaceLabel->setText(i18n("Replace with:"));
    m_find->setAccessibleName(i18n("Search text"));
    m_replace->setAccessibleName(i18n("Replacement"));
    m_case->setText(i18n("Case sensitive"));
    m_words->setText(i18n("Whole words"));
    m_expression->setText(i18n("Regular expression"));
    m_selection->setText(i18n("Only in the selection"));
    m_replaceOne->setText(i18n("Replace"));
    m_replaceAll->setText(i18n("Replace all"));
    m_previous->setText(i18n("Find previous"));
    m_next->setText(i18n("Find next"));
    m_close->setText(i18n("Close the search"));
    for (QToolButton *button : {m_previous, m_next, m_close}) {
        button->setToolTip(button->text());
        button->setAccessibleName(button->text());
    }
}

} // namespace wordproc
