// The command line: what the user wants, and converting without a window.
#pragma once

#include "format.h"

#include <QString>
#include <QStringList>

#include <optional>

namespace wordproc {

struct CommandLine {
    QString error; // wrong use: status 2
    bool help = false, version = false;
    bool converts = false; // the option was given, also with a wrong value
    QString language;
    std::optional<Format> convertTo;
    QString output;
    bool force = false;
    QStringList files;
};

// The arguments without the name of the program.
CommandLine parseCommandLine(const QStringList &arguments);
QString helpText();

// Returns the reason of an error, or nothing. Needs a QGuiApplication, but no display. `note` says
// what of the source is not in the result, because it could not be read.
QString convertFile(const CommandLine &command, QString *note);

} // namespace wordproc
