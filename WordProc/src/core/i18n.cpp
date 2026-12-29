#include "i18n.h"

#include <QCoreApplication>
#include <QFile>
#include <QLocale>
#include <QXmlStreamReader>

// The resource is in a static library, where nothing else would refer to it. The macro must not be
// used inside of a namespace.
static void initTranslations()
{
    Q_INIT_RESOURCE(translations);
}

namespace wordproc {

QString i18n(const char *text)
{
    return QCoreApplication::translate("WordProc", text);
}

QString i18n(const char *text, int n)
{
    return QCoreApplication::translate("WordProc", text, nullptr, n);
}

QStringList languageCodes()
{
    return {QStringLiteral("en"), QStringLiteral("de"), QStringLiteral("fr"),
            QStringLiteral("it"), QStringLiteral("es"), QStringLiteral("nl")};
}

QString languageName(const QString &code)
{
    static const QHash<QString, QString> names = {
        {QStringLiteral("en"), QStringLiteral("English")},
        {QStringLiteral("de"), QStringLiteral("Deutsch")},
        {QStringLiteral("fr"), QString::fromUtf8("Fran\xc3\xa7""ais")},
        {QStringLiteral("it"), QStringLiteral("Italiano")},
        {QStringLiteral("es"), QString::fromUtf8("Espa\xc3\xb1ol")},
        {QStringLiteral("nl"), QStringLiteral("Nederlands")},
    };
    return names.value(code);
}

QString systemLanguage()
{
    const QStringList wanted = QLocale::system().uiLanguages();
    for (const QString &name : wanted) {
        const QString code = name.left(2).toLower();
        if (languageCodes().contains(code) && (name.size() == 2 || !name[2].isLetter()))
            return code;
    }
    return QStringLiteral("en");
}

Translation::Translation(QObject *parent) : QTranslator(parent)
{
    initTranslations();
    m_language = QStringLiteral("en");
}

bool Translation::load(const QString &code)
{
    QFile file(QStringLiteral(":/translations/%1.ts").arg(code));
    QHash<QString, QStringList> entries;

    if (!languageCodes().contains(code) || !file.open(QIODevice::ReadOnly))
        return false;
    QXmlStreamReader xml(&file);
    QString source;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement)
            continue;
        if (xml.name() == QLatin1String("source")) {
            source = xml.readElementText();
        } else if (xml.name() == QLatin1String("translation")) {
            QStringList forms;
            QString text;
            while (xml.readNext() != QXmlStreamReader::EndElement && !xml.atEnd()) {
                if (xml.isStartElement())
                    forms << xml.readElementText();
                else
                    text += xml.text();
            }
            entries.insert(source, forms.isEmpty() ? QStringList(text) : forms);
        }
    }
    if (xml.hasError())
        return false;
    m_entries = entries;
    m_language = code;
    return true;
}

QString Translation::translate(const char *context, const char *text, const char *, int n) const
{
    if (qstrcmp(context, "WordProc") != 0)
        return QString();
    const auto found = m_entries.constFind(QString::fromUtf8(text));
    if (found == m_entries.constEnd())
        return QString(); // then the English text of the source is used
    // French counts zero as singular, the other languages do not.
    const bool one = n == 1 || (n == 0 && m_language == QLatin1String("fr"));
    return n >= 0 && !one ? found->last() : found->first();
}

} // namespace wordproc
