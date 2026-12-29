// Theme and colours of the windows.
#pragma once

#include "settings.h"

#include <QPalette>
#include <QString>
#include <QStringList>

namespace wordproc {

class Appearance
{
public:
    // Remembers what the system has chosen; must be made before anything is changed.
    Appearance();

    static QStringList themes();
    // An empty name, or one that does not exist, is the theme of the system. Returns the name that
    // is used, or an empty one.
    QString apply(const QString &theme, Settings::Mode mode);

    static bool isDark();

private:
    QString m_systemTheme;
    QString m_current;
};

} // namespace wordproc
