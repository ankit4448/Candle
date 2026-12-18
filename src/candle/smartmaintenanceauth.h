#ifndef SMARTMAINTENANCEAUTH_H
#define SMARTMAINTENANCEAUTH_H

#include <QString>

namespace SmartMaintenanceAuth
{
bool authenticate(const QString &action, const QString &password, QString *error);
}

#endif
