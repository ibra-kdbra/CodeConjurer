#include "document.h"

#include "picture.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocumentFragment>
#include <QTextFrame>
#include <QUrl>
#include <QtMath>

namespace wordproc {

namespace {

bool nearly(double a, double b)
{
    return qAbs(a - b) < 0.05;
}

} // namespace

PageSetup PageSetup::usual()
{
    const bool letter = QLocale().measurementSystem() == QLocale::ImperialUSSystem;
    PageSetup page;
    page.paper = QPageSize(letter ? QPageSize::Letter : QPageSize::A4).size(QPageSize::Millimeter);
    page.margins = QMarginsF(20, 20, 20, 20);
    return page;
}

PageSetup PageSetup::corrected() const
{
    // At least 2 cm of the width and of the height stay for the text.
    PageSetup page = *this;
    const auto fit = [](double &a, double &b, double length) {
        const double most = length - 20;
        a = qBound(0.0, a, most);
        b = qBound(0.0, b, most - a);
    };
    if (!(page.paper.width() > 0) || !(page.paper.height() > 0))
        page.paper = usual().paper;
    page.paper = QSizeF(qBound(50.0, page.paper.width(), 2000.0),
                        qBound(50.0, page.paper.height(), 2000.0));
    double left = page.margins.left(), right = page.margins.right();
    double top = page.margins.top(), bottom = page.margins.bottom();
    for (double *m : {&left, &right, &top, &bottom})
        if (!qIsFinite(*m))
            *m = 20;
    fit(left, right, page.paper.width());
    fit(top, bottom, page.paper.height());
    page.margins = QMarginsF(left, top, right, bottom);
    return page;
}

bool PageSetup::operator==(const PageSetup &other) const
{
    return nearly(paper.width(), other.paper.width()) &&
           nearly(paper.height(), other.paper.height()) &&
           nearly(margins.left(), other.margins.left()) &&
           nearly(margins.right(), other.margins.right()) &&
           nearly(margins.top(), other.margins.top()) &&
           nearly(margins.bottom(), other.margins.bottom()) && pageNumbers == other.pageNumbers;
}

QFont defaultFont()
{
    // The names are resolved by the system; a font that does not exist is replaced by a similar one.
    QFont font(QStringLiteral("DejaVu Sans"));
    font.setStyleHint(QFont::SansSerif);
    font.setPointSizeF(12);
    return font;
}

Document::Document(QObject *parent) : QTextDocument(parent)
{
    setDefaultFont(wordproc::defaultFont());
    setDocumentMargin(16);
    m_page = m_savedPage = PageSetup::usual();
}

void Document::setPageSetup(const PageSetup &page)
{
    const PageSetup corrected = page.corrected();
    if (corrected == m_page)
        return;
    m_page = corrected;
    emit pageSetupChanged();
}

void Document::setUnchanged()
{
    m_savedPage = m_page;
    setModified(false);
}

void Document::startEditing()
{
    setUndoRedoEnabled(false);
    setUndoRedoEnabled(true);
    setUnchanged();
}

QString Document::addPicture(const QByteArray &data)
{
    Picture p;
    for (auto it = m_pictures.constBegin(); it != m_pictures.constEnd(); ++it)
        if (it->data == data && !it.key().startsWith(QLatin1String("data:")))
            return it.key(); // the same picture twice needs the memory once
    p.image = decodePicture(data, &p.type);
    if (p.image.isNull())
        return QString();
    p.data = data;
    QString name;
    do
        name = QStringLiteral("picture%1.%2").arg(m_nextPicture++).arg(p.type);
    while (m_pictures.contains(name)); // a file can have such a name too
    m_pictures.insert(name, p);
    addResource(ImageResource, QUrl(name), p.image);
    return name;
}

Document::Picture Document::picture(const QString &name) const
{
    return m_pictures.value(name);
}

std::unique_ptr<Document> Document::copy(const QTextCursor *selection) const
{
    auto other = std::make_unique<Document>();
    other->setUndoRedoEnabled(false);
    other->setMetaInformation(DocumentTitle, metaInformation(DocumentTitle));
    other->m_page = other->m_savedPage = m_page;
    other->file = file;
    other->m_pictures = m_pictures;
    other->m_nextPicture = m_nextPicture;
    for (auto it = m_pictures.constBegin(); it != m_pictures.constEnd(); ++it)
        other->addResource(ImageResource, QUrl(it.key()), it->image);
    QTextCursor cursor(other.get());
    if (selection) {
        cursor.insertFragment(QTextDocumentFragment(*selection));
        other->setModified(false);
        return other;
    }
    cursor.insertFragment(QTextDocumentFragment(this));
    // A fragment does not say how its first and last paragraph are formatted if they are empty.
    const auto takeOver = [&](const QTextBlock &from, const QTextBlock &to) {
        QTextCursor at(to);
        at.setBlockFormat(from.blockFormat());
        at.setBlockCharFormat(from.charFormat());
    };
    if (blockCount() == other->blockCount()) {
        if (!begin().textList())
            takeOver(begin(), other->begin());
        if (!lastBlock().textList())
            takeOver(lastBlock(), other->lastBlock());
    }
    other->setModified(false);
    return other;
}

void Document::insert(QTextCursor &cursor, Document &other)
{
    // Both can have a picture with the same name.
    struct Place {
        int position;
        QTextImageFormat format;
    };
    QList<Place> places;
    for (QTextBlock block = other.begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.charFormat().isImageFormat())
                continue;
            QTextImageFormat format = fragment.charFormat().toImageFormat();
            const Picture p = other.picture(format.name());
            if (p.data.isEmpty())
                continue;
            format.setName(addPicture(p.data));
            for (int i = 0; i < fragment.length(); i++)
                places << Place{fragment.position() + i, format};
        }
    QTextCursor at(&other);
    for (const Place &place : places) {
        at.setPosition(place.position);
        at.setPosition(place.position + 1, QTextCursor::KeepAnchor);
        at.setCharFormat(place.format);
    }
    cursor.insertFragment(QTextDocumentFragment(&other));
}

QVariant Document::loadResource(int type, const QUrl &name)
{
    const QString key = name.toString();
    const auto known = m_pictures.constFind(key);

    if (known != m_pictures.constEnd())
        return known->image;
    if (type != ImageResource && type != StyleSheetResource)
        return QVariant();

    QByteArray data;
    if (name.scheme() == QLatin1String("data")) {
        const QByteArray all = name.toEncoded().mid(5);
        const auto comma = all.indexOf(',');
        data = QByteArray::fromPercentEncoding(all.mid(comma + 1));
        if (all.left(comma).endsWith(";base64"))
            data = QByteArray::fromBase64(data);
    } else if (!m_directory.isEmpty() && (name.isRelative() || name.isLocalFile())) {
        QString base = QFileInfo(m_directory).canonicalFilePath();
        if (!base.endsWith(QLatin1Char('/')))
            base += QLatin1Char('/');
        const QString path = name.isLocalFile() ? name.toLocalFile() : base + name.path();
        const QFileInfo info(QFileInfo(path).canonicalFilePath());
        QFile source(info.filePath());
        // Links and ".." have been resolved, so this really is below the directory. A pipe or a
        // device could block for ever.
        if (!info.filePath().startsWith(base) || !info.isFile() || info.size() > 100 * 1000 * 1000 ||
            !source.open(QIODevice::ReadOnly))
            return QVariant();
        data = source.readAll();
    }
    if (data.isEmpty())
        return QVariant();
    if (type == StyleSheetResource) {
        const int rules = int(data.count('{'));
        if (rules > m_mostStyleRules) {
            file.lose(QT_TRANSLATE_NOOP("WordProc", "style sheets"));
            return QVariant();
        }
        m_mostStyleRules -= rules;
        return data;
    }
    Picture p;
    p.image = decodePicture(data, &p.type);
    if (p.image.isNull())
        return QVariant();
    p.data = data;
    p.isFile = true;
    m_pictures.insert(key, p);
    addResource(ImageResource, name, p.image);
    return p.image;
}

QString plainText(const QTextDocument &document)
{
    QString text;
    text.reserve(document.characterCount());
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        if (block.blockNumber())
            text += QLatin1Char('\n');
        text += block.text();
    }
    text.replace(QChar(QChar::LineSeparator), QLatin1Char('\n'));
    text.remove(QChar(QChar::ObjectReplacementCharacter));
    return text;
}

} // namespace wordproc
