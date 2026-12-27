#ifndef APPEARANCE_H
#define APPEARANCE_H

#include <QtGlobal>

QT_BEGIN_NAMESPACE
class QString;
class QTranslator;
QT_END_NAMESPACE

// Languages: 0 English, 1 Spanish, 2 French, 3 Japanese, 4 Arabic. Themes: 0 light, 1 dark.
// These numbers are stored in the settings file.
int languageCount();
int themeCount();

// Loads the translation of the program and of Qt itself. Open windows receive QEvent::LanguageChange.
// False if the translation is missing, the program then stays in English.
bool applyLanguage(int index);

// Reads the texts of Qt from the folder: qtbase_fr.qm as in an installed Qt, or qt_fr.qm, the single file with all parts
// of Qt that windeployqt puts next to a program.
bool loadTextsOfQt(QTranslator &translator, const QString &language, const QString &folder);

bool applyTheme(int index);

#endif
