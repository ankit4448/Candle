#include "frmmain.h"
#include <QInputDialog>
#include "ui_frmmain.h"
#include "smartcncui.h"
#include "smartmaintenanceauth.h"
#include "smartusbmanager.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDir>
#include <QFile>
#include <QStorageInfo>
#include <QSaveFile>
#include <QDialog>
#include <QHeaderView>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QStringList>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QListWidget>
#include <QListWidgetItem>
#include <QLayout>
#include <QMessageBox>
#include <QProgressBar>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSizePolicy>
#include <QTableView>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QDockWidget>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QtMath>

// Candle periodically sends the read-only $G modal-state query. It must
// not make idle machine controls appear unavailable while GRBL is otherwise idle.
static bool smartQueuesHaveOnlyParserQueries(
    const QList<CommandAttributes> &commands,
    const QList<CommandQueue> &queue)
{
    for (const CommandAttributes &pending : commands) {
        if (pending.command.trimmed().compare("$G", Qt::CaseInsensitive) != 0)
            return false;
    }
    for (const CommandQueue &pending : queue) {
        if (pending.command.trimmed().compare("$G", Qt::CaseInsensitive) != 0)
            return false;
    }
    return true;
}

static bool showSmartNumericKeypad(QWidget *parent, const QString &title,
                                       double currentValue, int decimals,
                                       double minimum, double maximum,
                                       double *selectedValue)
{
    if (!selectedValue)
        return false;

    QDialog dialog(parent);
    dialog.setObjectName("smartNumericKeypad");
    dialog.setAttribute(Qt::WA_StyledBackground, true);
    dialog.setAutoFillBackground(true);
    dialog.setPalette(qApp->palette());
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setWindowModality(Qt::ApplicationModal);
    dialog.setFixedSize(360, 450);
    dialog.setStyleSheet(
        "QDialog { background-color:palette(window); color:palette(window-text); "
        "border:2px solid palette(mid); border-radius:14px; }"
        "QLabel { color:palette(window-text); background:transparent; }"
        "QLabel#keypadTitle { font-size:18px; font-weight:700; }"
        "QLineEdit { background:palette(base); color:palette(text); border:1px solid palette(mid); "
        "border-radius:8px; font:700 26px 'Consolas','Courier New',monospace; padding:8px; }"
        "QPushButton { background:palette(button); color:palette(button-text); border:1px solid palette(mid); "
        "border-radius:10px; min-height:58px; font-size:20px; font-weight:600; }"
        "QPushButton[primary=\"true\"] { background:palette(highlight); color:palette(highlighted-text); "
        "border-color:palette(highlight); }"
        "QPushButton:disabled { color:palette(mid); }");

    QVBoxLayout *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 14, 16, 16);
    layout->setSpacing(10);

    QLabel *heading = new QLabel(title, &dialog);
    heading->setObjectName("keypadTitle");
    layout->addWidget(heading);

    QLineEdit *display = new QLineEdit(
        QString::number(currentValue, 'f', decimals), &dialog);
    display->setReadOnly(true);
    display->setAlignment(Qt::AlignRight);
    display->setMinimumHeight(54);
    layout->addWidget(display);

    bool typed = false;
    const QStringList keys = {
        "1", "2", "3", "4", "5", "6", "7", "8", "9", "-", "0", "."
    };
    QGridLayout *keyGrid = new QGridLayout();
    keyGrid->setSpacing(7);
    for (int i = 0; i < keys.size(); ++i) {
        const QString key = keys.at(i);
        QPushButton *button = new QPushButton(key, &dialog);
        if (key == "-" && minimum >= 0.0)
            button->setEnabled(false);
        if (key == "." && decimals == 0)
            button->setEnabled(false);
        keyGrid->addWidget(button, i / 3, i % 3);
        QObject::connect(button, &QPushButton::clicked, &dialog,
                         [display, &typed, key, decimals, minimum] {
            if (!typed) {
                display->clear();
                typed = true;
            }
            QString value = display->text();
            if (key == "-") {
                if (minimum < 0.0 && value.isEmpty())
                    display->setText("-");
            } else if (key == ".") {
                if (decimals > 0 && !value.contains('.'))
                    display->setText(value.isEmpty() || value == "-" ? value + "0." : value + ".");
            } else if (value.size() < 12) {
                display->setText(value + key);
            }
        });
    }
    layout->addLayout(keyGrid, 1);

    QGridLayout *actions = new QGridLayout();
    actions->setSpacing(7);
    QPushButton *cancel = new QPushButton(QObject::tr("Cancel"), &dialog);
    QPushButton *clear = new QPushButton(QObject::tr("Clear"), &dialog);
    QPushButton *enter = new QPushButton(QObject::tr("Enter"), &dialog);
    enter->setProperty("primary", true);
    actions->addWidget(cancel, 0, 0);
    actions->addWidget(clear, 0, 1);
    actions->addWidget(enter, 0, 2);
    layout->addLayout(actions);

    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(clear, &QPushButton::clicked, &dialog, [display, &typed] {
        display->clear();
        typed = true;
    });
    QObject::connect(enter, &QPushButton::clicked, &dialog,
                     [display, &dialog, selectedValue, decimals, minimum, maximum] {
        bool ok = false;
        const double value = display->text().toDouble(&ok);
        if (!ok || !qIsFinite(value) || value < minimum || value > maximum) {
            display->setStyleSheet("border:2px solid #c81e1e;");
            return;
        }
        const double scale = qPow(10.0, decimals);
        *selectedValue = qRound64(value * scale) / scale;
        dialog.accept();
    });

    return dialog.exec() == QDialog::Accepted;
}

QString frmMain::smartJobsDirectory() const
{
    return QDir(QDir::homePath()).filePath("CNC/Jobs");
}

QString frmMain::smartActiveJobMarkerPath() const
{
    return QDir(QDir::homePath()).filePath("CNC/active_job.txt");
}

bool frmMain::setSmartActiveJobMarker(const QString &filePath)
{
    const QString markerPath = smartActiveJobMarkerPath();
    if (filePath.isEmpty()) {
        clearSmartActiveJobMarker();
        return true;
    }

    const QFileInfo jobFile(filePath);
    if (!jobFile.exists() || !jobFile.isFile()) {
        clearSmartActiveJobMarker();
        return false;
    }

    const QString jobsCanonical = QDir(smartJobsDirectory()).canonicalPath();
    // Only files in the managed CNC/Jobs directory need a browser-side lock.
    // A job opened from another folder must not protect an unrelated file with
    // the same basename in CNC/Jobs. If Jobs does not exist yet, this is not a
    // managed-folder job and no marker is required.
    if (jobsCanonical.isEmpty() || jobFile.canonicalPath() != jobsCanonical) {
        clearSmartActiveJobMarker();
        return true;
    }

    QDir().mkpath(QFileInfo(markerPath).absolutePath());
    QSaveFile marker(markerPath);
    if (!marker.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;

    const QByteArray activeName = jobFile.fileName().toUtf8() + '\n';
    if (marker.write(activeName) != activeName.size() || !marker.commit()) {
        marker.cancelWriting();
        clearSmartActiveJobMarker();
        return false;
    }
    return true;
}

void frmMain::clearSmartActiveJobMarker()
{
    QFile::remove(smartActiveJobMarkerPath());
}

void frmMain::refreshSmartJobFiles()
{
    if (!m_smartUi)
        return;

    const QString jobsDirectory = smartJobsDirectory();
    if (!QDir().mkpath(jobsDirectory)) {
        m_smartUi->setStorageInfo(0, 0);
        m_smartUi->setJobFiles(QStringList(), m_programFileName, QString(), false);
        return;
    }

    QDir jobs(jobsDirectory);
    const QStringList allowedPatterns = {
        "*.nc", "*.gcode", "*.ngc", "*.tap", "*.txt", "*.gc", "*.cnc"
    };
    const QFileInfoList entries = jobs.entryInfoList(
        allowedPatterns, QDir::Files | QDir::NoDotAndDotDot, QDir::Time);

    QStringList paths;
    for (const QFileInfo &entry : entries) {
        if (entry.exists() && entry.isFile() && !entry.isSymLink())
            paths.append(entry.absoluteFilePath());
    }

    QStorageInfo storage(jobs.absolutePath());
    storage.refresh();
    if (storage.isValid() && storage.isReady() && storage.bytesTotal() > 0)
        m_smartUi->setStorageInfo(storage.bytesTotal(), storage.bytesAvailable());
    else
        m_smartUi->setStorageInfo(0, 0);

    QString activePath;
    QFile marker(smartActiveJobMarkerPath());
    if (marker.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString activeName = QString::fromUtf8(marker.readAll()).trimmed();
        marker.close();
        if (!activeName.isEmpty()) {
            const QFileInfo activeFile(jobs.absoluteFilePath(activeName));
            if (activeFile.exists() && activeFile.isFile() && !activeFile.isSymLink() &&
                activeFile.canonicalPath() == jobs.canonicalPath())
                activePath = activeFile.absoluteFilePath();
        }
    }

    const bool actionsEnabled = m_senderState == SenderStopped && !m_sdRun &&
        !m_heightMapMode && !m_homing && !m_aborting && !m_reseting &&
        m_smartMotionSequence == SmartMotionNone && !m_smartToolChangePending &&
        !m_smartToolChangeReady && !m_smartProbeTouchOffPending &&
        !m_smartProbeOffsetPending;
    m_smartUi->setJobFiles(paths, m_programFileName, activePath, actionsEnabled);
}

bool frmMain::smartJogMotionAllowed() const
{
    const bool connected = m_currentConnection && m_currentConnection->isConnected();
    const bool grblCanJog = m_deviceState == DeviceIdle || m_deviceState == DeviceJog;
    if (!connected || !grblCanJog || m_senderState != SenderStopped || m_sdRun ||
        ui->cmdHold->isChecked() || m_homing || m_aborting || m_reseting ||
        m_heightMapMode || m_smartMotionSequence != SmartMotionNone ||
        m_smartToolChangePending || m_smartToolChangeReady ||
        m_smartProbeTouchOffPending || m_smartProbeOffsetPending) {
        return false;
    }

    // GRBL 1.1 accepts consecutive $J commands while already in Jog state.
    // Candle also polls the modal parser state with a read-only $G command.
    // That harmless query may be awaiting its ACK while the machine is Idle/Jog;
    // treating it as a motion command makes the Jog buttons flicker disabled.
    // Permit only $J blocks and this read-only query; all other commands still
    // lock jogging so normal G-code/workflows cannot be mixed into a jog sequence.
    const auto isJogOrParserQuery = [](const QString &command) {
        const QString trimmed = command.trimmed();
        return trimmed.startsWith("$J=", Qt::CaseInsensitive) ||
               trimmed.compare("$G", Qt::CaseInsensitive) == 0;
    };
    for (const CommandAttributes &pending : m_commands) {
        if (!isJogOrParserQuery(pending.command))
            return false;
    }
    for (const CommandQueue &pending : m_queue) {
        if (!isJogOrParserQuery(pending.command))
            return false;
    }

    return true;
}

void frmMain::initSmartUi()
{
    if (m_smartUi) return;

    m_smartUi = new SmartCncUi(this);
    m_smartUi->setObjectName("smartCncUi");

    // Preserve every legacy widget and its signal wiring. Hide and remove the
    // old layout items, but keep the widgets alive for Candle's machine engine.
    QWidget *legacyCentral = ui->centralWidget;
    for (QWidget *legacyWidget : legacyCentral->findChildren<QWidget *>())
        legacyWidget->hide();
    QLayout *legacyLayout = legacyCentral->layout();
    if (legacyLayout) {
        while (QLayoutItem *item = legacyLayout->takeAt(0))
            delete item;
        legacyLayout->addWidget(m_smartUi);
    }
    setMinimumSize(1024, 600);
    resize(1024, 600);

    // Reuse Candle's real OpenGL toolpath widget; never replace it with an SVG preview.
    // In MakeDIY the six native view controls live in a dedicated vertical strip
    // beside the canvas, rather than floating over the toolpath.
    QWidget *visualizerHost = m_smartUi->visualizerHost();
    if (visualizerHost->layout()) {
        visualizerHost->layout()->removeWidget(ui->glwVisualizer);
        delete visualizerHost->layout();
    }

    QHBoxLayout *visualizerLayout = new QHBoxLayout(visualizerHost);
    visualizerLayout->setContentsMargins(0, 0, 0, 0);
    visualizerLayout->setSpacing(5);

    ui->glwVisualizer->setParent(visualizerHost);
    visualizerLayout->addWidget(ui->glwVisualizer, 1);
    // Fixed MakeDIY JOB visualizer cadence: 120 FPS target, without VSync throttling.
    ui->glwVisualizer->setVsync(false);
    ui->glwVisualizer->setFps(120);
    ui->glwVisualizer->setUpdatesEnabled(true);
    ui->glwVisualizer->show();

    QFrame *viewControls = new QFrame(visualizerHost);
    viewControls->setObjectName("visualizerViewControls");
    viewControls->setFrameShape(QFrame::NoFrame);
    viewControls->setFixedWidth(60);

    const QColor visualizerBackground = m_settings->colors("VisualizerBackground");
    QColor normalBorder = visualizerBackground;
    QColor hoverBorder = visualizerBackground;
    const bool lightVisualizer = visualizerBackground.value() > 127;
    normalBorder.setHsv(visualizerBackground.hue(), visualizerBackground.saturation(),
        qBound(0, visualizerBackground.value() + (lightVisualizer ? -40 : 40), 255));
    hoverBorder.setHsv(visualizerBackground.hue(), visualizerBackground.saturation(),
        qBound(0, visualizerBackground.value() + (lightVisualizer ? -80 : 80), 255));
    viewControls->setStyleSheet(QString(
        "QFrame#visualizerViewControls { background:%1; border-left:1px solid %2; }"
        "QToolButton { border:1px solid %2; background:%1; border-radius:6px; padding:2px; }"
        "QToolButton:hover { border:1px solid %3; }")
        .arg(visualizerBackground.name(), normalBorder.name(), hoverBorder.name()));

    QVBoxLayout *viewControlsLayout = new QVBoxLayout(viewControls);
    viewControlsLayout->setContentsMargins(5, 5, 5, 5);
    viewControlsLayout->setSpacing(10);

    const QList<QToolButton *> viewButtons = {
        ui->cmdFit,
        ui->cmdPerspective,
        ui->cmdTop,
        ui->cmdIsometric,
        ui->cmdFront,
        ui->cmdLeft
    };
    for (QToolButton *button : viewButtons) {
        button->setParent(viewControls);
        button->setFixedSize(50, 50);
        button->setIconSize(QSize(30, 30));
        viewControlsLayout->addWidget(button, 0, Qt::AlignHCenter);
        button->show();
    }
    viewControlsLayout->addStretch(1);
    visualizerLayout->addWidget(viewControls, 0);

    // Bind both views to Candle's single height-map model. The native desktop
    // view remains in the hidden legacy layout; the Smart page has its own
    // dedicated QTableView so legacy visibility updates cannot hide it.
    ui->tblHeightMap->setModel(&m_heightMapModel);
    m_smartUi->setHeightMapModel(&m_heightMapModel);

    // Remove the legacy desktop panels from the customer-facing screen.
    ui->menuBar->hide();
    for (QToolBar *toolbar : findChildren<QToolBar *>())
        toolbar->hide();
    for (QDockWidget *dock : findChildren<QDockWidget *>())
        dock->hide();
    if (statusBar()) statusBar()->hide();
    ui->glwVisualizer->setUpdatesEnabled(true);

    // Navigation
    const QStringList navNames = {"files", "jog", "probe", "job", "setting"};
    for (int i = 0; i < navNames.size(); ++i) {
        QToolButton *tab = m_smartUi->navButton("nav" + navNames[i]);
        if (tab)
            connect(tab, &QToolButton::clicked, this, [this, i] {
                showSmartPage(i);
                if (i == 0)
                    refreshSmartJobFiles();
            });
    }

    // FILE page reads the same managed directory used by the Raspberry Pi upload portal.
    auto loadProgramFromPath = [this](const QString &path) {
        if (path.isEmpty() || m_senderState != SenderStopped || m_sdRun || m_heightMapMode ||
            m_smartMotionSequence != SmartMotionNone || m_smartToolChangePending ||
            m_smartToolChangeReady || m_smartProbeTouchOffPending ||
            m_smartProbeOffsetPending || m_homing || m_aborting || m_reseting)
            return;
        if (!saveChanges(false))
            return;

        const QFileInfo info(path);
        if (!info.exists() || !info.isFile() || info.isSymLink()) {
            QMessageBox::warning(this, qApp->applicationDisplayName(),
                tr("This G-code file is no longer available in CNC/Jobs:\n%1").arg(path));
            refreshSmartJobFiles();
            return;
        }

        m_lastFolder = info.absolutePath();
        addRecentFile(path);
        updateRecentFilesMenu();
        loadFile(path);
        showSmartPage(1);
        updateSmartUi();
        refreshSmartJobFiles();
    };

    auto deleteJobFile = [this](const QString &path) {
        if (m_senderState != SenderStopped || m_sdRun || m_heightMapMode ||
            m_smartMotionSequence != SmartMotionNone || m_smartToolChangePending ||
            m_smartToolChangeReady || m_smartProbeTouchOffPending ||
            m_smartProbeOffsetPending || m_homing || m_aborting || m_reseting) {
            QMessageBox::warning(this, tr("Delete file"),
                tr("Finish the current CNC, probing or movement operation before deleting files."));
            return;
        }

        const QFileInfo target(path);
        const QString jobsPath = QDir(smartJobsDirectory()).canonicalPath();
        if (!target.exists() || !target.isFile() || target.isSymLink() ||
            jobsPath.isEmpty() || target.canonicalPath() != jobsPath) {
            QMessageBox::warning(this, tr("Delete file"),
                tr("The selected file is not a valid file inside CNC/Jobs."));
            refreshSmartJobFiles();
            return;
        }

        QFile marker(smartActiveJobMarkerPath());
        if (marker.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString activeName = QString::fromUtf8(marker.readAll()).trimmed();
            marker.close();
            if (!activeName.isEmpty() && activeName == target.fileName()) {
                QMessageBox::warning(this, tr("Delete file"),
                    tr("This file is marked as the active CNC job and cannot be deleted."));
                refreshSmartJobFiles();
                return;
            }
        }

        const bool isLoadedFile = !m_programFileName.isEmpty() &&
            QFileInfo(m_programFileName).canonicalFilePath() == target.canonicalFilePath();
        const QString confirmText = isLoadedFile
            ? (m_fileChanged
                ? tr("Permanently delete \"%1\" from the machine?\n"
                     "This file is loaded and will be unloaded. Any unsaved edits will be lost.\n"
                     "This action cannot be undone.")
                      .arg(target.fileName())
                : tr("Permanently delete \"%1\" from the machine?\n"
                     "This file is currently loaded and will be unloaded.\n"
                     "This action cannot be undone.")
                      .arg(target.fileName()))
            : tr("Permanently delete \"%1\" from the machine?\n"
                 "This action cannot be undone.")
                  .arg(target.fileName());
        if (QMessageBox::question(this, tr("Confirm permanent delete"), confirmText,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes)
            return;

        if (!QFile::remove(target.absoluteFilePath())) {
            QMessageBox::critical(this, tr("Delete file"),
                tr("Could not delete the file. Check CNC/Jobs folder permissions."));
            refreshSmartJobFiles();
            updateSmartUi();
            return;
        }

        if (isLoadedFile)
            newFile();

        m_smartUi->showToast(tr("Permanently deleted: %1").arg(target.fileName()));
        refreshSmartJobFiles();
        updateSmartUi();
    };

    m_smartUi->setFileManagerHandlers(
        loadProgramFromPath, deleteJobFile,
        [this] { refreshSmartJobFiles(); });

    // USB transfers use the existing Jobs directory. The uploader service is
    // independent and is intentionally not modified by the desktop application.
    SmartUsbDriveManager *usbManager =
        new SmartUsbDriveManager(smartJobsDirectory(), this);
    m_smartUi->setUsbManagerHandlers(
        [usbManager](const QString &path) { usbManager->copyFile(path); },
        [usbManager](const QString &device) { usbManager->selectDrive(device); },
        [usbManager] { usbManager->ejectSelected(); },
        [usbManager] { usbManager->retryMounts(); });
    connect(usbManager, &SmartUsbDriveManager::drivesUpdated,
            m_smartUi, &SmartCncUi::setUsbDriveList);
    connect(usbManager, &SmartUsbDriveManager::filesUpdated,
            m_smartUi, &SmartCncUi::setUsbFiles);
    connect(usbManager, &SmartUsbDriveManager::statusUpdated,
            m_smartUi, &SmartCncUi::setUsbStatus);
    connect(usbManager, &SmartUsbDriveManager::copyCompleted, this,
            [this](const QString &destinationPath) {
        refreshSmartJobFiles();
        if (m_smartUi)
            m_smartUi->showToast(tr("Copied to CNC/Jobs: %1")
                                     .arg(QFileInfo(destinationPath).fileName()));
    });
    usbManager->start();

    refreshSmartJobFiles();

    // The browser upload service saves atomically into CNC/Jobs. Poll the
    // directory so uploaded files appear on the touchscreen without a restart.
    QTimer *jobFilesRefresh = new QTimer(this);
    jobFilesRefresh->setInterval(2000);
    connect(jobFilesRefresh, &QTimer::timeout, this, &frmMain::refreshSmartJobFiles);
    jobFilesRefresh->start();

    // Smart UI jog increments and feed are metric, independent of Candle's display units.
    QPushButton *jogFeed = m_smartUi->button("btnJogFeed");
    const auto smartManualMotionAllowed = [this] {
        const bool connected = m_currentConnection && m_currentConnection->isConnected();
        return connected && m_deviceState == DeviceIdle &&
            m_senderState == SenderStopped && !m_sdRun && !ui->cmdHold->isChecked() &&
            !m_homing && !m_aborting && !m_reseting &&
            smartQueuesHaveOnlyParserQueries(m_commands, m_queue) &&
            !m_heightMapMode && m_smartMotionSequence == SmartMotionNone &&
            !m_smartToolChangePending && !m_smartToolChangeReady &&
            !m_smartProbeTouchOffPending && !m_smartProbeOffsetPending;
    };
    auto bindStepPresets = [this](const QString &axis, const QList<double> &values) {
        for (double value : values) {
            const QString objectName = QString("btnStep%1_%2")
                .arg(axis).arg(QString::number(value, 'g', 3));
            QPushButton *button = m_smartUi->button(objectName);
            if (!button) continue;
            connect(button, &QPushButton::clicked, this, [this, axis, value] {
                if (axis == "XY")
                    m_smartUi->setJogSteps(value, m_smartUi->jogStepZ());
                else
                    m_smartUi->setJogSteps(m_smartUi->jogStepXY(), value);
            });
        }
    };
    bindStepPresets("XY", {0.01, 0.1, 1.0, 5.0, 10.0});
    bindStepPresets("Z", {0.01, 0.1, 1.0, 5.0});

    connect(m_smartUi->button("btnJogFeed"), &QPushButton::clicked, this, [this] {
        if (m_senderState != SenderStopped || m_sdRun ||
            m_smartProbeTouchOffPending || m_smartProbeOffsetPending)
            return;
        double selected = m_smartUi->numericValue("btnJogFeed");
        if (showSmartNumericKeypad(this, tr("Jog feed (mm/min)"),
                                   selected, 0, 1.0, 2000.0, &selected))
            m_smartUi->setNumericValue("btnJogFeed", selected);
    });

    auto sendSmartJog = [this, jogFeed](double dx, double dy, double dz) {
        if (!smartJogMotionAllowed())
            return;
        if (!jogFeed)
            return;

        const double stepMm = dz != 0.0
            ? m_smartUi->jogStepZ() : m_smartUi->jogStepXY();
        const double feedMm = m_smartUi->numericValue("btnJogFeed");
        if (!qIsFinite(stepMm) || !qIsFinite(feedMm) ||
            stepMm <= 0.0 || feedMm <= 0.0)
            return;

        const QString command = QString("$J=G21G91X%1Y%2Z%3F%4")
            .arg(dx * stepMm, 0, 'f', 3)
            .arg(dy * stepMm, 0, 'f', 3)
            .arg(dz * stepMm, 0, 'f', 3)
            .arg(feedMm, 0, 'f', 0);
        sendCommand(command, -3, m_settings->showUICommands());
    };

    const struct { const char *name; double dx; double dy; double dz; } jogMoves[] = {
        {"btnJogNW", -1,  1,  0}, {"btnJogYPlus",  0,  1,  0},
        {"btnJogNE",  1,  1,  0}, {"btnJogZPlus",  0,  0,  1},
        {"btnJogXMinus", -1, 0, 0}, {"btnJogXPlus", 1, 0, 0},
        {"btnJogZMinus", 0, 0, -1}, {"btnJogSW", -1, -1, 0},
        {"btnJogYMinus", 0, -1, 0}, {"btnJogSE", 1, -1, 0}
    };
    for (const auto &move : jogMoves) {
        QPushButton *button = m_smartUi->button(move.name);
        if (button) {
            connect(button, &QPushButton::clicked, this,
                    [sendSmartJog, move] {
                sendSmartJog(move.dx, move.dy, move.dz);
            });
        }
    }

    connect(m_smartUi->button("btnJogStop"), &QPushButton::clicked, this, [this] {
        if (m_currentConnection && m_currentConnection->isConnected())
            on_cmdStop_clicked();
    });

    // Machine actions reuse the same slots as Candle's original toolbar.
    connect(m_smartUi->button("btnHome"), &QPushButton::clicked, this, [this] {
        const bool connected = m_currentConnection && m_currentConnection->isConnected();
        const bool workflowClear = !m_homing && !m_aborting && !m_reseting &&
            smartQueuesHaveOnlyParserQueries(m_commands, m_queue) &&
            !m_heightMapMode && m_smartMotionSequence == SmartMotionNone && !m_smartToolChangePending &&
            !m_smartToolChangeReady && !m_smartProbeTouchOffPending &&
            !m_smartProbeOffsetPending;
        if (connected && workflowClear && m_senderState == SenderStopped && !m_sdRun &&
            !ui->cmdHold->isChecked() &&
            (m_deviceState == DeviceIdle || m_deviceState == DeviceAlarm))
            on_cmdHome_clicked();
    });
    connect(m_smartUi->button("btnUnlock"), &QPushButton::clicked, this, [this] {
        const bool connected = m_currentConnection && m_currentConnection->isConnected();
        const bool workflowClear = !m_homing && !m_aborting && !m_reseting &&
            smartQueuesHaveOnlyParserQueries(m_commands, m_queue) &&
            !m_heightMapMode && m_smartMotionSequence == SmartMotionNone && !m_smartToolChangePending &&
            !m_smartToolChangeReady && !m_smartProbeTouchOffPending &&
            !m_smartProbeOffsetPending;
        if (connected && workflowClear && m_senderState == SenderStopped && !m_sdRun &&
            m_deviceState == DeviceAlarm)
            on_cmdUnlock_clicked();
    });
    connect(m_smartUi->button("btnMaintenance"), &QPushButton::clicked, this, [this] {
        QString exitReason;
        if (smartExitBlocked(&exitReason)) {
            QMessageBox::warning(this, tr("Maintenance Mode"),
                tr("Maintenance Mode cannot open while the CNC is busy. %1").arg(exitReason));
            return;
        }
        if (ui->cmdSpindle->isChecked()) {
            QMessageBox::warning(this, tr("Maintenance Mode"),
                tr("Turn the spindle OFF before entering Maintenance Mode."));
            return;
        }

        if (QMessageBox::question(this, tr("Enter Maintenance Mode"),
                tr("MakeDIY will close and return to the machine desktop.\n"
                   "Ensure the CNC is idle and the spindle is OFF.\n\n"
                   "Continue?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;

        bool accepted = false;
        QString password = QInputDialog::getText(
            this, tr("Engineer Authentication"),
            tr("Enter the engineer password:"),
            QLineEdit::Password, QString(), &accepted);
        if (!accepted) {
            password.fill(QChar(0));
            return;
        }

        QString authError;
        const bool authenticated =
            SmartMaintenanceAuth::authenticate(QStringLiteral("enter"), password, &authError);
        password.fill(QChar(0));
        if (!authenticated) {
            QMessageBox::warning(this, tr("Maintenance Authentication"), authError);
            return;
        }

        QMessageBox::information(this, tr("Maintenance Mode"),
            tr("Engineer authentication successful. MakeDIY will now close.\n"
               "Use the desktop shortcut 'Return to Smart PCB CNC (Engineer)' to return "
               "directly to Machine Mode without another password prompt."));
        m_smartExitAuthorized = true;
        close();
    });

    connect(m_smartUi->button("btnReset"), &QPushButton::clicked,
            this, &frmMain::on_cmdReset_clicked);
    connect(m_smartUi->button("btnSpindle"), &QPushButton::clicked, this, [this, smartManualMotionAllowed] {
        if (smartManualMotionAllowed())
            ui->cmdSpindle->click();
    });
    connect(m_smartUi->button("btnZeroXY"), &QPushButton::clicked, this, [this, smartManualMotionAllowed] {
        if (!smartManualMotionAllowed()) return;
        const QString units = m_settings->units() ? "G20" : "G21";
        sendCommand(units + "G92X0Y0", -1, m_settings->showUICommands());
    });
    connect(m_smartUi->button("btnZeroZ"), &QPushButton::clicked, this, [this, smartManualMotionAllowed] {
        if (!smartManualMotionAllowed()) return;
        const QString units = m_settings->units() ? "G20" : "G21";
        sendCommand(units + "G92Z0", -1, m_settings->showUICommands());
    });
    connect(m_smartUi->button("btnGoXYZero"), &QPushButton::clicked, this, [this, smartManualMotionAllowed] {
        if (!smartManualMotionAllowed()) return;
        const QString units = m_settings->units() ? "G20" : "G21";
        sendCommand(units + "G90G0X0Y0", -1, m_settings->showUICommands());
    });

    // A software hold is not a substitute for a physical emergency-stop circuit.
    connect(m_smartUi->button("btnEmergencyStop"), &QPushButton::clicked, this, [this] {
        if (m_currentConnection && m_currentConnection->isConnected()) {
            m_currentConnection->send("!");
            ui->cmdHold->setChecked(true);
        }
    });
    connect(m_smartUi->button("btnPower"), &QPushButton::clicked, this, [this] {
#if defined(Q_OS_LINUX)
        if (QMessageBox::question(this, tr("Shut down system"),
                tr("Shut down the machine controller now?\n"
                   "Any active GRBL job or probing sequence will be reset first.\n"
                   "Unsaved file edits will be lost. The external CNC motor-driver power supply "
                   "will remain on."),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;

        // Unlike normal application close, system shutdown must remain available
        // during an Alarm or a stuck sender/probing state. Send GRBL soft reset
        // first so buffered motion is cancelled whenever the controller is connected.
        if (m_currentConnection && m_currentConnection->isConnected())
            grblReset();

        saveSettings();

        if (QPushButton *powerButton = m_smartUi->button("btnPower")) {
            powerButton->setEnabled(false);
            powerButton->setToolTip(tr("Shutting down system..."));
        }

        // The OS power-off request is an explicit system shutdown path, not a
        // Maintenance Mode hand-off. Do not show the engineer prompt if Qt receives
        // a window-close event while systemd is powering the Pi off.
        m_smartExitAuthorized = true;

        // Give the serial driver a short interval to transmit the realtime reset
        // before asking systemd to power off the Raspberry Pi.
        QTimer::singleShot(500, this, [this] {
            QProcess shutdown;
            shutdown.start("systemctl", QStringList() << "poweroff");
            if (!shutdown.waitForStarted(2000) || !shutdown.waitForFinished(5000) ||
                shutdown.exitStatus() != QProcess::NormalExit || shutdown.exitCode() != 0) {
                QString details = QString::fromLocal8Bit(shutdown.readAllStandardError()).trimmed();
                if (details.isEmpty())
                    details = tr("The operating system did not accept the shutdown request.");
                QMessageBox::critical(this, tr("System shutdown failed"), details);
                m_smartExitAuthorized = false;
                if (QPushButton *powerButton = m_smartUi->button("btnPower")) {
                    powerButton->setEnabled(true);
                    powerButton->setToolTip(tr("Shut down system"));
                }
            }
        });
#else
        QMessageBox::information(this, tr("System power off"),
            tr("Full system power-off is available only in the Linux machine-controller build. "
               "This Windows development build will not shut down your PC."));
#endif
    });

    // Probe controls follow the uploaded PROBE screen: tap a value field to edit it.
    const struct {
        const char *button;
        const char *caption;
        double minimum;
        double maximum;
        int decimals;
    } numericFields[] = {
        {"btnProbePlate", "Probe plate thickness (mm)", 0.1, 20.0, 2},
        {"btnProbeSizeX", "PCB size X (mm)", 1.0, 5000.0, 2},
        {"btnProbeSizeY", "PCB size Y (mm)", 1.0, 5000.0, 2},
        {"btnProbePointsX", "Points X (2 to 10)", 2.0, 10.0, 0},
        {"btnProbePointsY", "Points Y (2 to 10)", 2.0, 10.0, 0},
        {"btnProbeZTop", "Zt (mm)", 0.01, 100.0, 2},
        {"btnProbeZBottom", "Zb (mm)", -100.0, -0.01, 2},
        {"btnProbeFeed", "Probe feed (mm/min)", 1.0, 5000.0, 0}
    };
    for (const auto &field : numericFields) {
        QPushButton *button = m_smartUi->button(field.button);
        if (!button)
            continue;
        connect(button, &QPushButton::clicked, this,
                [this, buttonName = QString::fromLatin1(field.button),
                 caption = QString::fromLatin1(field.caption),
                 minimum = field.minimum, maximum = field.maximum,
                 decimals = field.decimals] {
            if (m_senderState != SenderStopped || m_sdRun || m_heightMapMode ||
                m_smartMotionSequence != SmartMotionNone || m_smartToolChangePending ||
                m_smartToolChangeReady || m_smartProbeTouchOffPending ||
                m_smartProbeOffsetPending)
                return;
            double selected = m_smartUi->numericValue(buttonName);
            if (showSmartNumericKeypad(this, caption, selected, decimals,
                                       minimum, maximum, &selected))
                m_smartUi->setNumericValue(buttonName, selected);
        });
    }

    connect(m_smartUi->button("btnProbeStart"), &QPushButton::clicked, this, [this, smartManualMotionAllowed] {
        if (!m_currentConnection || !m_currentConnection->isConnected()) {
            QMessageBox::warning(this, tr("Probe"), tr("Connect to the GRBL controller first."));
            return;
        }
        if (!smartManualMotionAllowed()) {
            QMessageBox::warning(this, tr("Probe"),
                tr("The machine must be connected, in GRBL Idle state, and outside any active job, probe, or movement workflow."));
            return;
        }
        if (m_smartProbeContactActive) {
            QMessageBox::warning(this, tr("Probe"),
                tr("GRBL reports that the probe input is already active (Pn:P). "
                   "Move Z up until the probe-contact indicator turns off, then start the height map."));
            return;
        }
        const double sizeX = m_smartUi->numericValue("btnProbeSizeX");
        const double sizeY = m_smartUi->numericValue("btnProbeSizeY");
        const double zTop = m_smartUi->numericValue("btnProbeZTop");
        const double zBottom = m_smartUi->numericValue("btnProbeZBottom");
        const double probeFeed = m_smartUi->numericValue("btnProbeFeed");
        const int pointsX = qRound(m_smartUi->numericValue("btnProbePointsX"));
        const int pointsY = qRound(m_smartUi->numericValue("btnProbePointsY"));
        const double originX = toMetric(ui->txtWPosX->value());
        const double originY = toMetric(ui->txtWPosY->value());
        const double currentWorkZ = toMetric(ui->txtWPosZ->value());

        if (!qIsFinite(currentWorkZ)) {
            QMessageBox::warning(this, tr("Probe"),
                tr("GRBL has not reported a valid work-coordinate Z position. Wait for a fresh position update before probing."));
            return;
        }
        if (!qIsFinite(sizeX) || !qIsFinite(sizeY) || sizeX <= 0.0 || sizeY <= 0.0 ||
            pointsX < 2 || pointsX > 10 || pointsY < 2 || pointsY > 10 ||
            probeFeed <= 0.0) {
            QMessageBox::warning(this, tr("Probe"),
                tr("Check PCB size, grid point count and probe feed values."));
            return;
        }
        if (zTop <= 0.0 || zBottom >= 0.0 || zTop <= zBottom) {
            QMessageBox::warning(this, tr("Probe"),
                tr("Zt must be positive and Zb must be negative, relative to PCB work zero."));
            return;
        }

        const double initialSafeZ = qMax(zTop, currentWorkZ);
        const double retractDistance = zTop - zBottom;
        const QString confirmText = tr(
            "Start PCB height-map probing (%1 x %2 points)?\n"
            "Area: %3 x %4 mm from current XY position (%5, %6).\n"
            "Z probe range: %7 to %8 mm at %9 mm/min.\n"
            "Current WPos Z: %10 mm; initial safe Z: %11 mm.\n"
            "After each touch the tool retracts %12 mm (Zt clearance) from the contact point before XY travel.\n"
            "Make sure the probe clip is connected and the PCB is secured.")
            .arg(pointsX).arg(pointsY)
            .arg(sizeX, 0, 'f', 2).arg(sizeY, 0, 'f', 2)
            .arg(originX, 0, 'f', 2).arg(originY, 0, 'f', 2)
            .arg(zTop, 0, 'f', 2).arg(zBottom, 0, 'f', 2)
            .arg(probeFeed, 0, 'f', 0)
            .arg(currentWorkZ, 0, 'f', 2).arg(initialSafeZ, 0, 'f', 2)
            .arg(retractDistance, 0, 'f', 2);
        if (QMessageBox::question(this, tr("Confirm probing"), confirmText,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes)
            return;

        if (!smartManualMotionAllowed()) {
            QMessageBox::warning(this, tr("Probe"),
                tr("Machine state changed. Return to Idle and finish other operations before starting probing."));
            return;
        }
        if (m_smartProbeContactActive) {
            QMessageBox::warning(this, tr("Probe"),
                tr("The probe input became active before probing started (Pn:P). "
                   "Move Z clear of the PCB until the contact indicator turns off, then try again."));
            return;
        }

        if (QPushButton *apply = m_smartUi->button("btnProbeApply"))
            apply->setText(tr("Apply"));
        if (!m_heightMapMode)
            ui->cmdHeightMapMode->setChecked(true);

        m_settingsLoading = true;
        ui->txtHeightMapBorderX->setValue(originX);
        ui->txtHeightMapBorderY->setValue(originY);
        ui->txtHeightMapBorderWidth->setValue(sizeX);
        ui->txtHeightMapBorderHeight->setValue(sizeY);
        ui->txtHeightMapOriginX->setValue(originX);
        ui->txtHeightMapOriginY->setValue(originY);
        ui->txtHeightMapGridX->setValue(pointsX);
        ui->txtHeightMapGridY->setValue(pointsY);
        ui->txtHeightMapGridZTop->setValue(zTop);
        ui->txtHeightMapGridZBottom->setValue(zBottom);
        ui->txtHeightMapProbeFeed->setValue(probeFeed);
        m_settingsLoading = false;

        newHeightmap();
        if (m_currentModel != &m_probeModel) {
            QMessageBox::warning(this, tr("Probe"), tr("Candle could not prepare the height-map program."));
            return;
        }
        if (m_deviceState != DeviceIdle || m_senderState != SenderStopped || m_sdRun) {
            QMessageBox::warning(this, tr("Probe"),
                tr("Machine state changed while preparing the probe program. No probe commands were started."));
            return;
        }

        on_cmdFileSend_clicked();
        showSmartPage(2);
        updateSmartUi();
    });

    auto startSinglePointProbe = [this] {
        const bool toolChangeProbe = m_smartToolChangeReady && !m_smartToolChangePending;
        const bool senderAllowed = toolChangeProbe
            ? (m_senderState == SenderPaused || m_senderState == SenderChangingTool ||
               m_senderState == SenderStopped)
            : (m_senderState == SenderStopped);

        if (!m_currentConnection || !m_currentConnection->isConnected()) {
            QMessageBox::warning(this, tr("Probe Z"), tr("Connect to the GRBL controller first."));
            return;
        }
        const bool smartSequenceAllowed = !m_homing && !m_aborting && !m_reseting &&
            (toolChangeProbe
                ? (m_smartMotionSequence == SmartMotionNone)
                : (m_smartMotionSequence == SmartMotionNone &&
                   !m_smartToolChangePending && !m_smartToolChangeReady));
        if (!senderAllowed || m_sdRun || m_heightMapMode || m_deviceState != DeviceIdle ||
            !smartQueuesHaveOnlyParserQueries(m_commands, m_queue) ||
            !smartSequenceAllowed || m_smartProbeTouchOffPending || m_smartProbeOffsetPending) {
            QMessageBox::warning(this, tr("Probe Z"),
                tr("The machine must be in GRBL Idle state before touching off Z."));
            return;
        }

        const double plate = m_smartUi->numericValue("btnProbePlate");
        const double feed = m_smartUi->numericValue("btnProbeFeed");
        if (!qIsFinite(plate) || plate <= 0.0 || !qIsFinite(feed) || feed <= 0.0)
            return;

        const double fineFeed = qMax(1.0, feed / 10.0);
        const QString confirmText = tr(
            "Probe Z down by up to 20 mm at %1 mm/min.\n"
            "After first contact, Z retracts 1 mm and performs a slow confirmation touch "
            "at %2 mm/min, then retracts another 1 mm.\n"
            "Place the %3 mm probe plate on the PCB and attach the probe clip.")
            .arg(feed, 0, 'f', 0)
            .arg(fineFeed, 0, 'f', 1)
            .arg(plate, 0, 'f', 2);
        if (QMessageBox::question(this, tr("Confirm Z touch-off"), confirmText,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes)
            return;

        const bool stillAllowed = toolChangeProbe
            ? (m_smartToolChangeReady && !m_smartToolChangePending &&
               (m_senderState == SenderPaused || m_senderState == SenderChangingTool ||
                m_senderState == SenderStopped))
            : (m_senderState == SenderStopped && !m_smartToolChangePending &&
               !m_smartToolChangeReady && m_smartMotionSequence == SmartMotionNone);
        if (!m_currentConnection || !m_currentConnection->isConnected() ||
            !stillAllowed || m_smartMotionSequence != SmartMotionNone ||
            m_homing || m_aborting || m_reseting ||
            m_sdRun || m_heightMapMode || m_deviceState != DeviceIdle ||
            !smartQueuesHaveOnlyParserQueries(m_commands, m_queue) ||
            m_smartProbeTouchOffPending || m_smartProbeOffsetPending)
            return;

        storeParserState();
        m_smartProbePlateThickness = plate;
        m_smartProbeFineFeed = fineFeed;
        m_smartProbeTouchOffStage = SmartProbeTouchOffFast;
        m_smartProbeTouchOffPending = true;
        m_smartToolChangeProbed = false;
        m_smartUi->setDetectedZ(tr("probing..."));
        if (toolChangeProbe)
            m_smartUi->updateToolChangeDialog(
                m_smartToolChangeHasJob, tr("Touching off the new tool..."), false);

        const QString command = QString("G21G91G94G38.2Z-20F%1").arg(feed, 0, 'f', 0);
        sendCommand(command, -1, m_settings->showUICommands());
    };
    connect(m_smartUi->button("btnProbeZ"), &QPushButton::clicked,
            this, startSinglePointProbe);

    // Change-tool dialog buttons are created lazily; SmartCncUi binds these
    // handlers when the dialog itself is constructed.
    m_smartUi->setToolChangeHandlers(startSinglePointProbe, [this] {
        if (!m_smartToolChangeReady || !m_smartToolChangeProbed) {
            m_smartUi->showToast(tr("Probe Z before continuing."));
            return;
        }
        if (!m_currentConnection || !m_currentConnection->isConnected()) {
            m_smartUi->showToast(tr("Reconnect to the GRBL controller before resuming."));
            return;
        }

        // A probe command ACK can arrive before the final Z retract has
        // physically stopped. Resume only once GRBL is Idle and no motion
        // commands remain (the harmless periodic $G query is allowed).
        if (m_deviceState != DeviceIdle ||
            !smartQueuesHaveOnlyParserQueries(m_commands, m_queue) ||
            m_smartMotionSequence != SmartMotionNone ||
            m_smartProbeTouchOffPending || m_smartProbeOffsetPending ||
            m_aborting || m_reseting) {
            m_smartUi->showToast(
                tr("Wait for the Z retract to finish and GRBL to report Idle before resuming."));
            return;
        }

        const bool resumeJob = m_smartToolChangeHasJob;
        m_smartUi->hideToolChangeDialog();
        m_smartToolChangeReady = false;
        m_smartToolChangePending = false;
        m_smartToolChangeProbed = false;
        m_smartToolChangeHasJob = false;

        if (resumeJob) {
            if (ui->cmdFilePause->isChecked() && ui->cmdFilePause->isEnabled())
                ui->cmdFilePause->click();
            else if (m_senderState == SenderPaused || m_senderState == SenderChangingTool)
                on_cmdFilePause_clicked(false);
        }
        updateSmartUi();
    });

    connect(m_smartUi->button("btnProbeCancel"), &QPushButton::clicked, this, [this] {
        if (!m_heightMapMode || m_senderState == SenderStopped ||
            m_senderState == SenderStopping || m_aborting || m_reseting)
            return;

        if (!m_currentConnection || !m_currentConnection->isConnected()) {
            QMessageBox::warning(this, tr("Height map"),
                tr("Cannot cancel probing because the GRBL controller is disconnected."));
            return;
        }

        // Cancel is an immediate one-touch abort, not an M2 command queued
        // behind the remaining probe points. Reuse Candle's safe abort monitor:
        // feed-hold first, wait for motion to become stationary, then GRBL reset
        // clears both the controller buffer and the sender's pending commands.
        m_aborting = true;
        setSenderState(SenderStopping);
        m_currentConnection->send("!");
        ui->cmdHold->setChecked(true);
        m_smartUi->showToast(
            tr("Height-map cancellation requested. Stopping motion; re-home before the next machining job."));
        updateSmartUi();

        // Do not reset from the cached device state immediately after feed-hold.
        // The normal status monitor waits for two identical position reports
        // before resetting, whether GRBL reports Hold or has already reached Idle.
    });

    connect(m_smartUi->button("btnProbeApply"), &QPushButton::clicked, this, [this] {
        if (!m_heightMapMode || m_senderState != SenderStopped || m_sdRun ||
            m_smartMotionSequence != SmartMotionNone || m_smartToolChangePending ||
            m_smartToolChangeReady || m_smartProbeTouchOffPending || m_smartProbeOffsetPending) {
            QMessageBox::information(this, tr("Height map"),
                tr("Finish the probing cycle before applying the height map."));
            return;
        }

        int completedPoints = 0;
        const int totalPoints = m_heightMapModel.rowCount() * m_heightMapModel.columnCount();
        for (int row = 0; row < m_heightMapModel.rowCount(); ++row) {
            for (int col = 0; col < m_heightMapModel.columnCount(); ++col) {
                const QVariant value = m_heightMapModel.data(
                    m_heightMapModel.index(row, col), Qt::UserRole);
                if (value.isValid() && !qIsNaN(value.toDouble()))
                    ++completedPoints;
            }
        }
        if (totalPoints <= 0 || completedPoints != totalPoints) {
            QMessageBox::warning(this, tr("Height map"),
                tr("The height map is incomplete (%1 of %2 points). Probe all points before applying it.")
                    .arg(completedPoints).arg(totalPoints));
            return;
        }

        if (m_programModel.rowCount() <= 1) {
            QMessageBox::information(this, tr("Height map"),
                tr("Load a G-code program before applying compensation."));
            ui->cmdHeightMapMode->setChecked(false);
            showSmartPage(0);
            return;
        }

        ui->cmdHeightMapMode->setChecked(false);
        if (!ui->chkHeightMapUse->isChecked() && ui->chkHeightMapUse->isEnabled())
            ui->chkHeightMapUse->click();

        // The compensated program is parsed by Candle into m_codeDrawer.
        // The legacy visualizer dock is hidden in Smart UI mode, so explicitly
        // fit and redraw the active drawer after moving to the JOB page.
        if (!ui->chkHeightMapUse->isChecked() ||
            m_currentModel != &m_programHeightmapModel ||
            m_currentDrawer != m_codeDrawer) {
            QMessageBox::warning(this, tr("Height map"),
                tr("Height-map compensation could not be applied to the loaded G-code program."));
            showSmartPage(2);
            return;
        }

        m_codeDrawer->update();
        ui->glwVisualizer->updateModelBounds(m_codeDrawer);
        showSmartPage(3);
        ui->glwVisualizer->setUpdatesEnabled(!isMinimized());
        ui->glwVisualizer->fitDrawable(m_codeDrawer);
        ui->glwVisualizer->update();

        if (QPushButton *apply = m_smartUi->button("btnProbeApply"))
            apply->setText(tr("Applied"));
    });

    connect(m_smartUi->button("btnProbeClear"), &QPushButton::clicked, this, [this] {
        if (m_senderState != SenderStopped || m_sdRun ||
            m_smartMotionSequence != SmartMotionNone || m_smartToolChangePending ||
            m_smartToolChangeReady || m_smartProbeTouchOffPending || m_smartProbeOffsetPending) {
            QMessageBox::warning(this, tr("Height map"),
                tr("Stop the current operation before clearing probe data."));
            return;
        }
        if (!m_heightMapMode)
            ui->cmdHeightMapMode->setChecked(true);
        newHeightmap();
        if (m_heightMapMode)
            ui->cmdHeightMapMode->setChecked(false);
        if (QPushButton *apply = m_smartUi->button("btnProbeApply"))
            apply->setText(tr("Apply"));
        updateSmartUi();
    });

    // JOB controls use Candle's existing sender and GRBL command queues.
    connect(m_smartUi->button("btnJobStart"), &QPushButton::clicked, this, [this, smartManualMotionAllowed] {
        if (!m_currentConnection || !m_currentConnection->isConnected()) {
            QMessageBox::information(this, tr("Job"), tr("Connect the controller and wait for GRBL Idle."));
            return;
        }
        if (!smartManualMotionAllowed()) {
            QMessageBox::information(this, tr("Job"),
                tr("Finish the current job, probe, or machine movement and wait for GRBL Idle."));
            return;
        }
        if (m_heightMapMode || m_smartMotionSequence != SmartMotionNone ||
            m_smartToolChangePending || m_smartToolChangeReady ||
            m_smartProbeTouchOffPending || m_smartProbeOffsetPending) {
            QMessageBox::information(this, tr("Job"),
                tr("Finish the current probing or machine movement workflow first."));
            return;
        }
        if (m_programModel.rowCount() <= 1) {
            QMessageBox::information(this, tr("Job"), tr("Load a G-code file first."));
            showSmartPage(0);
            return;
        }
        const QString programName = QFileInfo(m_programFileName).fileName();
        const QString confirmText = tr(
            "Start %1? Verify the PCB is clamped, the tool is secure, "
            "and the work origin and height map are correct.")
            .arg(programName.isEmpty() ? tr("this G-code program") : programName);
        if (QMessageBox::question(this, tr("Confirm job start"), confirmText,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes)
            return;

        if (smartManualMotionAllowed())
            on_cmdFileSend_clicked();
        else
            QMessageBox::warning(this, tr("Job"),
                tr("Machine state changed. Return to GRBL Idle before starting the job."));
    });

    connect(m_smartUi->button("btnJobPause"), &QPushButton::clicked, this, [this] {
        if (!m_currentConnection || !m_currentConnection->isConnected() ||
            m_senderState != SenderTransferring || m_sdRun ||
            ui->cmdHold->isChecked())
            return;

        // Stop Candle from streaming any new G-code, then issue GRBL's
        // real-time feed hold so the machine stops motion immediately.
        if (ui->cmdFilePause->isEnabled())
            ui->cmdFilePause->click();
        m_currentConnection->send("!");
        ui->cmdHold->setChecked(true);
        m_smartUi->showToast(tr("Pausing job..."));
        updateSmartUi();
    });

    connect(m_smartUi->button("btnJobResume"), &QPushButton::clicked, this, [this] {
        if (m_smartToolChangeReady) {
            m_smartUi->showToast(tr("Probe Z and Resume in the Change Tool dialog."));
            return;
        }
        if (!m_currentConnection || !m_currentConnection->isConnected())
            return;

        // The hidden Candle pause button can be disabled while SenderPausing.
        // Restore the sender state directly before releasing GRBL's feed hold.
        if (m_senderState == SenderPausing || m_senderState == SenderPaused ||
            m_senderState == SenderChangingTool) {
            ui->cmdFilePause->setChecked(false);
            on_cmdFilePause_clicked(false);
        }

        if (ui->cmdHold->isChecked()) {
            ui->cmdHold->click(); // Sends GRBL real-time resume (~).
        } else if (m_senderState == SenderPaused || m_senderState == SenderPausing) {
            // Defensive fallback for a sender-only pause.
            ui->cmdFilePause->setChecked(false);
            on_cmdFilePause_clicked(false);
        }
        updateSmartUi();
    });

    connect(m_smartUi->button("btnJobAbort"), &QPushButton::clicked, this, [this] {
        if (m_smartMotionSequence == SmartMotionAreaCheck ||
            m_smartMotionSequence == SmartMotionToolChangeLift ||
            m_smartToolChangePending || m_smartToolChangeReady) {
            const QString operation = m_smartMotionSequence == SmartMotionAreaCheck
                ? tr("area check") : tr("tool change");
            if (QMessageBox::question(this, tr("Stop operation"),
                    tr("Stop the current %1? GRBL will be reset and the machine may need homing.")
                        .arg(operation),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
                m_smartMotionSequence = SmartMotionNone;
                m_smartMotionCompletionCommand.clear();
                m_smartMotionAwaitingIdle = false;
                m_smartToolChangePending = false;
                m_smartToolChangeReady = false;
                m_smartToolChangeProbed = false;
                m_smartToolChangeHasJob = false;
                m_smartProbeTouchOffPending = false;
                m_smartUi->hideToolChangeDialog();
                grblReset();
                m_smartUi->showToast(tr("Operation stopped - re-home before machining."));
            }
            return;
        }

        if (m_senderState == SenderStopped || m_senderState == SenderStopping)
            return;
        if (QMessageBox::question(this, tr("Abort job"),
                tr("Abort this job immediately? GRBL will stop the motion, clear buffered commands, "
                   "and reset the controller. Re-home the machine before the next job if required."),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
            if (!m_currentConnection || !m_currentConnection->isConnected())
                return;

            // Use Candle's existing safe-abort monitor: feed-hold first, wait
            // until machine coordinates stop changing, then GRBL soft-reset.
            // This avoids placing M2 behind already-buffered G-code.
            m_aborting = true;
            setSenderState(SenderStopping);
            m_currentConnection->send("!");
            ui->cmdHold->setChecked(true);
            m_smartUi->showToast(tr("Abort requested. Stopping motion and clearing the controller..."));
            updateSmartUi();
        }
    });

    connect(m_smartUi->button("btnCheckArea"), &QPushButton::clicked, this, [this, smartManualMotionAllowed] {
        if (!m_currentConnection || !m_currentConnection->isConnected()) {
            QMessageBox::warning(this, tr("Check area"),
                tr("Connect the controller and wait for GRBL Idle before checking the area."));
            return;
        }
        if (!smartManualMotionAllowed()) {
            QMessageBox::warning(this, tr("Check area"),
                tr("Finish the current job, probe, or movement operation and wait for GRBL Idle."));
            return;
        }
        if (m_heightMapMode || m_smartMotionSequence != SmartMotionNone ||
            m_smartToolChangePending || m_smartToolChangeReady ||
            m_smartProbeTouchOffPending || m_smartProbeOffsetPending) {
            QMessageBox::warning(this, tr("Check area"),
                tr("Finish the current probing or machine movement workflow first."));
            return;
        }
        if (m_programModel.rowCount() <= 1) {
            QMessageBox::information(this, tr("Check area"), tr("Load a G-code file first."));
            showSmartPage(0);
            return;
        }

        const QVector3D lower = m_codeDrawer->getViewLowerBounds();
        const QVector3D upper = m_codeDrawer->getViewUpperBounds();
        if (!qIsFinite(lower.x()) || !qIsFinite(lower.y()) ||
            !qIsFinite(upper.x()) || !qIsFinite(upper.y()) ||
            upper.x() <= lower.x() || upper.y() <= lower.y()) {
            QMessageBox::warning(this, tr("Check area"),
                tr("The loaded toolpath has no valid two-dimensional XY area to check."));
            return;
        }

        const double sizeX = upper.x() - lower.x();
        const double sizeY = upper.y() - lower.y();

        // Lift Z by exactly 10 mm relative to its current machine position.
        // An absolute work-coordinate Z10 can map to the upper limit when a
        // G92 or work offset is active, so never use it for this clearance move.
        const double machineZ = toMetric(ui->txtMPosZ->value());
        const double configuredZBound = m_settings->machineBounds().z();
        const double upperMachineZ = configuredZBound < 0.0 ? 0.0 : configuredZBound;
        const double availableZ = upperMachineZ - machineZ;
        if (!qIsFinite(machineZ) || !qIsFinite(availableZ) || availableZ < 12.0) {
            QMessageBox::warning(this, tr("Check area"),
                tr("Check Area needs 10 mm of upward Z travel plus a 2 mm safety margin. "
                   "The current position does not have enough verified clearance."));
            return;
        }

        const QString confirmText = tr(
            "Check the loaded job outline (%1 x %2 mm)?\n"
            "The spindle will turn off, Z will lift exactly 10 mm from its current "
            "machine position, and the tool will trace the XY boundary.\n"
            "At least 2 mm of clearance from the configured upper Z limit will remain.")
            .arg(sizeX, 0, 'f', 2).arg(sizeY, 0, 'f', 2);
        if (QMessageBox::question(this, tr("Confirm area check"), confirmText,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes)
            return;

        if (!smartManualMotionAllowed())
            return;

        storeParserState();
        QStringList commands;
        commands << "G21G91G94M5G0Z10"
                 << "G90"
                 << QString("G0X%1Y%2").arg(lower.x(), 0, 'f', 3).arg(lower.y(), 0, 'f', 3)
                 << QString("G0X%1Y%2").arg(upper.x(), 0, 'f', 3).arg(lower.y(), 0, 'f', 3)
                 << QString("G0X%1Y%2").arg(upper.x(), 0, 'f', 3).arg(upper.y(), 0, 'f', 3)
                 << QString("G0X%1Y%2").arg(lower.x(), 0, 'f', 3).arg(upper.y(), 0, 'f', 3)
                 << QString("G0X%1Y%2").arg(lower.x(), 0, 'f', 3).arg(lower.y(), 0, 'f', 3);

        const QStringList restoreLines = m_storedParserStatus.split('\n');
        for (const QString &line : restoreLines)
            if (!line.trimmed().isEmpty())
                commands << line.trimmed();

        if (commands.isEmpty())
            return;
        m_smartMotionSequence = SmartMotionAreaCheck;
        m_smartMotionCompletionCommand = commands.last();
        m_smartMotionAwaitingIdle = false;
        ui->cmdSpindle->setChecked(false);
        sendCommands(commands.join('\n'), -1);
        m_smartUi->showToast(tr("Checking loaded job area..."));
    });

    connect(m_smartUi->button("btnToolChange"), &QPushButton::clicked, this, [this] {
        if (!m_currentConnection || !m_currentConnection->isConnected()) {
            QMessageBox::warning(this, tr("Change tool"), tr("Connect the GRBL controller first."));
            return;
        }
        if (m_deviceState == DeviceAlarm || m_deviceState == DeviceDoor0 ||
            m_deviceState == DeviceDoor1 || m_deviceState == DeviceDoor2 ||
            m_deviceState == DeviceDoor3 || m_deviceState == DeviceHold0 ||
            m_deviceState == DeviceHold1 || ui->cmdHold->isChecked() || m_heightMapMode ||
            m_smartMotionSequence != SmartMotionNone || m_smartToolChangePending ||
            m_smartToolChangeReady || m_smartProbeTouchOffPending ||
            m_smartProbeOffsetPending || m_sdRun) {
            QMessageBox::warning(this, tr("Change tool"),
                tr("Resolve the current alarm, probing or machine movement first."));
            return;
        }

        const bool hasJob = m_senderState != SenderStopped;
        const bool machineStateReady = hasJob
            ? (m_deviceState == DeviceIdle || m_deviceState == DeviceRun ||
               m_deviceState == DeviceQueue)
            : (m_deviceState == DeviceIdle);
        if (!machineStateReady) {
            QMessageBox::warning(this, tr("Change tool"),
                tr("Wait for GRBL to report Idle or an active job state before changing the tool."));
            return;
        }
        const bool supportedSenderState =
            m_senderState == SenderStopped || m_senderState == SenderTransferring ||
            m_senderState == SenderPausing || m_senderState == SenderPaused ||
            m_senderState == SenderChangingTool;
        if (!supportedSenderState) {
            QMessageBox::warning(this, tr("Change tool"),
                tr("Wait until the current sender operation can be paused."));
            return;
        }
        if (!hasJob && (m_deviceState != DeviceIdle ||
                        !m_commands.isEmpty() || !m_queue.isEmpty())) {
            QMessageBox::warning(this, tr("Change tool"),
                tr("Wait until GRBL is Idle before starting a tool change."));
            return;
        }

        if (QMessageBox::question(this, tr("Confirm tool change"),
                tr("Stop the spindle and raise Z by up to 10 mm to create tool-change clearance?\n"
                   "No homing cycle or XY movement will run. The lift is limited by the configured "
                   "Z travel, keeping at least 2 mm from the upper machine limit."),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;

        const bool stillHasJob = m_senderState != SenderStopped;
        const bool stillMachineStateReady = stillHasJob
            ? (m_deviceState == DeviceIdle || m_deviceState == DeviceRun ||
               m_deviceState == DeviceQueue)
            : (m_deviceState == DeviceIdle);
        const bool stillSupportedSenderState =
            m_senderState == SenderStopped || m_senderState == SenderTransferring ||
            m_senderState == SenderPausing || m_senderState == SenderPaused ||
            m_senderState == SenderChangingTool;
        if (!m_currentConnection || !m_currentConnection->isConnected() || m_sdRun ||
            !stillSupportedSenderState || !stillMachineStateReady || m_heightMapMode ||
            m_smartMotionSequence != SmartMotionNone || m_smartToolChangePending ||
            m_smartToolChangeReady || m_smartProbeTouchOffPending ||
            m_smartProbeOffsetPending || m_homing || m_aborting || m_reseting ||
            m_deviceState == DeviceAlarm || m_deviceState == DeviceDoor0 ||
            m_deviceState == DeviceDoor1 || m_deviceState == DeviceDoor2 ||
            m_deviceState == DeviceDoor3 || m_deviceState == DeviceHold0 ||
            m_deviceState == DeviceHold1 || ui->cmdHold->isChecked() ||
            (!stillHasJob && (m_deviceState != DeviceIdle ||
                              !m_commands.isEmpty() || !m_queue.isEmpty()))) {
            QMessageBox::warning(this, tr("Change tool"),
                tr("Machine state changed. Resolve the active operation and try again."));
            return;
        }

        m_smartToolChangeHasJob = stillHasJob;
        m_smartToolChangePending = true;
        m_smartToolChangeReady = false;
        m_smartToolChangeProbed = false;

        if (m_senderState == SenderTransferring && ui->cmdFilePause->isEnabled())
            ui->cmdFilePause->click();

        m_smartUi->showToast(stillHasJob
            ? tr("Pausing job at a safe point before tool change...")
            : tr("Preparing tool-change position..."));
        updateSmartUi();
    });

    // The customer-facing Smart CNC UI has one fixed Light Workshop theme.
    m_smartUi->applyTheme();

    // Reapply the fixed palette after the first event-loop/layout pass so
    // all Smart CNC pages and standard Qt popups use the same light palette.
    QTimer::singleShot(0, this, [this] {
        if (m_smartUi)
            m_smartUi->applyTheme();
    });

    // Poll only the presentation layer; Candle remains the source of truth for machine state.
    QTimer *refresh = new QTimer(this);
    refresh->setInterval(250);
    connect(refresh, &QTimer::timeout, this, &frmMain::updateSmartUi);
    refresh->start();

    updateSmartUi();
}

void frmMain::showSmartPage(int page)
{
    if (!m_smartUi)
        return;

    m_smartUi->showPage(page);

    QWidget *targetHost = page == 3 ? m_smartUi->visualizerHost() : nullptr;
    const bool visualizerPage = page == 3;
    ui->glwVisualizer->setUpdatesEnabled(visualizerPage);

    if (!targetHost)
        return;

    QWidget *oldParent = ui->glwVisualizer->parentWidget();
    if (oldParent != targetHost) {
        if (oldParent && oldParent->layout())
            oldParent->layout()->removeWidget(ui->glwVisualizer);
        ui->glwVisualizer->setParent(targetHost);
        if (targetHost->layout())
            targetHost->layout()->addWidget(ui->glwVisualizer);
    }

    ui->glwVisualizer->show();
    ui->glwVisualizer->update();
}

void frmMain::updateSmartUi()
{
    if (!m_smartUi) return;

    const bool connected = m_currentConnection && m_currentConnection->isConnected();

    // Start tool-change positioning only after the sender has drained and GRBL is Idle.
    if (m_smartToolChangePending && m_smartMotionSequence == SmartMotionNone &&
        connected && m_deviceState == DeviceIdle && m_commands.isEmpty() && m_queue.isEmpty()) {
        if (m_smartToolChangeHasJob && m_senderState == SenderStopped) {
            m_smartToolChangeHasJob = false;
            m_smartUi->showToast(tr("Job finished. Continuing as a standalone tool change."));
        }
        const bool senderReady = m_smartToolChangeHasJob
            ? (m_senderState == SenderPaused || m_senderState == SenderChangingTool)
            : (m_senderState == SenderStopped);
        const bool machineReady = m_deviceState == DeviceIdle &&
            !ui->cmdHold->isChecked();
        if (senderReady && machineReady) {
            storeParserState();
            ui->cmdSpindle->setChecked(false);

            // Raise Z incrementally for tool clearance. Do not home, touch a
            // limit switch, or move XY. Clamp the lift to the configured Z travel
            // and retain a 2 mm margin below the machine's upper Z reference.
            const double machineZ = toMetric(ui->txtMPosZ->value());
            const double configuredZBound = m_settings->machineBounds().z();
            const double upperMachineZ = configuredZBound < 0.0 ? 0.0 : configuredZBound;
            const double availableZ = upperMachineZ - machineZ;
            const double liftZ = qMin(10.0, availableZ - 2.0);

            if (!qIsFinite(machineZ) || !qIsFinite(availableZ) || liftZ < 0.5) {
                m_smartToolChangePending = false;
                m_smartToolChangeHasJob = false;
                m_smartUi->showToast(
                    tr("Tool change cancelled: insufficient known Z clearance. Check machine Z coordinates and configured travel."));
                return;
            }

            QStringList commands;
            commands << QString("G21G91G94M5G0Z%1").arg(liftZ, 0, 'f', 3);
            const QStringList restoreLines = m_storedParserStatus.split('\n');
            for (const QString &line : restoreLines)
                if (!line.trimmed().isEmpty())
                    commands << line.trimmed();

            m_smartMotionSequence = SmartMotionToolChangeLift;
            m_smartMotionCompletionCommand = commands.last();
            m_smartMotionAwaitingIdle = false;
            sendCommands(commands.join('\n'), -1);
            m_smartUi->showToast(
                tr("Spindle stopped. Raising Z by %1 mm for tool clearance...").arg(liftZ, 0, 'f', 1));
        }
    }

    // A command ACK is not motion completion; wait for GRBL Idle and empty queues.
    if (m_smartMotionSequence != SmartMotionNone && m_smartMotionAwaitingIdle &&
        m_deviceState == DeviceIdle && m_commands.isEmpty() && m_queue.isEmpty()) {
        const SmartMotionSequence completed = m_smartMotionSequence;
        m_smartMotionSequence = SmartMotionNone;
        m_smartMotionCompletionCommand.clear();
        m_smartMotionAwaitingIdle = false;

        if (completed == SmartMotionAreaCheck) {
            m_smartUi->showToast(tr("Area check done"));
        } else if (completed == SmartMotionToolChangeLift) {
            // Z-only incremental lift is complete. Keep XY exactly where it was
            // and show the tool-change dialog; no homing or XY-zero move follows.
            m_smartToolChangePending = false;
            m_smartToolChangeReady = true;
            m_smartToolChangeProbed = false;
            m_smartUi->showToolChangeDialog(
                m_smartToolChangeHasJob,
                tr("Z is raised for clearance. Change the bit, attach the probe clip, then tap Probe Z."),
                false);
        }
    }

    if (!connected && (m_smartMotionSequence != SmartMotionNone ||
                       m_smartToolChangePending || m_smartToolChangeReady)) {
        m_smartMotionSequence = SmartMotionNone;
        m_smartMotionCompletionCommand.clear();
        m_smartMotionAwaitingIdle = false;
        m_smartToolChangePending = false;
        m_smartToolChangeReady = false;
        m_smartToolChangeProbed = false;
        m_smartToolChangeHasJob = false;
        m_smartUi->hideToolChangeDialog();
    }

    QString state = connected ? ui->txtStatus->text() : tr("Not connected");
    if (state.trimmed().isEmpty())
        state = m_deviceStatuses.value(m_deviceState, tr("Unknown"));

    QString hint = connected ? tr("GRBL controller connected") : tr("Connect in Settings");
    if (m_deviceState == DeviceAlarm && !m_smartAlarmMessage.isEmpty()) {
        state = m_smartAlarmStatus.isEmpty() ? tr("Alarm") : m_smartAlarmStatus;
        hint = m_smartAlarmMessage;
    } else if (m_senderState == SenderTransferring || m_senderState == SenderStopping) {
        hint = tr("G-code job running");
    } else if (m_senderState == SenderPausing || m_senderState == SenderPaused || ui->cmdHold->isChecked()) {
        hint = tr("Job paused");
    } else if (m_heightMapMode && m_senderState != SenderStopped) {
        hint = tr("Height-map probing");
    }

    m_smartUi->setStatus(state, hint, connected);
    m_smartUi->setCoordinates(toMetric(ui->txtWPosX->value()), toMetric(ui->txtWPosY->value()),
                              toMetric(ui->txtWPosZ->value()), toMetric(ui->txtMPosX->value()),
                              toMetric(ui->txtMPosY->value()), toMetric(ui->txtMPosZ->value()));

    const int lineCount = qMax(0, m_programModel.rowCount() - 1);
    m_smartUi->setLoadedFile(m_programFileName, lineCount);

    m_smartUi->setSpindleActive(ui->cmdSpindle->isChecked());

    int percent = 0;
    if (m_currentModel && m_currentModel->rowCount() > 1) {
        const int total = m_currentModel->rowCount() - 1;
        percent = qBound(0, (m_fileProcessedCommandIndex * 100) / qMax(1, total), 100);
    }

    QString timeText = lineCount > 0 ? tr("Estimated --") : tr("Ready");
    if (m_senderState == SenderPaused || ui->cmdHold->isChecked()) {
        timeText = tr("Paused");
    } else if (m_senderState == SenderTransferring || m_senderState == SenderPausing ||
               m_senderState == SenderStopping) {
        if (percent > 0 && m_startTime.isValid()) {
            const int elapsedMs = qMax(0, m_startTime.elapsed());
            const int remainingMs = int((double(elapsedMs) * (100 - percent)) / percent);
            timeText = tr("%1 left").arg(QTime(0, 0).addMSecs(remainingMs).toString("hh:mm:ss"));
        } else {
            timeText = tr("Calculating ETA...");
        }
    }
    m_smartUi->setJobProgress(percent, timeText);

    QString sizeText = tr("0.0 x 0.0 mm");
    if (lineCount > 0) {
        const QVector3D lower = m_codeDrawer->getViewLowerBounds();
        const QVector3D upper = m_codeDrawer->getViewUpperBounds();
        if (qIsFinite(lower.x()) && qIsFinite(lower.y()) &&
            qIsFinite(upper.x()) && qIsFinite(upper.y())) {
            sizeText = QString("%1 x %2 mm")
                .arg(qMax(0.0f, upper.x() - lower.x()), 0, 'f', 1)
                .arg(qMax(0.0f, upper.y() - lower.y()), 0, 'f', 1);
        }
    }
    m_smartUi->setJobMetadata(
        sizeText, ui->chkHeightMapUse->isChecked() ? tr("applied") : tr("off"),
        bufferLength());

    int probed = 0;
    const int modelTotalPoints = m_heightMapModel.rowCount() * m_heightMapModel.columnCount();
    for (int row = 0; row < m_heightMapModel.rowCount(); ++row) {
        for (int col = 0; col < m_heightMapModel.columnCount(); ++col) {
            const QVariant value = m_heightMapModel.data(m_heightMapModel.index(row, col), Qt::UserRole);
            if (value.isValid() && !qIsNaN(value.toDouble())) ++probed;
        }
    }
    int totalPoints = modelTotalPoints;
    if (totalPoints <= 0) {
        const double pointsX = m_smartUi->numericValue("btnProbePointsX");
        const double pointsY = m_smartUi->numericValue("btnProbePointsY");
        const int countX = qIsFinite(pointsX) ? qBound(2, qRound(pointsX), 10) : 10;
        const int countY = qIsFinite(pointsY) ? qBound(2, qRound(pointsY), 10) : 10;
        totalPoints = countX * countY;
    }
    const int probePercent = totalPoints > 0 ? (probed * 100) / totalPoints : 0;
    m_smartUi->setHeightMapSummary(
        QString("%1 of %2 points").arg(probed).arg(totalPoints),
        probePercent);

    const bool machineIdle = connected && m_deviceState == DeviceIdle;
    const bool jogMotionAllowed = smartJogMotionAllowed();
    const bool controllerSequenceBusy = m_homing || m_aborting || m_reseting;
    const bool smartSequenceBusy =
        m_smartMotionSequence != SmartMotionNone ||
        m_smartToolChangePending || m_smartToolChangeReady ||
        m_smartProbeTouchOffPending || m_smartProbeOffsetPending;
    const bool motionBusy = controllerSequenceBusy || m_heightMapMode || smartSequenceBusy;
    const bool manualMotionAllowed = machineIdle &&
        m_senderState == SenderStopped && !m_sdRun &&
        smartQueuesHaveOnlyParserQueries(m_commands, m_queue) &&
        !ui->cmdHold->isChecked() && !motionBusy;

    if (QPushButton *pause = m_smartUi->button("btnJobPause")) {
        pause->setText(ui->cmdHold->isChecked() || m_senderState == SenderPaused ? tr("PAUSED") :
                       m_senderState == SenderPausing ? tr("PAUSING") : tr("PAUSE"));
        const bool grblCanPause = m_deviceState != DeviceAlarm &&
            m_deviceState != DeviceDoor0 && m_deviceState != DeviceDoor1 &&
            m_deviceState != DeviceDoor2 && m_deviceState != DeviceDoor3 &&
            m_deviceState != DeviceHold0 && m_deviceState != DeviceHold1 &&
            !ui->cmdHold->isChecked();
        pause->setEnabled(connected && grblCanPause &&
                          m_senderState == SenderTransferring && !motionBusy);
    }
    if (QPushButton *resume = m_smartUi->button("btnJobResume")) {
        const bool grblCanResume = m_deviceState == DeviceIdle ||
            (ui->cmdHold->isChecked() &&
             (m_deviceState == DeviceHold0 || m_deviceState == DeviceHold1));
        resume->setEnabled(connected && grblCanResume && !motionBusy &&
                           (m_senderState == SenderPaused ||
                            m_senderState == SenderChangingTool ||
                            ui->cmdHold->isChecked()));
    }
    if (QPushButton *start = m_smartUi->button("btnJobStart"))
        start->setEnabled(manualMotionAllowed && lineCount > 0);
    if (QPushButton *abort = m_smartUi->button("btnJobAbort"))
        abort->setEnabled((!m_heightMapMode &&
                           (m_smartMotionSequence != SmartMotionNone ||
                            m_smartToolChangePending || m_smartToolChangeReady)) ||
                          (m_senderState != SenderStopped && m_senderState != SenderStopping &&
                           !m_heightMapMode));
    if (QPushButton *check = m_smartUi->button("btnCheckArea"))
        check->setEnabled(manualMotionAllowed && lineCount > 0);
    if (QPushButton *tool = m_smartUi->button("btnToolChange")) {
        const bool senderCanPause =
            m_senderState == SenderStopped || m_senderState == SenderTransferring ||
            m_senderState == SenderPausing || m_senderState == SenderPaused ||
            m_senderState == SenderChangingTool;
        const bool grblNotHeld = m_deviceState != DeviceAlarm &&
            m_deviceState != DeviceDoor0 && m_deviceState != DeviceDoor1 &&
            m_deviceState != DeviceDoor2 && m_deviceState != DeviceDoor3 &&
            m_deviceState != DeviceHold0 && m_deviceState != DeviceHold1 &&
            !ui->cmdHold->isChecked();
        const bool machineStateReady = m_senderState == SenderStopped
            ? (machineIdle && smartQueuesHaveOnlyParserQueries(m_commands, m_queue))
            : (m_deviceState == DeviceIdle || m_deviceState == DeviceRun ||
               m_deviceState == DeviceQueue);
        tool->setEnabled(connected && grblNotHeld && machineStateReady &&
                         senderCanPause && !controllerSequenceBusy && !m_heightMapMode &&
                         m_smartMotionSequence == SmartMotionNone &&
                         !m_smartToolChangePending && !m_smartToolChangeReady &&
                         !m_smartProbeTouchOffPending && !m_smartProbeOffsetPending && !m_sdRun);
    }

    const bool workflowClear = !controllerSequenceBusy &&
        smartQueuesHaveOnlyParserQueries(m_commands, m_queue) &&
        !m_heightMapMode && m_smartMotionSequence == SmartMotionNone && !m_smartToolChangePending &&
        !m_smartToolChangeReady && !m_smartProbeTouchOffPending &&
        !m_smartProbeOffsetPending;
    if (QPushButton *home = m_smartUi->button("btnHome"))
        home->setEnabled(connected && workflowClear && m_senderState == SenderStopped &&
                         !m_sdRun && !ui->cmdHold->isChecked() &&
                         (m_deviceState == DeviceIdle || m_deviceState == DeviceAlarm));
    // Reset (Ctrl+X) and Alarm Unlock ($X) are separate GRBL operations.
    // Keep Unlock available after a completed reset even while the abort
    // monitor is waiting to restore parser state after the controller unlocks.
    const bool alarmUnlockReady = connected &&
        m_deviceState == DeviceAlarm &&
        m_senderState == SenderStopped &&
        !m_sdRun && !m_reseting && m_resetCompleted && !m_homing &&
        !m_heightMapMode &&
        m_smartMotionSequence == SmartMotionNone &&
        !m_smartToolChangePending && !m_smartToolChangeReady &&
        !m_smartProbeTouchOffPending && !m_smartProbeOffsetPending &&
        smartQueuesHaveOnlyParserQueries(m_commands, m_queue);
    if (QPushButton *unlock = m_smartUi->button("btnUnlock"))
        unlock->setEnabled(alarmUnlockReady);
    if (QPushButton *reset = m_smartUi->button("btnReset"))
        reset->setEnabled(connected);
    if (QPushButton *spindle = m_smartUi->button("btnSpindle"))
        spindle->setEnabled(manualMotionAllowed);

    const QStringList jogNames = {
        "btnJogNW","btnJogYPlus","btnJogNE","btnJogZPlus",
        "btnJogXMinus","btnJogStop","btnJogXPlus","btnJogZMinus",
        "btnJogSW","btnJogYMinus","btnJogSE"
    };
    for (const QString &name : jogNames) {
        if (name == "btnJogStop") continue;
        if (QPushButton *button = m_smartUi->button(name))
            button->setEnabled(jogMotionAllowed);
    }
    if (QPushButton *stopJog = m_smartUi->button("btnJogStop"))
        stopJog->setEnabled(connected && !m_sdRun && !controllerSequenceBusy && !m_heightMapMode &&
                            m_senderState == SenderStopped &&
                            m_smartMotionSequence == SmartMotionNone &&
                            !m_smartToolChangePending && !m_smartToolChangeReady &&
                            !m_smartProbeTouchOffPending && !m_smartProbeOffsetPending &&
                            (m_deviceState == DeviceIdle || m_deviceState == DeviceJog));
    const QStringList stepButtons = {
        "btnStepXY_0.01", "btnStepXY_0.1", "btnStepXY_1",
        "btnStepXY_5", "btnStepXY_10", "btnStepZ_0.01",
        "btnStepZ_0.1", "btnStepZ_1", "btnStepZ_5"
    };
    for (const QString &name : stepButtons) {
        if (QPushButton *step = m_smartUi->button(name))
            step->setEnabled(jogMotionAllowed);
    }
    if (QPushButton *feed = m_smartUi->button("btnJogFeed"))
        feed->setEnabled(jogMotionAllowed);
    if (QPushButton *softStop = m_smartUi->button("btnEmergencyStop"))
        softStop->setEnabled(connected);

    // Height-map probing is generated from its own native probe model and
    // does not require a G-code job to be loaded. A job is only required
    // later when the completed map is applied to program compensation.
    if (QPushButton *probeStart = m_smartUi->button("btnProbeStart"))
        probeStart->setEnabled(manualMotionAllowed);
    const bool canEditProbe = m_senderState == SenderStopped && !m_sdRun &&
        !controllerSequenceBusy && !m_heightMapMode && !smartSequenceBusy;
    const QStringList probeFields = {
        "btnProbePlate", "btnProbeSizeX", "btnProbeSizeY", "btnProbePointsX",
        "btnProbePointsY", "btnProbeZTop", "btnProbeZBottom", "btnProbeFeed"
    };
    for (const QString &name : probeFields) {
        if (QPushButton *field = m_smartUi->button(name))
            field->setEnabled(canEditProbe);
    }
    if (QPushButton *probeZ = m_smartUi->button("btnProbeZ"))
        probeZ->setEnabled(manualMotionAllowed);
    if (QPushButton *probeCancel = m_smartUi->button("btnProbeCancel"))
        probeCancel->setEnabled(m_heightMapMode && m_senderState != SenderStopped &&
                                m_senderState != SenderStopping);
    if (QPushButton *probeApply = m_smartUi->button("btnProbeApply"))
        probeApply->setEnabled(m_heightMapMode && m_senderState == SenderStopped &&
                               !m_sdRun && !smartSequenceBusy &&
                               totalPoints > 0 && probed == totalPoints);
    if (QPushButton *probeClear = m_smartUi->button("btnProbeClear"))
        probeClear->setEnabled(m_senderState == SenderStopped && !m_sdRun &&
                               m_smartMotionSequence == SmartMotionNone &&
                               !m_smartToolChangePending && !m_smartToolChangeReady &&
                               !m_smartProbeTouchOffPending && !m_smartProbeOffsetPending);

    if (QPushButton *zeroXY = m_smartUi->button("btnZeroXY"))
        zeroXY->setEnabled(manualMotionAllowed);
    if (QPushButton *zeroZ = m_smartUi->button("btnZeroZ"))
        zeroZ->setEnabled(manualMotionAllowed);
    if (QPushButton *goZero = m_smartUi->button("btnGoXYZero"))
        goZero->setEnabled(manualMotionAllowed);
}
