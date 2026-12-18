// This file is a part of the MakeDIY application.
// Copyright 2015-2021 Hayrullin Denis Ravilevich

#include <QApplication>
#include <QDebug>
#include <QGLWidget>
#include <QLocale>
#include <QTranslator>
#include <QFile>
#include <QStyleFactory>
#include <QFontDatabase>
#include <QMessageBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QDir>
#include <QSettings>

#include "parser/gcodepreprocessorutils.h"
#include "parser/gcodeparser.h"
#include "parser/gcodeviewparse.h"
#include "logging/fileloghandler.h"
#include "versionconfig.h"

#include "automation/automationserver.h"

#include "frmmain.h"
#include "smartmaintenanceauth.h"

void loadTranslationsForLocale(const QString &locale, QCoreApplication &app)
{
    auto translationsFolder = qApp->applicationDirPath() + "/translations/";
    QDir dir(translationsFolder);

    if (!dir.exists())
        return;

    for (const QString &fileName : dir.entryList(QStringList{ "*_" + locale + ".qm", "*_" + locale + "_*.qm" }, QDir::Files))
    {
        auto tr = new QTranslator(&app);

        if (tr->load(dir.absoluteFilePath(fileName)))
            app.installTranslator(tr);
        else
            delete tr;
    }
}

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
#ifdef Q_OS_LINUX
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
#endif
    QApplication a(argc, argv);

    // Preserve existing user preferences when the product identity changes.
    QSettings legacySettings("Candle", "Candle");
    QSettings brandedSettings("MakeDIY", "MakeDIY");
    if (brandedSettings.allKeys().isEmpty()) {
        const QStringList legacyKeys = legacySettings.allKeys();
        for (const QString &key : legacyKeys)
            brandedSettings.setValue(key, legacySettings.value(key));
        if (!legacyKeys.isEmpty())
            brandedSettings.sync();
    }

    a.setOrganizationName(APP_NAME);
    a.setApplicationName(APP_NAME);
    a.setApplicationDisplayName(APP_NAME);
    a.setApplicationVersion(APP_VERSION);

    installFileLogHandler();

#ifdef Q_OS_LINUX
    const QStringList startupArguments = a.arguments();
    const bool maintenanceReturn = startupArguments.contains(QStringLiteral("--maintenance-return"));
    const bool kioskLaunch = maintenanceReturn ||
        startupArguments.contains(QStringLiteral("--kiosk"));
    // A trusted kiosk launch and the desktop return launcher must open
    // Machine Mode without an engineer prompt. All other direct Linux launches
    // retain the existing authentication gate.
    const bool authenticationRequired =
        !maintenanceReturn &&
        !startupArguments.contains(QStringLiteral("--kiosk"));
    if (authenticationRequired) {
        bool accepted = false;
        QString password = QInputDialog::getText(
            nullptr, QObject::tr("Return to Smart PCB CNC"),
            QObject::tr("Engineer authentication is required to return to Machine Mode:"),
            QLineEdit::Password, QString(), &accepted);
        if (!accepted) {
            password.fill(QChar(0));
            return 0;
        }

        QString authError;
        const bool authenticated =
            SmartMaintenanceAuth::authenticate(QStringLiteral("return"), password, &authError);
        password.fill(QChar(0));
        if (!authenticated) {
            QMessageBox::warning(nullptr, QObject::tr("Maintenance Authentication"), authError);
            return 1;
        }
    }
#else
    const bool kioskLaunch = false;
#endif

    QSettings set;
    QString locale = set.value("General/language", "en").toString();

    loadTranslationsForLocale(locale, a);

    a.setStyleSheet(a.styleSheet() + "QWidget {font-size: 8pt}");

    // MCP (Model Context Protocol) automation endpoint, off by default:
    // --mcp [port]           enable JSON-RPC endpoint on 127.0.0.1 (default port 8765)
    // --mcp-port <port>      explicit port
    // --mcp-allow-motion     unlock motion tools (gcode_send/jog/motion_control/job_control)
    quint16 mcpPort = 0;
    bool mcpAllowMotion = false;
    const QStringList argList = a.arguments();
    for (int i = 1; i < argList.size(); i++) {
        if (argList[i] == "--mcp") {
            mcpPort = 8765;
            if (i + 1 < argList.size() && argList[i + 1].toInt())
                mcpPort = argList[++i].toUShort();
        } else if (argList[i] == "--mcp-port" && i + 1 < argList.size()) {
            mcpPort = argList[++i].toUShort();
        } else if (argList[i] == "--mcp-allow-motion") {
            mcpAllowMotion = true;
        }
    }

    frmMain w;

#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    QFile styles(":/styles/frmmaindefault.qss");
#elif defined(Q_OS_MAC)
    QFile styles(":/styles/frmmainmacos.qss");
#else
    QFile styles(":/styles/frmmaindefault.qss");
#endif

    if (styles.open(QFile::ReadOnly))
        w.setStyleSheet(styles.readAll());

#ifdef Q_OS_LINUX
    if (kioskLaunch)
        w.showFullScreen();
    else
        w.show();
#else
    w.show();
#endif

    if (mcpPort) {
        AutomationServer *mcp = new AutomationServer(&w, mcpPort, mcpAllowMotion, &w);
        mcp->start();
    }

    return a.exec();
}