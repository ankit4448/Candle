#include "frmmain.h"
#include "ui_frmmain.h"
#include "smartcncui.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QListWidget>
#include <QListWidgetItem>
#include <QLayout>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QTableView>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QDockWidget>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QtMath>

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
    if (ui->glwVisualizer->parentWidget() &&
        ui->glwVisualizer->parentWidget()->layout()) {
        ui->glwVisualizer->parentWidget()->layout()->removeWidget(ui->glwVisualizer);
    }
    ui->glwVisualizer->setParent(m_smartUi->visualizerHost());
    if (m_smartUi->visualizerHost()->layout())
        m_smartUi->visualizerHost()->layout()->addWidget(ui->glwVisualizer);
    ui->glwVisualizer->setUpdatesEnabled(true);
    ui->glwVisualizer->show();

    // Keep the actual editable height-map table and its existing model.
    if (ui->tblHeightMap->parentWidget() &&
        ui->tblHeightMap->parentWidget()->layout()) {
        ui->tblHeightMap->parentWidget()->layout()->removeWidget(ui->tblHeightMap);
    }
    ui->tblHeightMap->setParent(m_smartUi->heightMapHost());
    if (m_smartUi->heightMapHost()->layout())
        m_smartUi->heightMapHost()->layout()->addWidget(ui->tblHeightMap);
    ui->tblHeightMap->setVisible(true);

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
            });
    }

    // File selection and loading use Candle's existing parser and model.
    auto loadRecentProgram = [this](const QString &path) {
        if (path.isEmpty() || m_senderState != SenderStopped || m_sdRun || m_heightMapMode)
            return;
        if (!saveChanges(false))
            return;

        const QFileInfo info(path);
        if (!info.exists() || !info.isFile()) {
            QMessageBox::warning(this, qApp->applicationDisplayName(),
                tr("This recent G-code file is no longer available:\n%1").arg(path));
            m_recentFiles.removeAll(path);
            updateRecentFilesMenu();
            updateSmartUi();
            return;
        }

        m_lastFolder = info.absolutePath();
        addRecentFile(path);
        updateRecentFilesMenu();
        loadFile(path);
        showSmartPage(3);
        updateSmartUi();
    };

    connect(m_smartUi->button("btnOpenFile"), &QPushButton::clicked, this, [this] {
        if (m_senderState != SenderStopped || m_sdRun || m_heightMapMode)
            return;
        if (!saveChanges(false))
            return;

        const QString fileName = QFileDialog::getOpenFileName(
            this, tr("Open G-code"), m_lastFolder,
            tr("G-Code files (*.nc *.ncc *.ngc *.tap *.txt *.gcode);;All files (*.*)"));
        if (fileName.isEmpty())
            return;

        const QFileInfo info(fileName);
        if (!info.exists() || !info.isFile()) {
            QMessageBox::warning(this, qApp->applicationDisplayName(),
                tr("The selected G-code file is not available:\n%1").arg(fileName));
            return;
        }

        m_lastFolder = info.absolutePath();
        addRecentFile(fileName);
        updateRecentFilesMenu();
        loadFile(fileName);
        showSmartPage(3);
        updateSmartUi();
    });

    QListWidget *recentFiles = m_smartUi->recentFilesList();
    if (recentFiles) {
        connect(recentFiles, &QListWidget::currentRowChanged, this, [this](int row) {
            QPushButton *load = m_smartUi ? m_smartUi->button("btnLoadRecent") : nullptr;
            const bool allowed = m_senderState == SenderStopped && !m_sdRun && !m_heightMapMode;
            if (load)
                load->setEnabled(allowed && row >= 0);
        });
        connect(recentFiles, &QListWidget::itemDoubleClicked, this,
                [loadRecentProgram](QListWidgetItem *item) {
            if (item)
                loadRecentProgram(item->data(Qt::UserRole).toString());
        });
    }

    connect(m_smartUi->button("btnLoadRecent"), &QPushButton::clicked, this,
            [this, loadRecentProgram] {
        QListWidget *list = m_smartUi->recentFilesList();
        if (list && list->currentItem())
            loadRecentProgram(list->currentItem()->data(Qt::UserRole).toString());
    });

    // Smart UI jog values are always metric, independent of Candle's display-unit setting.
    QDoubleSpinBox *stepXY = m_smartUi->spinBox("spinStepXY");
    QDoubleSpinBox *stepZ = m_smartUi->spinBox("spinStepZ");
    QDoubleSpinBox *jogFeed = m_smartUi->spinBox("spinJogFeed");

    auto sendSmartJog = [this, stepXY, stepZ, jogFeed](double dx, double dy, double dz) {
        if (!m_currentConnection || !m_currentConnection->isConnected() ||
            m_senderState != SenderStopped || m_sdRun || m_deviceState != DeviceIdle)
            return;
        if (!stepXY || !stepZ || !jogFeed)
            return;

        const double stepMm = (dz != 0.0 ? stepZ : stepXY)->value();
        const double feedMm = jogFeed->value();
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
    if (QPushButton *safeZ = m_smartUi->button("btnJogSafeZ")) {
        safeZ->setEnabled(false);
        safeZ->setToolTip(tr("Safe height must be configured and verified before enabling this move."));
    }

    // Machine actions reuse the same slots as Candle's original toolbar.
    connect(m_smartUi->button("btnHome"), &QPushButton::clicked,
            this, &frmMain::on_cmdHome_clicked);
    connect(m_smartUi->button("btnUnlock"), &QPushButton::clicked,
            this, &frmMain::on_cmdUnlock_clicked);
    connect(m_smartUi->button("btnReset"), &QPushButton::clicked,
            this, &frmMain::on_cmdReset_clicked);
    connect(m_smartUi->button("btnSpindle"), &QPushButton::clicked,
            this, [this] { ui->cmdSpindle->click(); });
    connect(m_smartUi->button("btnZeroXY"), &QPushButton::clicked, this, [this] {
        const QString units = m_settings->units() ? "G20" : "G21";
        sendCommand(units + "G92X0Y0", -1, m_settings->showUICommands());
    });
    connect(m_smartUi->button("btnZeroZ"), &QPushButton::clicked, this, [this] {
        const QString units = m_settings->units() ? "G20" : "G21";
        sendCommand(units + "G92Z0", -1, m_settings->showUICommands());
    });
    connect(m_smartUi->button("btnGoXYZero"), &QPushButton::clicked, this, [this] {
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
        if (QMessageBox::question(this, tr("Exit controller"),
                tr("Close the CNC controller application?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
            close();
    });

    // Probe controls configure Candle's own height-map model and generated probe program.
    auto spin = [this](const char *name) {
        return m_smartUi->findChild<QDoubleSpinBox *>(name);
    };
    connect(m_smartUi->button("btnProbeStart"), &QPushButton::clicked, this, [this, spin] {
        if (!m_currentConnection || !m_currentConnection->isConnected()) {
            QMessageBox::warning(this, tr("Probe"), tr("Connect to the GRBL controller first."));
            return;
        }
        if (m_senderState != SenderStopped) {
            QMessageBox::warning(this, tr("Probe"), tr("Stop the current operation before probing."));
            return;
        }
        const int pointsX = spin("spinPointsX")->value();
        const int pointsY = spin("spinPointsY")->value();
        const QString confirmText = tr("Start PCB height-map probing (%1 x %2 points)? Make sure the probe clip is connected and the board is secured.")
            .arg(pointsX).arg(pointsY);
        if (QMessageBox::question(this, tr("Confirm probing"), confirmText,
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;

        if (!m_heightMapMode)
            ui->cmdHeightMapMode->setChecked(true);

        m_settingsLoading = true;
        ui->txtHeightMapBorderX->setValue(ui->txtWPosX->value());
        ui->txtHeightMapBorderY->setValue(ui->txtWPosY->value());
        ui->txtHeightMapBorderWidth->setValue(spin("spinSizeX")->value());
        ui->txtHeightMapBorderHeight->setValue(spin("spinSizeY")->value());
        ui->txtHeightMapOriginX->setValue(ui->txtWPosX->value());
        ui->txtHeightMapOriginY->setValue(ui->txtWPosY->value());
        ui->txtHeightMapGridX->setValue(spin("spinPointsX")->value());
        ui->txtHeightMapGridY->setValue(spin("spinPointsY")->value());
        ui->txtHeightMapGridZTop->setValue(spin("spinZTop")->value());
        ui->txtHeightMapGridZBottom->setValue(spin("spinZBottom")->value());
        ui->txtHeightMapProbeFeed->setValue(spin("spinProbeFeed")->value());
        m_settingsLoading = false;

        newHeightmap();
        if (m_currentModel != &m_probeModel) {
            QMessageBox::warning(this, tr("Probe"), tr("Candle could not enter height-map mode."));
            return;
        }
        on_cmdFileSend_clicked();
        showSmartPage(2);
        updateSmartUi();
    });

    connect(m_smartUi->button("btnProbeCancel"), &QPushButton::clicked, this, [this] {
        if (m_heightMapMode && m_senderState != SenderStopped)
            on_cmdFileAbort_clicked();
        else if (m_heightMapMode)
            on_cmdFileReset_clicked();
    });
    connect(m_smartUi->button("btnProbeApply"), &QPushButton::clicked, this, [this] {
        if (!m_heightMapMode || m_senderState != SenderStopped) {
            QMessageBox::information(this, tr("Height map"),
                tr("Finish the probing cycle before applying the height map."));
            return;
        }
        if (m_programModel.rowCount() <= 1) {
            QMessageBox::information(this, tr("Height map"),
                tr("Load a G-code program before applying the height map."));
            showSmartPage(0);
            return;
        }
        ui->cmdHeightMapMode->setChecked(false);
        if (!ui->chkHeightMapUse->isChecked() && ui->chkHeightMapUse->isEnabled())
            ui->chkHeightMapUse->click();
        showSmartPage(3);
    });
    connect(m_smartUi->button("btnProbeClear"), &QPushButton::clicked, this, [this] {
        if (!m_heightMapMode) ui->cmdHeightMapMode->setChecked(true);
        on_cmdFileReset_clicked();
        updateSmartUi();
    });

    // Single-point touch-off is deliberately disabled until the probe-success
    // response and plate-thickness offset sequence is implemented and tested.
    if (QPushButton *probeZ = m_smartUi->button("btnProbeZ")) {
        probeZ->setEnabled(false);
        probeZ->setToolTip(tr("Single-point touch-off will be enabled after its probe-result and offset sequence is validated."));
    }

    // Job controls route through Candle's existing sender state machine.
    connect(m_smartUi->button("btnJobStart"), &QPushButton::clicked, this, [this] {
        if (m_heightMapMode) {
            QMessageBox::information(this, tr("Job"),
                tr("The controller is in height-map mode. Finish probing and apply the map first."));
            return;
        }
        if (m_programModel.rowCount() <= 1) {
            QMessageBox::information(this, tr("Job"), tr("Load a G-code file first."));
            showSmartPage(0);
            return;
        }
        const QString programName = QFileInfo(m_programFileName).fileName();
        const QString confirmText = tr("Start %1? Verify the PCB is clamped, the tool is secure, and the work origin is correct.")
            .arg(programName.isEmpty() ? tr("this G-code program") : programName);
        if (QMessageBox::question(this, tr("Confirm job start"), confirmText,
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        on_cmdFileSend_clicked();
    });
    connect(m_smartUi->button("btnJobPause"), &QPushButton::clicked, this, [this] {
        if (ui->cmdFilePause->isEnabled()) ui->cmdFilePause->click();
    });
    connect(m_smartUi->button("btnJobResume"), &QPushButton::clicked, this, [this] {
        if (ui->cmdHold->isChecked()) {
            // Release a real-time GRBL feed hold (for example, the header soft stop).
            ui->cmdHold->click();
        } else if (ui->cmdFilePause->isEnabled()) {
            // Resume Candle's normal buffered sender pause.
            ui->cmdFilePause->click();
        }
    });
    connect(m_smartUi->button("btnJobAbort"), &QPushButton::clicked,
            this, &frmMain::on_cmdFileAbort_clicked);

    // Existing machine/serial settings remain available through Candle's settings dialog.
    connect(m_smartUi->button("btnConnectionSettings"), &QPushButton::clicked,
            this, &frmMain::on_actServiceSettings_triggered);

    connect(m_smartUi->button("btnThemeLight"), &QPushButton::clicked, this, [this] {
        m_smartUi->applyTheme(false);
        QSettings settings;
        settings.beginGroup("General");
        settings.setValue("smartThemeDark", false);
    });
    connect(m_smartUi->button("btnThemeDark"), &QPushButton::clicked, this, [this] {
        m_smartUi->applyTheme(true);
        QSettings settings;
        settings.beginGroup("General");
        settings.setValue("smartThemeDark", true);
    });

    QSettings settings;
    settings.beginGroup("General");
    m_smartUi->applyTheme(settings.value("smartThemeDark", false).toBool());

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

    QWidget *targetHost = nullptr;
    if (page == 1)
        targetHost = m_smartUi->jogVisualizerHost();
    else if (page == 3)
        targetHost = m_smartUi->visualizerHost();

    const bool visualizerPage = (page == 1 || page == 3);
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
    QString state = connected ? ui->txtStatus->text() : tr("Not connected");
    if (state.trimmed().isEmpty())
        state = m_deviceStatuses.value(m_deviceState, tr("Unknown"));

    QString hint = connected ? tr("GRBL controller connected") : tr("Connect in Settings");
    if (m_senderState == SenderTransferring || m_senderState == SenderStopping)
        hint = tr("G-code job running");
    else if (m_senderState == SenderPausing || m_senderState == SenderPaused || ui->cmdHold->isChecked())
        hint = tr("Job paused");
    else if (m_heightMapMode && m_senderState != SenderStopped)
        hint = tr("Height-map probing");

    m_smartUi->setStatus(state, hint, connected);
    m_smartUi->setCoordinates(ui->txtWPosX->value(), ui->txtWPosY->value(), ui->txtWPosZ->value(),
                              ui->txtMPosX->value(), ui->txtMPosY->value(), ui->txtMPosZ->value());

    const int lineCount = qMax(0, m_programModel.rowCount() - 1);
    m_smartUi->setLoadedFile(m_programFileName, lineCount);
    m_smartUi->setRecentFiles(m_recentFiles);

    const bool fileActionsAllowed =
        m_senderState == SenderStopped && !m_sdRun && !m_heightMapMode;
    if (QPushButton *open = m_smartUi->button("btnOpenFile"))
        open->setEnabled(fileActionsAllowed);
    if (QPushButton *load = m_smartUi->button("btnLoadRecent")) {
        QListWidget *list = m_smartUi->recentFilesList();
        const QListWidgetItem *selected = list ? list->currentItem() : nullptr;
        const bool hasSelection = selected &&
            !selected->data(Qt::UserRole).toString().isEmpty();
        load->setEnabled(fileActionsAllowed && hasSelection);
    }

    m_smartUi->setSpindleActive(ui->cmdSpindle->isChecked());

    int percent = 0;
    if (m_currentModel && m_currentModel->rowCount() > 1) {
        const int total = m_currentModel->rowCount() - 1;
        percent = qBound(0, (m_fileProcessedCommandIndex * 100) / qMax(1, total), 100);
    }
    const QString elapsed = ui->glwVisualizer->spendTime().toString("hh:mm:ss");
    m_smartUi->setJobProgress(percent, elapsed.isEmpty() ? tr("Ready") : elapsed);

    int probed = 0;
    const int totalPoints = m_heightMapModel.rowCount() * m_heightMapModel.columnCount();
    for (int row = 0; row < m_heightMapModel.rowCount(); ++row) {
        for (int col = 0; col < m_heightMapModel.columnCount(); ++col) {
            const QVariant value = m_heightMapModel.data(m_heightMapModel.index(row, col), Qt::UserRole);
            if (value.isValid() && !qIsNaN(value.toDouble())) ++probed;
        }
    }
    const int probePercent = totalPoints > 0 ? (probed * 100) / totalPoints : 0;
    m_smartUi->setHeightMapSummary(
        totalPoints > 0 ? QString("%1 / %2 points").arg(probed).arg(totalPoints) : tr("Not probed"),
        probePercent);

    if (QPushButton *pause = m_smartUi->button("btnJobPause")) {
        pause->setText(ui->cmdHold->isChecked() || m_senderState == SenderPaused ? tr("PAUSED") :
                       m_senderState == SenderPausing ? tr("PAUSING") : tr("PAUSE"));
    }
    if (QPushButton *resume = m_smartUi->button("btnJobResume"))
        resume->setEnabled(m_senderState == SenderPausing || m_senderState == SenderPaused ||
                           m_senderState == SenderChangingTool || ui->cmdHold->isChecked());
    if (QPushButton *start = m_smartUi->button("btnJobStart"))
        start->setEnabled(connected && m_senderState == SenderStopped && lineCount > 0 && !m_heightMapMode);
    if (QPushButton *abort = m_smartUi->button("btnJobAbort"))
        abort->setEnabled(m_senderState != SenderStopped && m_senderState != SenderStopping);
    const bool machineIdle = connected && m_deviceState == DeviceIdle;
    if (QPushButton *home = m_smartUi->button("btnHome"))
        home->setEnabled(connected && m_senderState == SenderStopped && !m_sdRun &&
                         (m_deviceState == DeviceIdle || m_deviceState == DeviceAlarm));
    if (QPushButton *unlock = m_smartUi->button("btnUnlock"))
        unlock->setEnabled(connected && m_senderState == SenderStopped &&
                           m_deviceState == DeviceAlarm);
    if (QPushButton *reset = m_smartUi->button("btnReset"))
        reset->setEnabled(connected);
    if (QPushButton *spindle = m_smartUi->button("btnSpindle"))
        spindle->setEnabled(machineIdle && m_senderState == SenderStopped && !m_sdRun);
    const QStringList jogNames = {
        "btnJogNW","btnJogYPlus","btnJogNE","btnJogZPlus",
        "btnJogXMinus","btnJogStop","btnJogXPlus","btnJogZMinus",
        "btnJogSW","btnJogYMinus","btnJogSE"
    };
    const bool canJog = machineIdle && m_senderState == SenderStopped && !m_sdRun;
    for (const QString &name : jogNames) {
        if (name == "btnJogStop") continue;
        if (QPushButton *button = m_smartUi->button(name))
            button->setEnabled(canJog);
    }
    if (QPushButton *stopJog = m_smartUi->button("btnJogStop"))
        stopJog->setEnabled(connected && !m_sdRun && m_senderState == SenderStopped &&
                            (m_deviceState == DeviceIdle || m_deviceState == DeviceJog));
    if (QDoubleSpinBox *step = m_smartUi->spinBox("spinStepXY")) step->setEnabled(canJog);
    if (QDoubleSpinBox *step = m_smartUi->spinBox("spinStepZ")) step->setEnabled(canJog);
    if (QDoubleSpinBox *feed = m_smartUi->spinBox("spinJogFeed")) feed->setEnabled(canJog);
    if (QPushButton *softStop = m_smartUi->button("btnEmergencyStop"))
        softStop->setEnabled(connected);
    if (QPushButton *probeStart = m_smartUi->button("btnProbeStart"))
        probeStart->setEnabled(connected && m_senderState == SenderStopped);
    if (QPushButton *probeCancel = m_smartUi->button("btnProbeCancel"))
        probeCancel->setEnabled(m_heightMapMode && m_senderState != SenderStopped);
    if (QPushButton *probeApply = m_smartUi->button("btnProbeApply"))
        probeApply->setEnabled(m_heightMapMode && m_senderState == SenderStopped && totalPoints > 0 && probed == totalPoints);
    if (QPushButton *pause = m_smartUi->button("btnJobPause"))
        pause->setEnabled(connected && !ui->cmdHold->isChecked() &&
                          (m_senderState == SenderTransferring || m_senderState == SenderStopping));
    if (QPushButton *zeroXY = m_smartUi->button("btnZeroXY"))
        zeroXY->setEnabled(machineIdle && m_senderState == SenderStopped && !m_sdRun);
    if (QPushButton *zeroZ = m_smartUi->button("btnZeroZ"))
        zeroZ->setEnabled(machineIdle && m_senderState == SenderStopped && !m_sdRun);
    if (QPushButton *goZero = m_smartUi->button("btnGoXYZero"))
        goZero->setEnabled(machineIdle && m_senderState == SenderStopped && !m_sdRun);
}
