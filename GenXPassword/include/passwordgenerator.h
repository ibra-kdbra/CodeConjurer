#ifndef PASSWORDGENERATOR_H
#define PASSWORDGENERATOR_H

#include "clipboardguard.h"
#include "password.h"
#include "window.h"

#include <QTimer>

QT_BEGIN_NAMESPACE
class QLineEdit;
class QProgressBar;
class QSlider;
class QSpinBox;
class QStackedWidget;
QT_END_NAMESPACE
class SwitchButton;

class PasswordGenerator final: public Window
{
    Q_OBJECT
public:
    explicit PasswordGenerator(const Settings &settings, const QString &settingsFileName, bool useTray,
                               QWidget *const parent = nullptr);
    virtual ~PasswordGenerator() = default;

protected:
    virtual void retranslateUi() override;
    virtual bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void createWidgets();
    void configureWidgets();
    void createUi();
    void connectSignals();

    void updateTexts();
    void updateAllIcons();
    void updateMode();
    void updateHeight();
    // Shows how strong the next password would be, or why there cannot be one.
    void updateStrength();
    void showStrength(double bits, bool ofShownPassword);
    void showMessage(const QString &text, bool isError);

    genx::PasswordPolicy policy() const;
    bool isPassphrase() const;
    static QString explain(const genx::PolicyError &error);

    // False if there is none, the reason is shown.
    bool generatePassword();
    void updateEchoMode();
    // False if there is nothing to copy.
    bool copyPasswordToClipboard();
    void cutPasswordToClipboard();
    void storeSettings();

    QLineEdit *passwordLineEdit,
        *addCharsLineEdit, *removeCharLineEdit, *separatorLineEdit;
    QToolButton *newPasswordButton, *showPasswordButton, *copyToClipBoardButton;
    QProgressBar *strengthBar;
    QLabel *strengthLabel, *addLabel, *removeLabel, *separatorLabel, *wordListLabel;
    QSlider *passwordLengthSlider;
    QSpinBox *passwordLengthSpinBox;
    SwitchButton *numericSwitch, *symbolsSwitch,
        *lowercaseSwitch, *uppercaseSwitch,
        *ambiguousSwitch, *passphraseSwitch;
    QStackedWidget *optionPages;

    ClipboardGuard clipboardGuard;
    // Turns a passing message back into the strength and the check mark back into the copy icon.
    QTimer messageTimer;
    bool justCopied{ false };
    // Strength of the password on display, below 0 if there is none or the settings have changed since.
    double shownBits{ -1.0 };
};
#endif
