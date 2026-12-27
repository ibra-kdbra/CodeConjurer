#ifndef ICONS_H
#define ICONS_H

#include <QIcon>
#include <QString>

#define APP_LOGO_ICON (QIcon{ ":/icons/genxpassword.png" })

// The drawings come from icons/draw_icons.py: dark lines for the light theme, light lines for the dark one.
inline QIcon themedIcon(const char *name, bool isThemeDark)
{
    return QIcon{ QStringLiteral(":/icons/%1/%2.svg")
                      .arg(QLatin1String(isThemeDark? "light": "dark"), QLatin1String(name)) };
}

#endif // ICONS_H
