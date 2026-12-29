// Everything that the program asks the user. The main window only knows this interface, so that the
// tests can answer.
#pragma once

#include "document.h"

#include <QColor>
#include <QPair>
#include <QStringList>

#include <optional>

class QPrinter;
class QWidget;

namespace wordproc {

class Pages;

class Dialogs
{
public:
    virtual ~Dialogs();

    // A message with a button to close it.
    virtual void inform(QWidget *parent, const QString &text) = 0;
    virtual void warn(QWidget *parent, const QString &text) = 0;

    // Returns the number of the button. Escape and closing the window mean the last one, which
    // therefore never does any harm.
    virtual int ask(QWidget *parent, const QString &text, const QStringList &buttons) = 0;

    enum class Changes { Save, Discard, Cancel };
    // One window for all changed documents. `save` tells for each of them whether it is to be saved.
    virtual Changes askChanges(QWidget *parent, const QStringList &names, QList<bool> &save) = 0;

    virtual QStringList openFiles(QWidget *parent, const QString &directory) = 0;
    struct Target {
        QString path;
        Format format = Format::Odt;
    };
    // The name as it was typed; the caller adds the extension and asks before replacing.
    virtual std::optional<Target> saveFile(QWidget *parent, const QString &title,
                                           const QString &path, const QList<Format> &formats,
                                           Format chosen) = 0;
    virtual QString openPicture(QWidget *parent, const QString &directory) = 0;

    virtual QColor askColour(QWidget *parent, const QColor &now, const QString &title) = 0;
    struct Link {
        QString address, text;
    };
    virtual std::optional<Link> askLink(QWidget *parent, const Link &now) = 0;
    // Rows and columns.
    virtual std::optional<QPair<int, int>> askTable(QWidget *parent) = 0;
    struct Place {
        bool isPage = false;
        int number = 1;
    };
    virtual std::optional<Place> askPlace(QWidget *parent, int paragraphs, int pages) = 0;
    virtual std::optional<PageSetup> askPageSetup(QWidget *parent, const PageSetup &now) = 0;

    virtual bool havePrinter() = 0;
    virtual bool askPrinter(QWidget *parent, QPrinter &printer, int pages, bool selection) = 0;
    enum class PreviewResult { Closed, Print, Export };
    virtual PreviewResult preview(QWidget *parent, const Pages &pages, const QString &name) = 0;

    // Two columns, for the list of shortcuts.
    virtual void showTable(QWidget *parent, const QString &title,
                           const QList<QPair<QString, QString>> &rows) = 0;
    virtual void about(QWidget *parent, const QString &text) = 0;
    virtual void aboutQt(QWidget *parent) = 0;
};

// The real windows.
class SystemDialogs : public Dialogs
{
public:
    void inform(QWidget *parent, const QString &text) override;
    void warn(QWidget *parent, const QString &text) override;
    int ask(QWidget *parent, const QString &text, const QStringList &buttons) override;
    Changes askChanges(QWidget *parent, const QStringList &names, QList<bool> &save) override;
    QStringList openFiles(QWidget *parent, const QString &directory) override;
    std::optional<Target> saveFile(QWidget *parent, const QString &title, const QString &path,
                                   const QList<Format> &formats, Format chosen) override;
    QString openPicture(QWidget *parent, const QString &directory) override;
    QColor askColour(QWidget *parent, const QColor &now, const QString &title) override;
    std::optional<Link> askLink(QWidget *parent, const Link &now) override;
    std::optional<QPair<int, int>> askTable(QWidget *parent) override;
    std::optional<Place> askPlace(QWidget *parent, int paragraphs, int pages) override;
    std::optional<PageSetup> askPageSetup(QWidget *parent, const PageSetup &now) override;
    bool havePrinter() override;
    bool askPrinter(QWidget *parent, QPrinter &printer, int pages, bool selection) override;
    PreviewResult preview(QWidget *parent, const Pages &pages, const QString &name) override;
    void showTable(QWidget *parent, const QString &title,
                   const QList<QPair<QString, QString>> &rows) override;
    void about(QWidget *parent, const QString &text) override;
    void aboutQt(QWidget *parent) override;
};

// The filters of the window for opening files.
QStringList openFilters();

} // namespace wordproc
