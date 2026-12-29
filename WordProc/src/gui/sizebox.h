// The field for the size of the text. It shows sizes and never sets one by itself: a value is only
// used after Enter, after leaving the field, or with the arrows.
#pragma once

#include <QAbstractSpinBox>

namespace wordproc {

// Where the arrows start if there are different sizes.
constexpr double defaultSizeForSteps = 12;

class SizeBox : public QAbstractSpinBox
{
    Q_OBJECT
public:
    explicit SizeBox(QWidget *parent = nullptr);

    // 0 shows an empty field: there are different sizes.
    void setSize(double size);
    double size() const { return m_size; }

    void stepBy(int steps) override;
    QValidator::State validate(QString &text, int &position) const override;
    QSize sizeHint() const override;

signals:
    void chosen(double size);
    void refused();
    // Enter or Escape: the text should get the focus back.
    void finished();

protected:
    StepEnabled stepEnabled() const override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    bool takeText();
    void show();

    double m_size = 0;
};

} // namespace wordproc
