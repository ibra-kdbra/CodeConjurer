#ifndef CLIPBOARDGUARD_H
#define CLIPBOARDGUARD_H

#include <QByteArray>
#include <QObject>
#include <QTimer>

// Puts a password on the clipboard and takes it away again after a while, but only if it is still there:
// whatever the user has copied in the meantime is left alone.
class ClipboardGuard final: public QObject
{
    Q_OBJECT
public:
    explicit ClipboardGuard(QObject *const parent = nullptr);

    // 0 milliseconds: for good, the guard does not touch it again.
    void copy(const QString &secret, int milliseconds);
    bool holdsSecret() const;
    void clearIfOurs();

signals:
    void cleared();

private:
    static QByteArray digest(const QString &text);

    // A hash is enough to recognise the password, no second copy is kept.
    QByteArray fingerprint;
    QTimer timer;
};

#endif
