#include "smartmaintenanceauth.h"

#include <QObject>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QtGlobal>

bool SmartMaintenanceAuth::authenticate(const QString &action,
                                        const QString &password,
                                        QString *error)
{
#ifdef Q_OS_LINUX
    if (action != QStringLiteral("enter") && action != QStringLiteral("return")) {
        if (error) *error = QObject::tr("Invalid Maintenance Mode action.");
        return false;
    }

    if (password.isEmpty() || password.size() > 256) {
        if (error) *error = QObject::tr("Enter the engineer password.");
        return false;
    }

    QLocalSocket socket;
    socket.connectToServer(
        QStringLiteral("/run/smart-pcb-cnc-maintenance/auth.sock"),
        QIODevice::ReadWrite);
    if (!socket.waitForConnected(2500)) {
        if (error) {
            *error = QObject::tr(
                "The Maintenance Authentication Service is unavailable or this desktop user "
                "does not have permission to access it. Check the service and the "
                "smartpcb-maintenance group membership, then sign out and sign in again.");
        }
        return false;
    }

    QJsonObject request;
    request.insert(QStringLiteral("action"), action);
    request.insert(QStringLiteral("password"), password);
    QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    payload.append('\n');

    if (socket.write(payload) != payload.size() ||
        !socket.waitForBytesWritten(3000)) {
        payload.fill('\0');
        if (error) *error = QObject::tr("Could not send the password to the authentication service.");
        return false;
    }
    payload.fill('\0');

    if (!socket.waitForReadyRead(8000)) {
        if (error) *error = QObject::tr("The authentication service did not respond.");
        return false;
    }

    QByteArray response = socket.readAll();
    while (!response.contains('\n') && socket.waitForReadyRead(1000))
        response += socket.readAll();

    const QJsonDocument document = QJsonDocument::fromJson(response);
    if (!document.isObject()) {
        if (error) *error = QObject::tr("The authentication service returned an invalid response.");
        return false;
    }

    const QJsonObject result = document.object();
    const QString status = result.value(QStringLiteral("status")).toString();
    if (status == QStringLiteral("authenticated"))
        return true;

    if (error) {
        if (status == QStringLiteral("not_provisioned")) {
            *error = QObject::tr(
                "No engineer password has been provisioned yet. Run "
                "sudo /usr/sbin/smart-pcb-cnc-maintenance-setup from a machine terminal.");
        } else if (status == QStringLiteral("locked")) {
            const int seconds = qMax(1, result.value(QStringLiteral("retry_seconds")).toInt());
            *error = QObject::tr(
                "Too many incorrect attempts. Try again in about %1 minute(s).")
                .arg(qMax(1, (seconds + 59) / 60));
        } else if (status == QStringLiteral("denied")) {
            const int remaining = result.value(QStringLiteral("attempts_remaining")).toInt();
            *error = QObject::tr("Incorrect engineer password. %1 attempt(s) remaining before temporary lockout.")
                .arg(qMax(0, remaining));
        } else {
            *error = QObject::tr("Maintenance authentication failed. Please contact an engineer.");
        }
    }
    return false;
#else
    Q_UNUSED(action)
    Q_UNUSED(password)
    if (error) *error = QObject::tr("Maintenance Mode is available only on supported Linux machine installations.");
    return false;
#endif
}
