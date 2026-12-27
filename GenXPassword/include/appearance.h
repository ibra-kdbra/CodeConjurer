#ifndef APPEARANCE_H
#define APPEARANCE_H

// Languages: 0 English, 1 Spanish, 2 French, 3 Japanese, 4 Arabic. Themes: 0 light, 1 dark.
// These numbers are stored in the settings file.
int languageCount();
int themeCount();

// Loads the translation of the program and of Qt itself. Open windows receive QEvent::LanguageChange.
// False if the translation is missing, the program then stays in English.
bool applyLanguage(int index);

bool applyTheme(int index);

#endif
