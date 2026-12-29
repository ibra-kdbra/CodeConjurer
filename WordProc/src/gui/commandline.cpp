#include "commandline.h"

#include "i18n.h"
#include "names.h"
#include "storage.h"

#include <QFileInfo>

namespace wordproc {

CommandLine parseCommandLine(const QStringList &arguments)
{
    CommandLine command;
    bool onlyFiles = false;

    for (int i = 0; i < arguments.size() && command.error.isEmpty(); i++) {
        QString name = arguments[i], value;
        if (onlyFiles || !name.startsWith(QLatin1Char('-')) || name == QLatin1String("-")) {
            command.files << name;
            continue;
        }
        const auto equals = name.indexOf(QLatin1Char('='));
        const bool inside = name.startsWith(QLatin1String("--")) && equals > 0;
        if (inside) {
            value = name.mid(equals + 1);
            name = name.left(equals);
        }
        // The value of an option is the rest behind "=" or the next argument.
        const auto takeValue = [&] {
            if (inside)
                return true;
            if (i + 1 >= arguments.size()) {
                command.error = QStringLiteral("%1 needs a value").arg(name);
                return false;
            }
            value = arguments[++i];
            return true;
        };
        if (name == QLatin1String("--")) {
            onlyFiles = true;
        } else if (name == QLatin1String("--help") || name == QLatin1String("-h")) {
            command.help = true;
        } else if (name == QLatin1String("--version")) {
            command.version = true;
        } else if (name == QLatin1String("--force")) {
            command.force = true;
        } else if (name == QLatin1String("--language")) {
            if (!takeValue())
                break;
            if (!languageCodes().contains(value))
                command.error = QStringLiteral("unknown language: %1 (%2)")
                                    .arg(value, languageCodes().join(QLatin1Char(' ')));
            command.language = value;
        } else if (name == QLatin1String("--convert-to")) {
            command.converts = true;
            if (!takeValue())
                break;
            command.convertTo = formatFromKey(value);
            if (!command.convertTo)
                command.error =
                    QStringLiteral("unknown format: %1 (odt html txt md pdf)").arg(value);
        } else if (name == QLatin1String("--output")) {
            if (takeValue())
                command.output = value;
        } else {
            command.error = QStringLiteral("unknown option: %1").arg(name);
        }
    }
    if (!command.error.isEmpty() || command.help || command.version)
        return command;
    if (command.convertTo && command.files.size() != 1)
        command.error = QStringLiteral("--convert-to needs exactly one file");
    else if (!command.convertTo && (!command.output.isEmpty() || command.force))
        command.error = QStringLiteral("--output and --force belong to --convert-to");
    return command;
}

QString helpText()
{
    return QStringLiteral(
        "usage: WordProc [--language CODE] [FILE]...\n"
        "       WordProc --convert-to FORMAT [--output FILE] [--force] FILE\n"
        "\n"
        "A small word processor. A FILE that does not exist gives an empty document with this name.\n"
        "\n"
        "  --convert-to FORMAT  converts FILE without a window: odt, html, txt, md or pdf\n"
        "  --output FILE        where the result is written; otherwise beside the source\n"
        "  --force              replaces a file that exists\n"
        "  --language CODE      language for this run: en, de, fr, it, es or nl\n"
        "  --help, --version    print this text or the version\n");
}

QString convertFile(const CommandLine &command, QString *note)
{
    const QString source = command.files.first();
    const QString target =
        command.output.isEmpty() ? exportName(source, *command.convertTo) : command.output;

    const Loaded loaded = loadFile(source);
    if (!loaded.document)
        return shownPath(source) + QStringLiteral(": ") + loaded.error;
    if (pathIdentity(source) == pathIdentity(target))
        return shownPath(target) + QStringLiteral(": ") + i18n("this is the source itself");
    if (QFileInfo::exists(target) && !command.force)
        return shownPath(target) + QStringLiteral(": ") + i18n("the file exists; --force replaces it");
    QStringList parts = loaded.notes;
    for (const QString &part : loaded.document->file.lostParts)
        parts << i18n("not converted: %1").arg(i18n(part.toUtf8().constData()));
    // Whoever wants plain text knows that it has no formatting.
    const QStringList losses = *command.convertTo == Format::Text
                                   ? QStringList()
                                   : lossesIn(*loaded.document, *command.convertTo);
    if (!losses.isEmpty())
        parts << i18n("the new format does not keep: %1").arg(losses.join(QStringLiteral(", ")));
    if (!parts.isEmpty())
        *note = shownPath(source) + QStringLiteral(": ") + parts.join(QStringLiteral("; "));
    const QString error = exportDocument(*loaded.document, target, *command.convertTo);
    return error.isEmpty() ? QString() : shownPath(target) + QStringLiteral(": ") + error;
}

} // namespace wordproc
