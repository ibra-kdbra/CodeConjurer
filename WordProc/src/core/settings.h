// What the program remembers between two starts.
#pragma once

#include <QByteArray>
#include <QSettings>
#include <QString>
#include <QStringList>

#include <memory>

namespace wordproc {

class Settings
{
public:
    // In the place that the system defines, or in this file.
    Settings();
    explicit Settings(const QString &file);

    // A value that is damaged counts as missing.
    QByteArray geometry() const;
    void setGeometry(const QByteArray &geometry);
    QString language() const; // empty: that of the system
    void setLanguage(const QString &code);
    QString theme() const; // empty: that of the system
    void setTheme(const QString &name);
    enum class Mode { System, Light, Dark };
    Mode mode() const;
    void setMode(Mode mode);

    static constexpr int maxRecent = 10;
    QStringList recentFiles() const;
    void addRecentFile(const QString &path);
    void clearRecentFiles();

    // Writes everything now. False if the settings cannot be stored.
    bool store();
    QString file() const { return m_settings->fileName(); }

private:
    QString text(const char *key) const;
    void set(const char *key, const QVariant &value);

    std::unique_ptr<QSettings> m_settings;
};

} // namespace wordproc
