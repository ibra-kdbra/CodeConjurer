#include "passwordgenerator.h"
#include "switchbutton.h"
#include "icons.h"
#include "passphrase.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QProgressBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QToolButton>

#include <algorithm>
#include <cmath>

namespace {

// The bar is full at 128 bits, the usual yardstick for "cannot be guessed".
constexpr int FULL_BAR_BITS{ 128 };

std::u32string toCharacters(const QString &text)
{
    std::u32string characters;
    for (const uint codePoint: text.toUcs4())
        characters.push_back(static_cast<char32_t>(codePoint));
    return characters;
}

} // namespace

PasswordGenerator::PasswordGenerator(const Settings &settings, const QString &settingsFileName, bool useTray,
                                     QWidget *const parent)
    : Window{ settings, settingsFileName, useTray, parent }
{
    messageTimer.setSingleShot(true);

    createWidgets();
    configureWidgets();
    createUi();
    updateTexts();
    updateAllIcons();
    updateMode();
    updateHeight();
    connectSignals();
}

void PasswordGenerator::createWidgets()
{
    passwordLineEdit = new QLineEdit;
    newPasswordButton = new QToolButton;
    showPasswordButton = new QToolButton;
    copyToClipBoardButton = new QToolButton;

    strengthBar = new QProgressBar;
    strengthLabel = new QLabel;

    passwordLengthSlider = new QSlider(Qt::Horizontal);
    passwordLengthSpinBox = new QSpinBox;

    numericSwitch = new SwitchButton;
    symbolsSwitch = new SwitchButton;
    lowercaseSwitch = new SwitchButton;
    uppercaseSwitch = new SwitchButton;
    ambiguousSwitch = new SwitchButton;
    passphraseSwitch = new SwitchButton;

    addLabel = new QLabel;
    removeLabel = new QLabel;
    addCharsLineEdit = new QLineEdit;
    removeCharLineEdit = new QLineEdit;

    separatorLabel = new QLabel;
    separatorLineEdit = new QLineEdit;
    wordListLabel = new QLabel;

    optionPages = new QStackedWidget;
}

void PasswordGenerator::configureWidgets()
{
    passwordLineEdit->setObjectName("password");
    passwordLineEdit->setReadOnly(true);
    passwordLineEdit->setFocusPolicy(Qt::FocusPolicy::NoFocus);
    // The menu that Qt offers for text fields would copy the password past the clipboard guard, and it would stay there.
    passwordLineEdit->setContextMenuPolicy(Qt::ActionsContextMenu);
    passwordLineEdit->addActions(passwordActions());

    newPasswordButton->setObjectName("generate");
    newPasswordButton->setAutoRaise(true);

    showPasswordButton->setObjectName("show");
    showPasswordButton->setAutoRaise(true);
    showPasswordButton->setCheckable(true);
    showPasswordButton->setChecked(settings.hidePassword);

    copyToClipBoardButton->setObjectName("copy");
    copyToClipBoardButton->setAutoRaise(true);

    strengthBar->setObjectName("strengthBar");
    strengthBar->setRange(0, FULL_BAR_BITS);
    strengthBar->setTextVisible(false);
    strengthBar->setFixedHeight(6);
    strengthLabel->setObjectName("strength");
    strengthLabel->setAlignment(Qt::AlignCenter);
    strengthLabel->setWordWrap(true);

    passwordLengthSlider->setObjectName("lengthSlider");
    passwordLengthSpinBox->setObjectName("length");

    numericSwitch->setObjectName("numeric");
    numericSwitch->setChecked(settings.numeric);
    symbolsSwitch->setObjectName("symbols");
    symbolsSwitch->setChecked(settings.symbols);
    lowercaseSwitch->setObjectName("lowercase");
    lowercaseSwitch->setChecked(settings.lowercase);
    uppercaseSwitch->setObjectName("uppercase");
    uppercaseSwitch->setChecked(settings.uppercase);
    ambiguousSwitch->setObjectName("avoidAmbiguous");
    ambiguousSwitch->setChecked(settings.avoidAmbiguous);
    passphraseSwitch->setObjectName("passphrase");
    passphraseSwitch->setChecked(settings.passphrase);
    for (SwitchButton *const button: { numericSwitch, symbolsSwitch, lowercaseSwitch, uppercaseSwitch,
                                       ambiguousSwitch, passphraseSwitch })
        button->setLayoutDirection(Qt::RightToLeft);

    addLabel->setAlignment(Qt::AlignCenter);
    removeLabel->setAlignment(Qt::AlignCenter);
    addCharsLineEdit->setObjectName("add");
    addCharsLineEdit->setText(settings.add);
    removeCharLineEdit->setObjectName("remove");
    removeCharLineEdit->setText(settings.remove);

    separatorLabel->setAlignment(Qt::AlignCenter);
    separatorLineEdit->setObjectName("separator");
    separatorLineEdit->setText(settings.separator);
    separatorLineEdit->setMaxLength(static_cast<int>(genx::MAX_SEPARATOR_BYTES / 4));
    wordListLabel->setAlignment(Qt::AlignCenter);
    wordListLabel->setWordWrap(true);

    for (QLineEdit *const edit: { addCharsLineEdit, removeCharLineEdit, separatorLineEdit })
        edit->installEventFilter(this);
    passwordLengthSpinBox->installEventFilter(this);
}

// A text field takes Ctrl+C and Ctrl+X for itself even if nothing is selected in it, and then nothing would happen.
// Without a selection they mean the password, as everywhere else in the window.
bool PasswordGenerator::eventFilter(QObject *const watched, QEvent *const event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        const QKeyEvent *const key{ static_cast<QKeyEvent *>(event) };
        const QLineEdit *edit{ qobject_cast<QLineEdit *>(watched) };
        if (edit == nullptr)
            edit = watched->findChild<QLineEdit *>();
        if ((key->matches(QKeySequence::Copy) || key->matches(QKeySequence::Cut))
                && edit != nullptr && !edit->hasSelectedText()) {
            event->ignore();
            return true;
        }
    }
    return Window::eventFilter(watched, event);
}

void PasswordGenerator::createUi()
{
    QHBoxLayout *const passwordRow{ new QHBoxLayout };
    passwordRow->addWidget(passwordLineEdit);
    passwordRow->addWidget(newPasswordButton);
    passwordRow->addWidget(showPasswordButton);
    passwordRow->addWidget(copyToClipBoardButton);

    QHBoxLayout *const lengthRow{ new QHBoxLayout };
    lengthRow->addWidget(passwordLengthSlider);
    lengthRow->addWidget(passwordLengthSpinBox);

    QWidget *const characterPage{ new QWidget };
    QGridLayout *const characterLayout{ new QGridLayout{ characterPage } };
    characterLayout->setContentsMargins(0, 0, 0, 0);
    characterLayout->addWidget(numericSwitch, 0, 0, Qt::AlignCenter);
    characterLayout->addWidget(symbolsSwitch, 0, 1, Qt::AlignCenter);
    characterLayout->addWidget(lowercaseSwitch, 1, 0, Qt::AlignCenter);
    characterLayout->addWidget(uppercaseSwitch, 1, 1, Qt::AlignCenter);
    characterLayout->addWidget(ambiguousSwitch, 2, 0, 1, 2, Qt::AlignCenter);
    characterLayout->addWidget(addLabel, 3, 0);
    characterLayout->addWidget(removeLabel, 3, 1);
    characterLayout->addWidget(addCharsLineEdit, 4, 0);
    characterLayout->addWidget(removeCharLineEdit, 4, 1);

    QWidget *const wordPage{ new QWidget };
    QVBoxLayout *const wordLayout{ new QVBoxLayout{ wordPage } };
    wordLayout->setContentsMargins(0, 0, 0, 0);
    wordLayout->addWidget(separatorLabel);
    wordLayout->addWidget(separatorLineEdit);
    wordLayout->addWidget(wordListLabel);
    wordLayout->addStretch();

    optionPages->addWidget(characterPage);
    optionPages->addWidget(wordPage);

    QWidget *const mainWidget{ new QWidget };
    QVBoxLayout *const mainLayout{ new QVBoxLayout{ mainWidget } };
    mainLayout->addWidget(getTitleWidget());
    mainLayout->addLayout(passwordRow);
    mainLayout->addWidget(strengthBar);
    mainLayout->addWidget(strengthLabel);
    mainLayout->addLayout(lengthRow);
    mainLayout->addWidget(passphraseSwitch, 0, Qt::AlignCenter);
    mainLayout->addWidget(optionPages);
    setCentralWidget(mainWidget);

    // Not one of the text fields: they would take the shortcuts for cut and copy.
    newPasswordButton->setFocusPolicy(Qt::StrongFocus);
    newPasswordButton->setFocus();
}

void PasswordGenerator::retranslateUi()
{
    Window::retranslateUi();
    updateTexts();
    updateStrength();
    updateHeight();
}

void PasswordGenerator::updateTexts()
{
    passwordLineEdit->setPlaceholderText(tr("Your password will be generated here"));
    newPasswordButton->setToolTip(tr("Generate a new password"));
    copyToClipBoardButton->setToolTip(tr("Copy the password to the clipboard"));
    updateEchoMode();

    numericSwitch->setText(tr("Numeric characters"));
    numericSwitch->setToolTip(tr("Contain the numbers: 0-9"));
    symbolsSwitch->setText(tr("Symbols characters"));
    symbolsSwitch->setToolTip(tr("Contain special symbols:\n!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"));
    lowercaseSwitch->setText(tr("Lowercase letters"));
    lowercaseSwitch->setToolTip(tr("Contain lowercase letters: a-z"));
    uppercaseSwitch->setText(tr("Uppercase letters"));
    uppercaseSwitch->setToolTip(tr("Contain uppercase letters: A-Z"));
    ambiguousSwitch->setText(tr("Avoid look-alikes"));
    ambiguousSwitch->setToolTip(tr("Leave out characters that are easily confused:\n%1")
                                    .arg("0Oo  1Il|  2Z  5S  8B  ' ` \""));
    passphraseSwitch->setText(tr("Words instead of characters"));
    passphraseSwitch->setToolTip(tr("Make a passphrase out of random English words"));

    addLabel->setText(tr("Add"));
    removeLabel->setText(tr("Remove"));
    addCharsLineEdit->setPlaceholderText(tr("Characters to add"));
    removeCharLineEdit->setPlaceholderText(tr("Characters to remove"));

    separatorLabel->setText(tr("Between the words"));
    separatorLineEdit->setPlaceholderText(tr("Nothing"));
    wordListLabel->setText(tr("Picked from the %1 words of the built-in list")
                               .arg(QLocale{ }.toString(static_cast<int>(genx::WordList::builtIn().size()))));

    passwordLengthSpinBox->setToolTip(isPassphrase()? tr("Number of words"): tr("Number of characters"));
    passwordLengthSlider->setToolTip(passwordLengthSpinBox->toolTip());
}

void PasswordGenerator::updateAllIcons()
{
    const bool dark{ isThemeDark() };
    newPasswordButton->setIcon(themedIcon("refresh", dark));
    showPasswordButton->setIcon(showPasswordButton->isChecked()? themedIcon("eye_closed", dark)
                                                               : themedIcon("eye", dark));
    copyToClipBoardButton->setIcon(justCopied? themedIcon("done", dark): themedIcon("copy", dark));

    for (SwitchButton *const button: { numericSwitch, symbolsSwitch, lowercaseSwitch, uppercaseSwitch,
                                       ambiguousSwitch, passphraseSwitch }) {
        if (dark)
            button->setThemeDark();
        else
            button->setThemeLight();
    }
}

void PasswordGenerator::connectSignals()
{
    connect(this, &Window::themeChanged, this, &PasswordGenerator::updateAllIcons);
    connect(this, &Window::newPasswordRequested, this, [this] { generatePassword(); });
    connect(this, &Window::copyPasswordRequested, this, [this] { copyPasswordToClipboard(); });
    connect(this, &Window::cutPasswordRequested, this, &PasswordGenerator::cutPasswordToClipboard);
    connect(this, &Window::newAndCopyPasswordRequested, this, [this] {
        // On failure the old password must not be handed out as a new one.
        if (generatePassword() && copyPasswordToClipboard())
            notify(tr("A new password is on the clipboard."));
        else
            notify(strengthLabel->text());
    });
    connect(this, &Window::aboutToSaveSettings, this, &PasswordGenerator::storeSettings);
    connect(this, &Window::aboutToQuit, &clipboardGuard, &ClipboardGuard::clearIfOurs);

    connect(newPasswordButton, &QToolButton::clicked, this, [this] { generatePassword(); });
    connect(showPasswordButton, &QToolButton::clicked, this, &PasswordGenerator::updateEchoMode);
    connect(copyToClipBoardButton, &QToolButton::clicked, this, [this] { copyPasswordToClipboard(); });
    // On X11, text selected with the mouse goes to a second clipboard, the primary selection, at once. The clipboard
    // guard does not know that one, so the password would stay there.
    connect(passwordLineEdit, &QLineEdit::selectionChanged, passwordLineEdit, &QLineEdit::deselect);
    connect(&messageTimer, &QTimer::timeout, this, [this] {
        justCopied = false;
        updateAllIcons();
        updateStrength();
    });
    connect(&clipboardGuard, &ClipboardGuard::cleared, this, [this] {
        showMessage(tr("The password has been removed from the clipboard."), false);
        messageTimer.start(3000);
    });

    const auto settingChanged{ [this] {
        shownBits = -1.0;
        updateStrength();
    } };
    connect(passwordLengthSlider, &QSlider::valueChanged, passwordLengthSpinBox, &QSpinBox::setValue);
    connect(passwordLengthSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this, settingChanged] (int value) {
                passwordLengthSlider->setValue(value);
                (isPassphrase()? settings.words: settings.length) = value;
                settingChanged();
            });
    connect(passphraseSwitch, &SwitchButton::stateChanged, this, [this] {
        shownBits = -1.0;
        updateMode();
    });
    for (const SwitchButton *const button: { numericSwitch, symbolsSwitch, lowercaseSwitch, uppercaseSwitch,
                                             ambiguousSwitch })
        connect(button, &SwitchButton::stateChanged, this, settingChanged);
    for (const QLineEdit *const edit: { addCharsLineEdit, removeCharLineEdit, separatorLineEdit })
        connect(edit, &QLineEdit::textChanged, this, settingChanged);
}

bool PasswordGenerator::isPassphrase() const
{
    return passphraseSwitch->isChecked();
}

void PasswordGenerator::updateMode()
{
    {
        // The same controls hold the number of characters or of words, each with its own range.
        const QSignalBlocker blockSlider{ passwordLengthSlider }, blockSpinBox{ passwordLengthSpinBox };
        const int least{ isPassphrase()? 1: static_cast<int>(genx::MIN_LENGTH) };
        const int most{ isPassphrase()? static_cast<int>(Settings::MAX_GUI_WORDS): static_cast<int>(genx::MAX_LENGTH) };
        const int value{ isPassphrase()? settings.words: settings.length };
        passwordLengthSlider->setRange(least, most);
        passwordLengthSlider->setValue(value);
        passwordLengthSpinBox->setRange(least, most);
        passwordLengthSpinBox->setValue(value);
    }
    optionPages->setCurrentIndex(isPassphrase()? 1: 0);
    updateTexts();
    updateStrength();
}

void PasswordGenerator::updateHeight()
{
    // The window only grows sideways. Leaves room for two lines, so that a longer message does not move everything.
    strengthLabel->setMinimumHeight(2 * strengthLabel->fontMetrics().lineSpacing());
    setFixedHeight(sizeHint().height());
}

genx::PasswordPolicy PasswordGenerator::policy() const
{
    genx::PasswordPolicy policy;
    policy.length = static_cast<std::size_t>(passwordLengthSpinBox->value());
    policy[genx::CharClass::Digits] = numericSwitch->isChecked();
    policy[genx::CharClass::Symbols] = symbolsSwitch->isChecked();
    policy[genx::CharClass::Lowercase] = lowercaseSwitch->isChecked();
    policy[genx::CharClass::Uppercase] = uppercaseSwitch->isChecked();
    policy.avoidAmbiguous = ambiguousSwitch->isChecked();
    policy.add = toCharacters(addCharsLineEdit->text());
    policy.remove = toCharacters(removeCharLineEdit->text());
    return policy;
}

QString PasswordGenerator::explain(const genx::PolicyError &error)
{
    using Reason = genx::PolicyError::Reason;
    switch (error.reason) {
    case Reason::NoCharacters:
        return tr("No characters have been selected for the password. \nPlease select at least one character.");
    case Reason::ClassEmptied:
        switch (error.characterClass) {
        case genx::CharClass::Digits:
            return tr("All numbers are removed. Turn off \"%1\".").arg(tr("Numeric characters"));
        case genx::CharClass::Symbols:
            return tr("All symbols are removed. Turn off \"%1\".").arg(tr("Symbols characters"));
        case genx::CharClass::Lowercase:
            return tr("All lowercase letters are removed. Turn off \"%1\".").arg(tr("Lowercase letters"));
        case genx::CharClass::Uppercase:
            return tr("All uppercase letters are removed. Turn off \"%1\".").arg(tr("Uppercase letters"));
        }
        break;
    case Reason::TooShortForClasses:
        return tr("Too short to contain each of the %1 selected kinds of characters.").arg(error.amount);
    case Reason::UnusableCharacter:
        return tr("The character %1 is invisible or merges with its neighbour and cannot be added.")
            .arg(QString::asprintf("U+%04X", static_cast<unsigned>(error.character)));
    case Reason::BadSeparator:
        return tr("The text between the words contains a character that cannot be used.");
    case Reason::LengthOutOfRange:
    case Reason::NoWords:
    case Reason::WordCountOutOfRange:
        // The controls do not allow these.
        break;
    }
    return QString::fromUtf8(error.what());
}

void PasswordGenerator::updateStrength()
{
    if (shownBits >= 0.0) {
        showStrength(shownBits, true);
        return;
    }
    try {
        if (isPassphrase()) {
            const genx::PassphraseSampler sampler{ genx::WordList::builtIn(),
                                                   { static_cast<std::size_t>(passwordLengthSpinBox->value()),
                                                     separatorLineEdit->text().toStdString() } };
            showStrength(sampler.entropyBits(), false);
        } else {
            showStrength(genx::PasswordSampler{ policy() }.entropyBits(), false);
        }
    } catch (const genx::PolicyError &error) {
        showMessage(explain(error), true);
        strengthBar->setValue(0);
    }
}

void PasswordGenerator::showStrength(double bits, bool ofShownPassword)
{
    const genx::Strength strength{ genx::strengthOf(bits) };
    const QString name{ strength == genx::Strength::Weak? tr("weak")
                        : strength == genx::Strength::Fair? tr("fair")
                        : strength == genx::Strength::Strong? tr("strong")
                        : tr("very strong") };
    // Rounded down, never promise more than there is.
    const QString number{ QLocale{ }.toString(std::floor(bits * 10.0 + 1e-6) / 10.0, 'f', 1) };
    showMessage((ofShownPassword? tr("This password: %1 bits, %2"): tr("Next password: %1 bits, %2"))
                    .arg(number, name), false);

    strengthBar->setValue(static_cast<int>(std::min(bits, static_cast<double>(FULL_BAR_BITS))));
    // Read by the style sheets.
    strengthBar->setProperty("strength", static_cast<int>(strength));
    strengthBar->style()->unpolish(strengthBar);
    strengthBar->style()->polish(strengthBar);
}

void PasswordGenerator::showMessage(const QString &text, bool isError)
{
    strengthLabel->setText(text);
    if (strengthLabel->property("error").toBool() != isError) {
        strengthLabel->setProperty("error", isError);
        strengthLabel->style()->unpolish(strengthLabel);
        strengthLabel->style()->polish(strengthLabel);
    }
}

bool PasswordGenerator::generatePassword()
{
    try {
        genx::SystemRandom system;
        genx::UniformSampler random{ system };
        genx::SecretString password;
        double bits{ 0.0 };
        if (isPassphrase()) {
            const genx::PassphraseSampler sampler{ genx::WordList::builtIn(),
                                                   { static_cast<std::size_t>(passwordLengthSpinBox->value()),
                                                     separatorLineEdit->text().toStdString() } };
            password = sampler.generate(random);
            bits = sampler.entropyBits();
        } else {
            const genx::PasswordSampler sampler{ policy() };
            password = sampler.generate(random);
            bits = sampler.entropyBits();
        }
        passwordLineEdit->setText(QString::fromUtf8(password.view().data(), static_cast<int>(password.size())));
        passwordLineEdit->setCursorPosition(0);
        // A text field that keeps the focus would use Ctrl+C and Ctrl+X for its own text instead of the new password.
        newPasswordButton->setFocus();
        shownBits = bits;
        messageTimer.stop();
        justCopied = false;
        updateAllIcons();
        updateStrength();
        return true;
    } catch (const genx::PolicyError &error) {
        showMessage(explain(error), true);
    } catch (const genx::RandomError &error) {
        // Without good randomness there is no password at all, not a worse one.
        passwordLineEdit->clear();
        shownBits = -1.0;
        // Otherwise the end of a passing message would replace this one.
        messageTimer.stop();
        justCopied = false;
        updateAllIcons();
        showMessage(tr("No password could be generated: %1").arg(QString::fromUtf8(error.what())), true);
    }
    return false;
}

void PasswordGenerator::updateEchoMode()
{
    const bool hidden{ showPasswordButton->isChecked() };
    passwordLineEdit->setEchoMode(hidden? QLineEdit::Password: QLineEdit::Normal);
    // Says what a click does.
    showPasswordButton->setToolTip(hidden? tr("Show Password"): tr("Hide Password"));
    updateAllIcons();
}

bool PasswordGenerator::copyPasswordToClipboard()
{
    const QString password{ passwordLineEdit->text() };
    if (password.isEmpty())
        return false;
    clipboardGuard.copy(password, settings.clipboardSeconds * 1000);
    showMessage(settings.clipboardSeconds > 0
                    ? tr("Copied. The clipboard will be cleared in %1 seconds.").arg(settings.clipboardSeconds)
                    : tr("Copied."), false);
    justCopied = true;
    messageTimer.start(2000);
    updateAllIcons();
    return true;
}

void PasswordGenerator::cutPasswordToClipboard()
{
    if (copyPasswordToClipboard()) {
        passwordLineEdit->clear();
        shownBits = -1.0;
    }
}

void PasswordGenerator::storeSettings()
{
    // The length and the number of words are kept up to date in settings.
    settings.hidePassword = showPasswordButton->isChecked();
    settings.numeric = numericSwitch->isChecked();
    settings.symbols = symbolsSwitch->isChecked();
    settings.lowercase = lowercaseSwitch->isChecked();
    settings.uppercase = uppercaseSwitch->isChecked();
    settings.avoidAmbiguous = ambiguousSwitch->isChecked();
    settings.add = addCharsLineEdit->text();
    settings.remove = removeCharLineEdit->text();
    settings.passphrase = passphraseSwitch->isChecked();
    settings.separator = separatorLineEdit->text();
}
