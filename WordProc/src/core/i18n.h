// The languages of the interface. The texts in the source are English; the files in translations/
// are part of the program, so that no other file has to be found when it runs.
#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QTranslator>

namespace wordproc {

// The text in the language of the interface.
QString i18n(const char *text);
// The same for a number: %n in the text is replaced, and the language chooses the form.
QString i18n(const char *text, int n);

// The codes of all languages: en de fr it es nl.
QStringList languageCodes();
// The name of a language in this language.
QString languageName(const QString &code);
// The language of the system if it is one of ours, otherwise English.
QString systemLanguage();

class Translation : public QTranslator
{
    Q_OBJECT
public:
    explicit Translation(QObject *parent = nullptr);

    // False for a language that does not exist; then nothing changes.
    bool load(const QString &code);
    QString language() const { return m_language; }

    bool isEmpty() const override { return false; }
    QString translate(const char *context, const char *text, const char *remark,
                      int n) const override;

    // For the tests: all texts of the file, each with its forms.
    const QHash<QString, QStringList> &entries() const { return m_entries; }

private:
    QString m_language;
    QHash<QString, QStringList> m_entries;
};

} // namespace wordproc
