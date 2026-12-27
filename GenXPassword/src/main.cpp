#include "appearance.h"
#include "icons.h"
#include "passwordgenerator.h"
#include "version.h"

#include <QApplication>
#include <QDir>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStyleFactory>

namespace {

bool isTaken(QLockFile &file)
{
    // Other errors, such as a read-only home, are no reason not to start.
    const auto failed{ [&file] { return !file.tryLock(0) && file.error() == QLockFile::LockFailedError; } };
    if (!failed())
        return false;
    // Without a readable owner the file never counts as left behind, for example an empty one after a power failure.
    // It is only removed if no running program holds it.
    qint64 process{ 0 };
    QString host, program;
    return file.getLockInfo(&process, &host, &program) || !file.removeStaleLockFile() || failed();
}

} // namespace

int main(int argc, char *argv[])
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
    QApplication app{ argc, argv };
    app.setStyle(QStyleFactory::create("Fusion"));
    app.setApplicationName("GenXPassword");
    app.setApplicationVersion(GENX_VERSION);
    app.setOrganizationName("ibra-kdbra");
    app.setWindowIcon(APP_LOGO_ICON);
    app.setDesktopFileName("genxpassword");

    const Settings settings{ Settings::loadDefault() };

    // Unlike a shared memory segment, a lock file left behind by a crash is recognised as stale.
    const QString dataFolder{ QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) };
    QDir{ }.mkpath(dataFolder);
    QLockFile onlyInstance{ dataFolder + "/GenXPassword.lock" };
    onlyInstance.setStaleLockTime(0);
    if (isTaken(onlyInstance)) {
        applyLanguage(settings.indexLanguage);
        applyTheme(settings.indexTheme);
        QMessageBox::warning(nullptr,
                             QObject::tr("GenXPassword is now running"),
                             QObject::tr("The application is already running.\nAnother instance cannot be started."));
        return 1;
    }

    PasswordGenerator mainWindow{ settings, Settings::defaultFileName(), QSystemTrayIcon::isSystemTrayAvailable() };
    mainWindow.show();

    return app.exec();
}
