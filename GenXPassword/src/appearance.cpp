#include "appearance.h"

#include <QApplication>
#include <QFile>
#include <QLibraryInfo>
#include <QTranslator>

#include <array>

namespace {

constexpr std::array<const char *, 5> LANGUAGES{ { "en", "es", "fr", "ja", "ar" } };
constexpr std::array<const char *, 2> THEMES{ { ":/qss/light.css", ":/qss/dark.css" } };

QString qtTranslationsPath()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return QLibraryInfo::path(QLibraryInfo::TranslationsPath);
#else
    return QLibraryInfo::location(QLibraryInfo::TranslationsPath);
#endif
}

} // namespace

int languageCount()
{
    return static_cast<int>(LANGUAGES.size());
}

int themeCount()
{
    return static_cast<int>(THEMES.size());
}

bool loadTextsOfQt(QTranslator &translator, const QString &language, const QString &folder)
{
    for (const char *const name: { "qtbase_", "qt_" })
        if (translator.load(QLatin1String(name) + language, folder))
            return true;
    return false;
}

bool applyLanguage(int index)
{
    static const char *const OURS{ "GenXPasswordTranslator" };
    for (QTranslator *const old: qApp->findChildren<QTranslator *>(OURS, Qt::FindDirectChildrenOnly)) {
        QCoreApplication::removeTranslator(old);
        delete old;
    }
    if (index < 0 || index >= languageCount())
        return false;

    const QString language{ QLatin1String(LANGUAGES[static_cast<std::size_t>(index)]) };
    QApplication::setLayoutDirection(language == QLatin1String("ar")? Qt::RightToLeft: Qt::LeftToRight);
    if (index == 0)
        return true;

    // Standard buttons such as "OK". Not every system has them installed.
    QTranslator *const ofQt{ new QTranslator{ qApp } };
    ofQt->setObjectName(OURS);
    if (loadTextsOfQt(*ofQt, language, qtTranslationsPath())
            // In a bundle on macOS, filled by install_macos.sh.
            || loadTextsOfQt(*ofQt, language, QCoreApplication::applicationDirPath() + "/../Resources/translations"))
        QCoreApplication::installTranslator(ofQt);

    QTranslator *const ofProgram{ new QTranslator{ qApp } };
    ofProgram->setObjectName(OURS);
    return ofProgram->load(":/i18n/" + language + ".qm") && QCoreApplication::installTranslator(ofProgram);
}

bool applyTheme(int index)
{
    if (index < 0 || index >= themeCount())
        return false;
    QFile styleSheet{ QLatin1String(THEMES[static_cast<std::size_t>(index)]) };
    if (!styleSheet.open(QFile::ReadOnly))
        return false;
    qApp->setStyleSheet(QString::fromUtf8(styleSheet.readAll()));
    return true;
}
