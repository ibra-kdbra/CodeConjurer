#ifndef SETTINGS_H
#define SETTINGS_H

#include <QString>

// Everything the program remembers. Never the password.
struct Settings
{
    enum { MAX_GUI_WORDS = 20 };

    int indexLanguage{ 0 }, indexTheme{ 0 };
    bool customTitleBar{ true }, hidePassword{ true };
    bool numeric{ true }, symbols{ true }, lowercase{ true }, uppercase{ true };
    bool avoidAmbiguous{ false };
    int length{ 32 };
    QString add, remove;
    bool passphrase{ false };
    int words{ 7 };
    QString separator{ "-" };
    // 0: leave the clipboard alone
    int clipboardSeconds{ 30 };

    // Missing, unreadable and out of range values keep the defaults above.
    static Settings load(const QString &fileName);
    // False if the file cannot be written.
    bool save(const QString &fileName) const;

    // <folder of the program>/config/Settings.ini if it is there and writable (portable use, and where older versions
    // kept it), the configuration folder of the user otherwise.
    static QString defaultFileName();
    // Settings of defaultFileName(). If it does not exist yet, starts from a read-only file next to the program.
    static Settings loadDefault();
};

#endif
