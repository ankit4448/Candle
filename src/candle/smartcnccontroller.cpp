#include "frmmain.h"
#include "ui_frmmain.h"
#include "smartcncui.h"

#include <QCheckBox>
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

    // Smart UI jog increments and feed are metric, independent of Candle's display units.
    QDoubleSpinBox *jogFeed = m_smartUi->spinBox("spinJogFeed");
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

    auto sendSmartJog = [this, jogFeed](double dx, double dy, double dz) {
        if (!m_currentConnection || !m_currentConnection->isConnected() ||
            m_senderState != SenderStopped || m_sdRun || m_deviceState != DeviceIdle)
            return;
        if (!jogFeed)
            return;

        const double stepMm = dz != 0.0
            ? m_smartUi->jogStepZ() : m_smartUi->jogStepXY();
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
    QCheckBox *useLoadedGcode = m_smartUi->findChild<QCheckBox *>("chkUseLoadedGcode");
    if (useLoadedGcode) {
        connect(useLoadedGcode, &QCheckBox::toggled, this, [this](bool useLoaded) {
            if (QDoubleSpinBox *sizeX = m_smartUi->spinBox("spinSizeX"))
                sizeX->setEnabled(!useLoaded && m_senderState == SenderStopped && !m_sdRun);
            if (QDoubleSpinBox *sizeY = m_smartUi->spinBox("spinSizeY"))
                sizeY->setEnabled(!useLoaded && m_senderState == SenderStopped && !m_sdRun);
        });
    }

    connect(m_smartUi->button("btnProbeStart"), &QPushButton::clicked, this, [this, spin, useLoadedGcode] {
        if (!m_currentConnection || !m_currentConnection->isConnected()) {
            QMessageBox::warning(this, tr("Probe"), tr("Connect to the GRBL controller first."));
            return;
        }
        if (m_senderState != SenderStopped || m_sdRun || m_deviceState != DeviceIdle) {
            QMessageBox::warning(this, tr("Probe"),
                tr("The machine must be connected and in GRBL Idle state before probing."));
            return;
        }

        if (m_programModel.rowCount() <= 1) {
            QMessageBox::warning(this, tr("Probe"),
                tr("Load the G-code program before creating its height map. Loading a new program resets previous probe data."));
            showSmartPage(0);
            return;
        }

        double originX = toMetric(ui->txtWPosX->value());
        double originY = toMetric(ui->txtWPosY->value());
        double sizeX = spin("spinSizeX")->value();
        double sizeY = spin("spinSizeY")->value();
        const bool useLoadedBounds = useLoadedGcode && useLoadedGcode->isChecked();

        if (useLoadedBounds) {
            const QVector3D lower = m_codeDrawer->getViewLowerBounds();
            const QVector3D ranges = m_codeDrawer->getViewRanges();
            if (!qIsFinite(lower.x()) || !qIsFinite(lower.y()) ||
                !qIsFinite(ranges.x()) || !qIsFinite(ranges.y()) ||
                ranges.x() <= 0.0 || ranges.y() <= 0.0) {
                QMessageBox::warning(this, tr("Probe"),
                    tr("The loaded G-code does not contain a valid XY toolpath area."));
                return;
            }
            originX = lower.x();
            originY = lower.y();
            sizeX = ranges.x();
            sizeY = ranges.y();
        }

        const double zTop = spin("spinZTop")->value();
        const double zBottom = spin("spinZBottom")->value();
        const double probeFeed = spin("spinProbeFeed")->value();
        const int pointsX = spin("spinPointsX")->value();
        const int pointsY = spin("spinPointsY")->value();

        if (!qIsFinite(sizeX) || !qIsFinite(sizeY) ||
            sizeX <= 0.0 || sizeY <= 0.0 || probeFeed <= 0.0 ||
            pointsX < 2 || pointsY < 2) {
            QMessageBox::warning(this, tr("Probe"), tr("Check the PCB size, grid points and probe feed."));
            return;
        }
        if (zTop <= 0.0 || zBottom >= 0.0 || zTop <= zBottom) {
            QMessageBox::warning(this, tr("Probe"),
                tr("Z top must be above the PCB work zero, and Z bottom must be below it."));
            return;
        }

        const QString areaText = useLoadedBounds
            ? tr("loaded G-code bounds")
            : tr("manual PCB size");
        const QString confirmText = tr(
            "Start PCB height-map probing (%1 x %2 points) using %3, area %4 x %5 mm "
            "from XY (%6, %7)? Z travel: %8 to %9 mm at %10 mm/min. "
            "Make sure the probe clip is connected and the board is secured.")
            .arg(pointsX).arg(pointsY).arg(areaText)
            .arg(sizeX, 0, 'f', 2).arg(sizeY, 0, 'f', 2)
            .arg(originX, 0, 'f', 2).arg(originY, 0, 'f', 2)
            .arg(zTop, 0, 'f', 2).arg(zBottom, 0, 'f', 2)
            .arg(probeFeed, 0, 'f', 0);
        if (QMessageBox::question(this, tr("Confirm probing"), confirmText,
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;

        // Re-check the live machine state after the confirmation dialog.
        if (!m_currentConnection || !m_currentConnection->isConnected() ||
            m_senderState != SenderStopped || m_sdRun || m_deviceState != DeviceIdle) {
            QMessageBox::warning(this, tr("Probe"),
                tr("Machine state changed. Return to Idle before starting the probe cycle."));
            return;
        }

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
            QMessageBox::warning(this, tr("Probe"), tr("Candle could not enter height-map mode."));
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
    connect(m_smartUi->button("btnProbeCancel"), &QPushButton::clicked, this, [this] {
        if (m_heightMapMode && m_senderState != SenderStopped)
            on_cmdFileAbort_clicked();
        else if (m_heightMapMode)
            on_cmdFileReset_clicked();
    });
    connect(m_smartUi->button("btnProbeApply"), &QPushButton::clicked, this, [this] {
        if (!m_heightMapMode || m_senderState != SenderStopped || m_sdRun) {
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
                tr("Height map is ready. Load a G-code program before applying compensation."));
            ui->cmdHeightMapMode->setChecked(false);
            showSmartPage(0);
            return;
        }

        ui->cmdHeightMapMode->setChecked(false);
        if (!ui->chkHeightMapUse->isChecked() && ui->chkHeightMapUse->isEnabled())
            ui->chkHeightMapUse->click();
        showSmartPage(3);
    });
    connect(m_smartUi->button("btnProbeClear"), &QPushButton::clicked, this, [this] {
        if (m_senderState != SenderStopped || m_sdRun) {
            QMessageBox::warning(this, tr("Height map"),
                tr("Stop the current operation before clearing probe data."));
            return;
        }
        if (!m_heightMapMode)
            ui->cmdHeightMapMode->setChecked(true);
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
    m_smartUi->setCoordinates(toMetric(ui->txtWPosX->value()), toMetric(ui->txtWPosY->value()),
                              toMetric(ui->txtWPosZ->value()), toMetric(ui->txtMPosX->value()),
                              toMetric(ui->txtMPosY->value()), toMetric(ui->txtMPosZ->value()));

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
    const QStringList stepButtons = {
        "btnStepXY_0.01", "btnStepXY_0.1", "btnStepXY_1",
        "btnStepXY_5", "btnStepXY_10", "btnStepZ_0.01",
        "btnStepZ_0.1", "btnStepZ_1", "btnStepZ_5"
    };
    for (const QString &name : stepButtons) {
        if (QPushButton *step = m_smartUi->button(name))
            step->setEnabled(canJog);
    }
    if (QDoubleSpinBox *feed = m_smartUi->spinBox("spinJogFeed"))
        feed->setEnabled(canJog);
    if (QPushButton *softStop = m_smartUi->button("btnEmergencyStop"))
        softStop->setEnabled(connected);
    if (QPushButton *probeStart = m_smartUi->button("btnProbeStart"))
        probeStart->setEnabled(machineIdle && m_senderState == SenderStopped &&
                               !m_sdRun && lineCount > 0);
    const bool canEditProbe = m_senderState == SenderStopped && !m_sdRun;
    const bool useLoadedBounds = m_smartUi->findChild<QCheckBox *>("chkUseLoadedGcode") &&
        m_smartUi->findChild<QCheckBox *>("chkUseLoadedGcode")->isChecked();
    if (QCheckBox *useLoaded = m_smartUi->findChild<QCheckBox *>("chkUseLoadedGcode"))
        useLoaded->setEnabled(canEditProbe && lineCount > 0);
    if (QDoubleSpinBox *sizeX = m_smartUi->spinBox("spinSizeX"))
        sizeX->setEnabled(canEditProbe && lineCount > 0 && !useLoadedBounds);
    if (QDoubleSpinBox *sizeY = m_smartUi->spinBox("spinSizeY"))
        sizeY->setEnabled(canEditProbe && lineCount > 0 && !useLoadedBounds);
    if (QPushButton *probeCancel = m_smartUi->button("btnProbeCancel"))
        probeCancel->setEnabled(m_heightMapMode && m_senderState != SenderStopped &&
                                m_senderState != SenderStopping);
    if (QPushButton *probeApply = m_smartUi->button("btnProbeApply"))
        probeApply->setEnabled(m_heightMapMode && m_senderState == SenderStopped &&
                               !m_sdRun && totalPoints > 0 && probed == totalPoints);
    if (QPushButton *probeClear = m_smartUi->button("btnProbeClear"))
        probeClear->setEnabled(m_senderState == SenderStopped && !m_sdRun);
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
