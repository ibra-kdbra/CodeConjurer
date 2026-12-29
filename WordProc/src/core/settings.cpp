#include "settings.h"

#include "i18n.h"

namespace wordproc {

Settings::Settings()
    : m_settings(new QSettings(QSettings::IniFormat, QSettings::UserScope,
                               QStringLiteral("WordProc"), QStringLiteral("WordProc")))
{
    m_settings->setFallbacksEnabled(false);
}

Settings::Settings(const QString &file) : m_settings(new QSettings(file, QSettings::IniFormat)) {}

QString Settings::text(const char *key) const
{
    const QVariant value = m_settings->value(QLatin1String(key));
    const QString text = value.toString();
    return text.size() < 1000 ? text : QString();
}

// Storing what is stored already would only write the file once more.
void Settings::set(const char *key, const QVariant &value)
{
    if (m_settings->value(QLatin1String(key)) != value)
        m_settings->setValue(QLatin1String(key), value);
}

QByteArray Settings::geometry() const
{
    return m_settings->value(QStringLiteral("window/geometry")).toByteArray();
}

void Settings::setGeometry(const QByteArray &geometry)
{
    set("window/geometry", geometry);
}

QString Settings::language() const
{
    const QString code = text("interface/language");
    return languageCodes().contains(code) ? code : QString();
}

void Settings::setLanguage(const QString &code)
{
    set("interface/language", code);
}

QString Settings::theme() const
{
    return text("interface/theme");
}

void Settings::setTheme(const QString &name)
{
    set("interface/theme", name);
}

Settings::Mode Settings::mode() const
{
    const QString name = text("interface/colours");
    return name == QLatin1String("dark")    ? Mode::Dark
           : name == QLatin1String("light") ? Mode::Light
                                            : Mode::System;
}

void Settings::setMode(Mode mode)
{
    set("interface/colours", mode == Mode::Dark    ? QStringLiteral("dark")
                             : mode == Mode::Light ? QStringLiteral("light")
                                                   : QStringLiteral("system"));
}

QStringList Settings::recentFiles() const
{
    QStringList files = m_settings->value(QStringLiteral("files/recent")).toStringList();
    files.removeAll(QString());
    files.removeDuplicates();
    return files.mid(0, maxRecent);
}

void Settings::addRecentFile(const QString &path)
{
    QStringList files = recentFiles();
    files.removeAll(path);
    files.prepend(path);
    set("files/recent", QStringList(files.mid(0, maxRecent)));
}

void Settings::clearRecentFiles()
{
    m_settings->remove(QStringLiteral("files/recent"));
}

bool Settings::store()
{
    m_settings->sync();
    return m_settings->status() != QSettings::AccessError;
}

} // namespace wordproc
