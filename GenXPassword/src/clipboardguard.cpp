#include "clipboardguard.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QMimeData>

ClipboardGuard::ClipboardGuard(QObject *const parent)
    : QObject{ parent }
{
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &ClipboardGuard::clearIfOurs);
}

void ClipboardGuard::copy(const QString &secret, int milliseconds)
{
    QMimeData *const data{ new QMimeData };
    data->setText(secret);
    // Asks clipboard managers not to put it into their history.
#if defined(Q_OS_WIN)
    data->setData("ExcludeClipboardContentFromMonitorProcessing", "1");
#elif !defined(Q_OS_MACOS)
    data->setData("x-kde-passwordManagerHint", "secret");
#endif
    QGuiApplication::clipboard()->setMimeData(data);

    timer.stop();
    fingerprint.clear();
    if (milliseconds > 0) {
        fingerprint = digest(secret);
        timer.start(milliseconds);
    }
}

bool ClipboardGuard::holdsSecret() const
{
    return !fingerprint.isEmpty() && digest(QGuiApplication::clipboard()->text()) == fingerprint;
}

void ClipboardGuard::clearIfOurs()
{
    timer.stop();
    const bool ours{ holdsSecret() };
    fingerprint.clear();
    if (ours) {
        QGuiApplication::clipboard()->clear();
        emit cleared();
    }
}

QByteArray ClipboardGuard::digest(const QString &text)
{
    return QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256);
}
