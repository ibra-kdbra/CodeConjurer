#include "dialogs.h"

#include "editing.h"
#include "i18n.h"
#include "names.h"
#include "preview.h"

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPrintDialog>
#include <QPrinter>
#include <QPrinterInfo>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace wordproc {

namespace {

const auto title = QLatin1String("WordProc");

// The buttons of Qt are only translated if the system has the files for it, so ours are used.
QDialogButtonBox *addButtons(QDialog &dialog, QVBoxLayout *layout)
{
    auto *box = new QDialogButtonBox;
    auto *ok = box->addButton(i18n("OK"), QDialogButtonBox::AcceptRole);
    box->addButton(i18n("Cancel"), QDialogButtonBox::RejectRole);
    ok->setDefault(true);
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(box);
    return box;
}

void message(QWidget *parent, QMessageBox::Icon icon, const QString &text)
{
    QMessageBox box(icon, title, text, QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText); // the text contains names of files
    box.setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    box.addButton(i18n("Close"), QMessageBox::RejectRole);
    box.exec();
}

} // namespace

Dialogs::~Dialogs() = default;

void SystemDialogs::inform(QWidget *parent, const QString &text)
{
    message(parent, QMessageBox::Information, text);
}

void SystemDialogs::warn(QWidget *parent, const QString &text)
{
    message(parent, QMessageBox::Warning, text);
}

int SystemDialogs::ask(QWidget *parent, const QString &text, const QStringList &buttons)
{
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
    QList<QPushButton *> made;
    box.setTextFormat(Qt::PlainText);
    for (int i = 0; i < buttons.size(); i++)
        made << box.addButton(buttons[i], i + 1 < buttons.size() ? QMessageBox::AcceptRole
                                                                 : QMessageBox::RejectRole);
    box.setEscapeButton(made.last());
    box.setDefaultButton(made.last());
    box.exec();
    for (int i = 0; i < made.size(); i++)
        if (box.clickedButton() == made[i])
            return i;
    return int(made.size()) - 1;
}

Dialogs::Changes SystemDialogs::askChanges(QWidget *parent, const QStringList &names,
                                           QList<bool> &save)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget;
    auto *text = new QLabel;
    text->setTextFormat(Qt::PlainText);
    if (names.size() == 1) {
        text->setText(i18n("%1 has been changed. Do you want to save it?").arg(names.first()));
    } else {
        text->setText(i18n("These documents have been changed. Which ones do you want to save?"));
        for (const QString &name : names) {
            auto *item = new QListWidgetItem(name, list);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
            item->setCheckState(Qt::Checked);
        }
        list->setAccessibleName(i18n("Changed documents"));
    }
    layout->addWidget(text);
    if (list->count())
        layout->addWidget(list);
    else
        delete list;

    auto *box = new QDialogButtonBox;
    auto *saveButton = box->addButton(names.size() == 1 ? i18n("Save") : i18n("Save selected"),
                                      QDialogButtonBox::AcceptRole);
    auto *discard = box->addButton(names.size() == 1 ? i18n("Discard") : i18n("Discard all"),
                                   QDialogButtonBox::DestructiveRole);
    box->addButton(i18n("Cancel"), QDialogButtonBox::RejectRole);
    saveButton->setDefault(true);
    layout->addWidget(box);
    Changes result = Changes::Cancel;
    QObject::connect(saveButton, &QPushButton::clicked, &dialog, [&] {
        result = Changes::Save;
        dialog.accept();
    });
    QObject::connect(discard, &QPushButton::clicked, &dialog, [&] {
        result = Changes::Discard;
        dialog.accept();
    });
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return Changes::Cancel;
    save.clear();
    for (int i = 0; i < names.size(); i++)
        save << (names.size() == 1 || list->item(i)->checkState() == Qt::Checked);
    return result;
}

QStringList openFilters()
{
    QStringList all, filters;
    for (Format format : allFormats()) {
        if (!isReadable(format))
            continue;
        for (const QString &extension : formatExtensions(format))
            all << QStringLiteral("*.") + extension;
        filters << formatFilter(format);
    }
    filters.prepend(QStringLiteral("%1 (%2)").arg(i18n("Documents"), all.join(QLatin1Char(' '))));
    filters << QStringLiteral("%1 (*)").arg(i18n("All files"));
    return filters;
}

QStringList SystemDialogs::openFiles(QWidget *parent, const QString &directory)
{
    return QFileDialog::getOpenFileNames(parent, i18n("Open"), directory,
                                         openFilters().join(QStringLiteral(";;")));
}

std::optional<Dialogs::Target> SystemDialogs::saveFile(QWidget *parent, const QString &caption,
                                                       const QString &path,
                                                       const QList<Format> &formats, Format chosen)
{
    QFileDialog dialog(parent, caption);
    QStringList filters;
    for (Format format : formats)
        filters << formatFilter(format);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    // The question comes later, when the extension is known.
    dialog.setOption(QFileDialog::DontConfirmOverwrite);
    dialog.setNameFilters(filters);
    dialog.selectNameFilter(formatFilter(chosen));
    const QFileInfo info(path);
    dialog.setDirectory(info.absolutePath());
    dialog.selectFile(info.fileName());
    // Another format gives the suggested name another extension.
    QObject::connect(&dialog, &QFileDialog::filterSelected, &dialog, [&](const QString &filter) {
        const int i = int(filters.indexOf(filter));
        const QStringList files = dialog.selectedFiles();
        if (i >= 0 && !files.isEmpty() && !QFileInfo(files.first()).isDir())
            dialog.selectFile(QFileInfo(exportName(files.first(), formats[i])).fileName());
    });
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return std::nullopt;
    Target target;
    target.path = dialog.selectedFiles().first();
    target.format = formats.value(int(filters.indexOf(dialog.selectedNameFilter())), chosen);
    return target;
}

QString SystemDialogs::openPicture(QWidget *parent, const QString &directory)
{
    QStringList patterns;
    for (const QByteArray &type : QImageReader::supportedImageFormats())
        patterns << QStringLiteral("*.") + QString::fromLatin1(type);
    return QFileDialog::getOpenFileName(parent, i18n("Insert a picture"), directory,
                                        QStringLiteral("%1 (%2);;%3 (*)")
                                            .arg(i18n("Pictures"), patterns.join(QLatin1Char(' ')),
                                                 i18n("All files")));
}

QColor SystemDialogs::askColour(QWidget *parent, const QColor &now, const QString &caption)
{
    return QColorDialog::getColor(now.isValid() ? now : QColor(Qt::black), parent, caption);
}

std::optional<Dialogs::Link> SystemDialogs::askLink(QWidget *parent, const Link &now)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(i18n("Link"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *address = new QLineEdit(now.address);
    auto *text = new QLineEdit(now.text);
    address->setMinimumWidth(320);
    form->addRow(i18n("Address:"), address);
    form->addRow(i18n("Text:"), text);
    layout->addLayout(form);
    addButtons(dialog, layout);
    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    // The field cannot show everything: long texts are cut off, and paragraphs become one line.
    return Link{address->text().trimmed(), text->isModified() ? text->text() : now.text};
}

std::optional<QPair<int, int>> SystemDialogs::askTable(QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(i18n("Insert a table"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *rows = new QSpinBox, *columns = new QSpinBox;
    rows->setRange(1, 500);
    rows->setValue(3);
    columns->setRange(1, 30);
    columns->setValue(3);
    form->addRow(i18n("Rows:"), rows);
    form->addRow(i18n("Columns:"), columns);
    layout->addLayout(form);
    addButtons(dialog, layout);
    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    return qMakePair(rows->value(), columns->value());
}

std::optional<Dialogs::Place> SystemDialogs::askPlace(QWidget *parent, int paragraphs, int pages)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(i18n("Go to"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *paragraph = new QRadioButton(i18n("Paragraph (1 to %1)").arg(paragraphs));
    auto *page = new QRadioButton(i18n("Page (1 to %1)").arg(pages));
    auto *number = new QSpinBox;
    paragraph->setChecked(true);
    number->setRange(1, paragraphs);
    number->setAccessibleName(i18n("Number"));
    layout->addWidget(paragraph);
    layout->addWidget(page);
    layout->addWidget(number);
    QObject::connect(page, &QRadioButton::toggled, number, [=](bool on) {
        number->setRange(1, on ? pages : paragraphs);
    });
    addButtons(dialog, layout);
    number->setFocus();
    number->selectAll();
    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    return Place{page->isChecked(), number->value()};
}

std::optional<PageSetup> SystemDialogs::askPageSetup(QWidget *parent, const PageSetup &now)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(i18n("Page setup"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *paper = new QComboBox;
    auto *portrait = new QRadioButton(i18n("Portrait"));
    auto *landscape = new QRadioButton(i18n("Landscape"));
    auto *numbers = new QCheckBox(i18n("Page numbers at the bottom"));
    QList<QSizeF> sizes;
    for (const auto id : {QPageSize::A3, QPageSize::A4, QPageSize::A5, QPageSize::A6, QPageSize::B5,
                          QPageSize::Letter, QPageSize::Legal, QPageSize::ExecutiveStandard}) {
        const QPageSize size(id);
        sizes << size.size(QPageSize::Millimeter);
        paper->addItem(size.name());
    }
    const QSizeF upright = now.isLandscape() ? now.paper.transposed() : now.paper;
    int found = -1;
    for (int i = 0; i < sizes.size() && found < 0; i++)
        if (qAbs(sizes[i].width() - upright.width()) < 1 &&
            qAbs(sizes[i].height() - upright.height()) < 1)
            found = i;
    if (found < 0) {
        found = int(sizes.size());
        sizes << upright;
        paper->addItem(QStringLiteral("%1 x %2 mm").arg(qRound(upright.width())).arg(qRound(upright.height())));
    }
    paper->setCurrentIndex(found);
    (now.isLandscape() ? landscape : portrait)->setChecked(true);
    numbers->setChecked(now.pageNumbers);

    form->addRow(i18n("Paper:"), paper);
    form->addRow(i18n("Orientation:"), portrait);
    form->addRow(QString(), landscape);
    const auto margin = [&](const QString &text, double value) {
        auto *box = new QDoubleSpinBox;
        box->setRange(0, 20);
        box->setDecimals(1);
        box->setSingleStep(0.5);
        box->setSuffix(QStringLiteral(" cm"));
        box->setValue(value / 10);
        form->addRow(text, box);
        return box;
    };
    auto *left = margin(i18n("Left margin:"), now.margins.left());
    auto *right = margin(i18n("Right margin:"), now.margins.right());
    auto *top = margin(i18n("Top margin:"), now.margins.top());
    auto *bottom = margin(i18n("Bottom margin:"), now.margins.bottom());
    form->addRow(QString(), numbers);
    layout->addLayout(form);
    addButtons(dialog, layout);
    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;

    PageSetup page;
    page.paper = sizes[paper->currentIndex()];
    if (landscape->isChecked())
        page.paper.transpose();
    page.margins = QMarginsF(left->value() * 10, top->value() * 10, right->value() * 10,
                             bottom->value() * 10);
    page.pageNumbers = numbers->isChecked();
    return page.corrected();
}

bool SystemDialogs::havePrinter()
{
    return !QPrinterInfo::availablePrinterNames().isEmpty();
}

bool SystemDialogs::askPrinter(QWidget *parent, QPrinter &printer, int pages, bool selection)
{
    QPrintDialog dialog(&printer, parent);
    dialog.setMinMax(1, pages);
    dialog.setFromTo(1, pages);
    dialog.setOption(QAbstractPrintDialog::PrintToFile);
    dialog.setOption(QAbstractPrintDialog::PrintPageRange);
    dialog.setOption(QAbstractPrintDialog::PrintCollateCopies);
    dialog.setOption(QAbstractPrintDialog::PrintSelection, selection);
    return dialog.exec() == QDialog::Accepted;
}

Dialogs::PreviewResult SystemDialogs::preview(QWidget *parent, const Pages &pages,
                                              const QString &name)
{
    PreviewDialog dialog(pages, name, parent);
    PreviewResult result = PreviewResult::Closed;
    QObject::connect(&dialog, &PreviewDialog::printRequested, &dialog, [&] {
        result = PreviewResult::Print;
        dialog.accept();
    });
    QObject::connect(&dialog, &PreviewDialog::exportRequested, &dialog, [&] {
        result = PreviewResult::Export;
        dialog.accept();
    });
    dialog.exec();
    return result;
}

void SystemDialogs::showTable(QWidget *parent, const QString &caption,
                              const QList<QPair<QString, QString>> &rows)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(caption);
    auto *layout = new QVBoxLayout(&dialog);
    auto *table = new QTableWidget(int(rows.size()), 2);
    table->setAccessibleName(caption);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->horizontalHeader()->hide();
    table->verticalHeader()->hide();
    table->horizontalHeader()->setStretchLastSection(true);
    for (int i = 0; i < rows.size(); i++) {
        table->setItem(i, 0, new QTableWidgetItem(rows[i].first));
        table->setItem(i, 1, new QTableWidgetItem(rows[i].second));
    }
    table->resizeColumnsToContents();
    layout->addWidget(table);
    auto *box = new QDialogButtonBox;
    box->addButton(i18n("Close"), QDialogButtonBox::RejectRole);
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(box);
    dialog.resize(520, 560);
    dialog.exec();
}

void SystemDialogs::about(QWidget *parent, const QString &text)
{
    QMessageBox box(QMessageBox::NoIcon, i18n("About WordProc"), text, QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText);
    box.setIconPixmap(QApplication::windowIcon().pixmap(64, 64));
    box.addButton(i18n("Close"), QMessageBox::RejectRole);
    box.exec();
}

void SystemDialogs::aboutQt(QWidget *parent)
{
    QMessageBox::aboutQt(parent, i18n("About Qt"));
}

} // namespace wordproc
