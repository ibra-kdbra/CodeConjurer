#include "settings.h"
#include "appearance.h"
#include "password.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace {

int number(const QSettings &file, const char *const key, int least, int most, int standard)
{
    bool ok{ false };
    const int value{ file.value(QStringLiteral("Settings/") + QLatin1String(key)).toInt(&ok) };
    return ok && value >= least && value <= most? value: standard;
}

bool flag(const QSettings &file, const char *const key, bool standard)
{
    const QString value{ file.value(QStringLiteral("Settings/") + QLatin1String(key)).toString().trimmed().toLower() };
    if (value == QLatin1String("true") || value == QLatin1String("1"))
        return true;
    if (value == QLatin1String("false") || value == QLatin1String("0"))
        return false;
    return standard;
}

QString text(const QSettings &file, const char *const key, const QString &standard)
{
    const QVariant value{ file.value(QStringLiteral("Settings/") + QLatin1String(key)) };
    // An unquoted comma in a hand-written file makes a list.
    return value.isValid()? value.toStringList().join(QLatin1Char(',')): standard;
}

QString portableFileName()
{
    return QCoreApplication::applicationDirPath() + "/config/Settings.ini";
}

} // namespace

Settings Settings::load(const QString &fileName)
{
    QSettings file{ fileName, QSettings::IniFormat };
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    // Qt 6 writes UTF-8 and so does a text editor, but Qt 5 takes the file for Latin-1. Not used in save(): there Qt 5
    // would encode the two halves of an emoji on their own. Without it, it writes \x escapes, which every version reads.
    file.setIniCodec("UTF-8");
#endif
    const Settings standard;
    Settings s;
    s.indexLanguage = number(file, "IndexLanguage", 0, languageCount() - 1, standard.indexLanguage);
    s.indexTheme = number(file, "IndexTheme", 0, themeCount() - 1, standard.indexTheme);
    s.customTitleBar = flag(file, "CustomTitleBar", standard.customTitleBar);
    s.hidePassword = flag(file, "HidePassword", standard.hidePassword);
    s.length = number(file, "Length", genx::MIN_LENGTH, genx::MAX_LENGTH, standard.length);
    s.numeric = flag(file, "Numeric", standard.numeric);
    s.symbols = flag(file, "Symbols", standard.symbols);
    s.lowercase = flag(file, "Lowercase", standard.lowercase);
    s.uppercase = flag(file, "Uppercase", standard.uppercase);
    s.avoidAmbiguous = flag(file, "AvoidAmbiguous", standard.avoidAmbiguous);
    s.add = text(file, "Add", standard.add);
    s.remove = text(file, "Remove", standard.remove);
    s.passphrase = flag(file, "Passphrase", standard.passphrase);
    s.words = number(file, "Words", 1, MAX_GUI_WORDS, standard.words);
    s.separator = text(file, "Separator", standard.separator);
    s.clipboardSeconds = number(file, "ClipboardSeconds", 0, 3600, standard.clipboardSeconds);
    return s;
}

bool Settings::save(const QString &fileName) const
{
    if (!QDir{ }.mkpath(QFileInfo{ fileName }.absolutePath()))
        return false;
    QSettings file{ fileName, QSettings::IniFormat };
    file.setValue("Settings/IndexLanguage", indexLanguage);
    file.setValue("Settings/IndexTheme", indexTheme);
    file.setValue("Settings/CustomTitleBar", customTitleBar);
    file.setValue("Settings/HidePassword", hidePassword);
    file.setValue("Settings/Length", length);
    file.setValue("Settings/Numeric", numeric);
    file.setValue("Settings/Symbols", symbols);
    file.setValue("Settings/Lowercase", lowercase);
    file.setValue("Settings/Uppercase", uppercase);
    file.setValue("Settings/AvoidAmbiguous", avoidAmbiguous);
    file.setValue("Settings/Add", add);
    file.setValue("Settings/Remove", remove);
    file.setValue("Settings/Passphrase", passphrase);
    file.setValue("Settings/Words", words);
    file.setValue("Settings/Separator", separator);
    file.setValue("Settings/ClipboardSeconds", clipboardSeconds);
    file.sync();
    return file.status() == QSettings::NoError;
}

QString Settings::defaultFileName()
{
    const QFileInfo portable{ portableFileName() };
    if (portable.isFile() && portable.isWritable())
        return portable.filePath();
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/Settings.ini";
}

Settings Settings::loadDefault()
{
    const QString fileName{ defaultFileName() };
    return load(QFileInfo::exists(fileName)? fileName: portableFileName());
}
