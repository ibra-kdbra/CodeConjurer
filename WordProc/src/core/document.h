// The document: a QTextDocument with its page, its pictures and what is known about its file.
#pragma once

#include "encoding.h"
#include "format.h"

#include <QMarginsF>
#include <QPageSize>
#include <QSizeF>
#include <QTextDocument>
#include <QTextFormat>

#include <memory>

namespace wordproc {

// Lengths in a QTextDocument are pixels of 96 per inch, whatever the screen is.
constexpr double pixelsPerCm = 96 / 2.54;
constexpr double pixelsPerPoint = 96 / 72.0;

struct PageSetup {
    QSizeF paper;          // millimetres, as the page is seen: wider than high for landscape
    QMarginsF margins;     // millimetres
    bool pageNumbers = false;

    // A4, or Letter where that is usual, with margins of 2 cm.
    static PageSetup usual();
    bool isLandscape() const { return paper.width() > paper.height(); }
    // Everything inside of the limits that a page needs to hold any text.
    PageSetup corrected() const;
    bool operator==(const PageSetup &other) const;
    bool operator!=(const PageSetup &other) const { return !(*this == other); }
};

// The most paragraphs that are read, from whatever kind of file.
constexpr int maxParagraphs = 1000 * 1000;
// Qt goes through all items of a list for each new one. This is the sum of what it goes through: enough
// for one list of 20,000 items.
constexpr qint64 maxListSteps = 200 * 1000 * 1000;

// What belongs to the file and not to the text.
struct FileInfo {
    QString path;                    // empty: never saved
    Format format = Format::Odt;
    LineEnd lineEnd = LineEnd::Lf;   // only for plain text and Markdown
    bool byteOrderMark = false;
    QByteArray fingerprint;          // of the content when it was read or written; empty: no file
    QString frontMatter;             // a block of data at the start of a Markdown file
    QStringList lostParts;           // what the file contained and the document does not
    // Notes such a part, which is marked for translation, once.
    void lose(const char *part)
    {
        if (!lostParts.contains(QLatin1String(part)))
            lostParts << QString::fromLatin1(part);
    }
};

class Document : public QTextDocument
{
    Q_OBJECT
public:
    explicit Document(QObject *parent = nullptr);

    FileInfo file;

    const PageSetup &pageSetup() const { return m_page; }
    void setPageSetup(const PageSetup &page);

    // Changed since it was opened or saved. Undoing everything makes it unchanged again.
    bool isChanged() const { return isModified() || m_page != m_savedPage; }
    void setUnchanged();
    // After reading a file: nothing to undo, nothing changed.
    void startEditing();

    // Adds a picture and returns the name for the format of the image. The original bytes are kept,
    // so that saving does not lose quality.
    QString addPicture(const QByteArray &data);
    struct Picture {
        QByteArray data;
        QString type;
        QImage image;
        bool isFile = false; // the name is that of a file beside the document
    };
    // The picture with this name; its data is empty if there is none.
    Picture picture(const QString &name) const;

    // Local files that HTML names are only read from this directory and below it. Without a
    // directory nothing is read.
    void setResourceDirectory(const QString &directory) { m_directory = directory; }
    // How many rules of style sheets in other files are read.
    void setMostStyleRules(int most) { m_mostStyleRules = most; }

    // The same text, page and pictures without a history, for work that must not touch this one;
    // with a selection only this part of the text.
    std::unique_ptr<Document> copy(const QTextCursor *selection = nullptr) const;
    // Inserts the text of another document, with its pictures. The other one is changed by this.
    void insert(QTextCursor &cursor, Document &other);

signals:
    void pageSetupChanged();

protected:
    QVariant loadResource(int type, const QUrl &name) override;

private:
    PageSetup m_page, m_savedPage;
    QString m_directory;
    int m_mostStyleRules = 0;
    QHash<QString, Picture> m_pictures;
    int m_nextPicture = 1;
};

// The font that new documents start with, and that text without a font of its own has.
QFont defaultFont();

// A break inside of a paragraph is U+2028 in the document, a picture is U+FFFC.
QString plainText(const QTextDocument &document);

} // namespace wordproc
