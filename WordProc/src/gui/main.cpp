#include "appearance.h"
#include "commandline.h"
#include "i18n.h"
#include "mainwindow.h"
#include "recovery.h"
#include "settings.h"

#include <QApplication>

#include <cstdio>

using namespace wordproc;

namespace {

void print(FILE *stream, const QString &text)
{
    fputs(text.toLocal8Bit().constData(), stream);
}

// Whether Qt takes one of the arguments for itself, for example "-platform wayland" or "-style=x".
bool hasQtOption(const QStringList &arguments)
{
    static const QStringList names = {
        QStringLiteral("platform"), QStringLiteral("platformpluginpath"),
        QStringLiteral("platformtheme"), QStringLiteral("plugin"), QStringLiteral("geometry"),
        QStringLiteral("qwindowgeometry"), QStringLiteral("icon"), QStringLiteral("qwindowicon"),
        QStringLiteral("title"), QStringLiteral("qwindowtitle"), QStringLiteral("session"),
        QStringLiteral("display"), QStringLiteral("style"), QStringLiteral("stylesheet"),
        QStringLiteral("reverse"), QStringLiteral("widgetcount")};
    for (const QString &argument : arguments) {
        const QString name = argument.section(QLatin1Char('='), 0, 0);
        const int dashes = name.startsWith(QLatin1String("--")) ? 2 : 1;
        if (name.startsWith(QLatin1Char('-')) && names.contains(name.mid(dashes)))
            return true;
    }
    return false;
}

int runWithoutWindow(int argc, char **argv, const CommandLine &command)
{
    // Fonts are needed, a display is not.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // Remarks of Qt about the surroundings, for example a missing XDG_RUNTIME_DIR, are no errors.
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &, const QString &text) {
        if (type == QtCriticalMsg || type == QtFatalMsg)
            print(stderr, text + QLatin1Char('\n'));
    });
    QGuiApplication app(argc, argv);
    Translation translation;
    if (!command.language.isEmpty() && translation.load(command.language))
        QCoreApplication::installTranslator(&translation);
    QString note;
    const QString error = convertFile(command, &note);
    if (!note.isEmpty())
        print(stderr, QStringLiteral("WordProc: ") + note + QLatin1Char('\n'));
    if (error.isEmpty())
        return 0;
    print(stderr, QStringLiteral("WordProc: ") + error + QLatin1Char('\n'));
    return 1;
}

} // namespace

int main(int argc, char **argv)
{
    // The arguments are read before Qt takes its own ones away, because some work does not need a
    // display and must not fail without one.
    QStringList arguments;
    for (int i = 1; i < argc; i++)
        arguments << QString::fromLocal8Bit(argv[i]);
    CommandLine command = parseCommandLine(arguments);
    const bool withoutWindow = command.help || command.version ||
                               command.converts ||
                               (!command.error.isEmpty() && !hasQtOption(arguments));
    std::unique_ptr<QApplication> app;
    if (!withoutWindow) {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
        QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
        // Qt would close all windows once more after the main window has asked about them.
        QGuiApplication::setFallbackSessionManagementEnabled(false);
#endif
        QCoreApplication::setApplicationName(QStringLiteral("WordProc"));
        QCoreApplication::setApplicationVersion(QStringLiteral(WORDPROC_VERSION));
        QGuiApplication::setDesktopFileName(QStringLiteral("wordproc"));
        app.reset(new QApplication(argc, argv));
        command = parseCommandLine(QCoreApplication::arguments().mid(1));
    }

    if (!command.error.isEmpty()) {
        print(stderr, QStringLiteral("WordProc: %1\nTry WordProc --help.\n").arg(command.error));
        return 2;
    }
    if (command.help || command.version) {
        print(stdout, command.help ? helpText()
                                   : QStringLiteral("WordProc %1\n").arg(QStringLiteral(WORDPROC_VERSION)));
        return fflush(stdout) == 0 && !ferror(stdout) ? 0 : 1;
    }
    if (command.convertTo)
        return runWithoutWindow(argc, argv, command);

    Appearance appearance;
    Settings settings;
    Translation translation;
    Recovery recovery(Recovery::usualDirectory());
    SystemDialogs dialogs;

    QString language = command.language;
    if (language.isEmpty())
        language = settings.language();
    if (language.isEmpty())
        language = systemLanguage();
    MainWindow window({settings, translation, appearance, dialogs, recovery});
    window.setLanguage(language);
    window.useSettings();
    window.show();
    window.offerRecovery();
    if (!command.files.isEmpty())
        window.openFiles(command.files, true);
    if (window.documents().isEmpty())
        window.newDocument();
    return app->exec();
}
