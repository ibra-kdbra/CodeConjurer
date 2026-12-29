// Helpers for the tests.
#pragma once

#include "document.h"
#include "zip.h"

#include <QTemporaryDir>
#include <QtTest>

#include <functional>

namespace wordproc {

// Everything that a user could see of a document, one line for each paragraph and each piece of
// text. Two documents with the same description look the same.
QString describe(const QTextDocument &document, const QStringList &without = {});

// A document with characters, paragraphs, lists, a table, a picture and links.
std::unique_ptr<Document> sampleDocument();
QByteArray samplePicture(int width = 30, int height = 20, const QColor &color = Qt::red);

QByteArray readAll(const QString &path);
void writeAll(const QString &path, const QByteArray &data);

// Selects the first occurrence of a text.
QTextCursor cursorAt(const Document &document, const QString &text);

// The entries of a ZIP file by an independent program, if one is installed.
bool hasProgram(const QString &name);
QByteArray outputOf(const QString &program, const QStringList &arguments, int *status = nullptr,
                    const QString &directory = QString());

// Runs a class with tests. Whoever starts it, it uses neither the display nor the files of the user:
// all directories lie in a temporary one, and the language is fixed.
int runTests(int argc, char **argv, const std::function<QObject *()> &make);

} // namespace wordproc

#define WORDPROC_TESTS(Class)                                                                      \
    int main(int argc, char **argv)                                                                \
    {                                                                                              \
        return wordproc::runTests(argc, argv, [] { return new Class; });                           \
    }
