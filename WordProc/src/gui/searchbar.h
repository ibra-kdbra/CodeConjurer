// The row for searching and replacing, below the documents. It never blocks the text.
#pragma once

#include "search.h"

#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

namespace wordproc {

class SearchBar : public QWidget
{
    Q_OBJECT
public:
    explicit SearchBar(QWidget *parent = nullptr);

    void open(bool withReplace, const QString &text);
    Query query() const;
    QString replacement() const;
    bool onlyInSelection() const;
    void setReplaceEnabled(bool enabled);
    // The result of a search: "3 replacements", "not found".
    void setNote(const QString &note);

signals:
    void next();
    void previous();
    void replace();
    void replaceAll();
    void closed();

protected:
    void changeEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void retranslate();

    QLabel *m_findLabel, *m_replaceLabel, *m_note;
    QLineEdit *m_find, *m_replace;
    QCheckBox *m_case, *m_words, *m_expression, *m_selection;
    QToolButton *m_previous, *m_next, *m_close;
    QPushButton *m_replaceOne, *m_replaceAll;
    QWidget *m_replaceRow;
};

} // namespace wordproc
