#include "smartusbmanager.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QProcess>
#include <QTemporaryFile>
#include <QStorageInfo>
#include <QStandardPaths>
#include <QTimer>
#include <QVariant>

#include <algorithm>

SmartUsbDriveManager::SmartUsbDriveManager(const QString &jobsDirectory, QObject *parent)
    : QObject(parent),
      m_jobsDirectory(jobsDirectory),
      m_lsblkPath(QStandardPaths::findExecutable(QStringLiteral("lsblk"))),
      m_udisksctlPath(QStandardPaths::findExecutable(QStringLiteral("udisksctl"))),
      m_refreshTimer(new QTimer(this)),
      m_copyTimer(new QTimer(this)),
      m_mountProcess(nullptr),
      m_copySource(nullptr),
      m_copyDestination(nullptr),
      m_copyBusy(false),
      m_copyTotal(0),
      m_copyDone(0)
{
    m_refreshTimer->setInterval(1500);
    connect(m_refreshTimer, &QTimer::timeout, this, &SmartUsbDriveManager::refresh);

    m_copyTimer->setInterval(10);
    connect(m_copyTimer, &QTimer::timeout, this, &SmartUsbDriveManager::copyNextChunk);
}

void SmartUsbDriveManager::start()
{
    refresh();
    m_refreshTimer->start();
}

bool SmartUsbDriveManager::isSupportedGcode(const QString &path) const
{
    static const QSet<QString> extensions = {
        QStringLiteral("nc"), QStringLiteral("gcode"), QStringLiteral("ngc"),
        QStringLiteral("tap"), QStringLiteral("txt"), QStringLiteral("gc"),
        QStringLiteral("cnc")
    };
    return extensions.contains(QFileInfo(path).suffix().toLower());
}

bool SmartUsbDriveManager::pathIsWithin(const QString &path, const QString &root)
{
    const QString canonicalPath = QFileInfo(path).canonicalFilePath();
    const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
    if (canonicalPath.isEmpty() || canonicalRoot.isEmpty())
        return false;

    const QString prefix = canonicalRoot.endsWith(QDir::separator())
        ? canonicalRoot : canonicalRoot + QDir::separator();
    return canonicalPath == canonicalRoot || canonicalPath.startsWith(prefix);
}

void SmartUsbDriveManager::collectVolumes(
    const QJsonObject &object, UsbDrive *drive, bool includeDisk)
{
    if (!drive)
        return;

    const QString type = object.value(QStringLiteral("type")).toString();
    const QString fileSystem = object.value(QStringLiteral("fstype")).toString();
    if ((type == QStringLiteral("part") || includeDisk) && !fileSystem.isEmpty()) {
        UsbVolume volume;
        volume.device = object.value(QStringLiteral("path")).toString();
        if (volume.device.isEmpty()) {
            const QString name = object.value(QStringLiteral("name")).toString();
            if (!name.isEmpty())
                volume.device = QStringLiteral("/dev/") + name;
        }
        volume.fileSystem = fileSystem;
        volume.label = object.value(QStringLiteral("label")).toString();

        const QJsonValue mountValue = object.value(QStringLiteral("mountpoints"));
        if (mountValue.isArray()) {
            const QJsonArray mountPoints = mountValue.toArray();
            for (const QJsonValue &point : mountPoints) {
                const QString mountPoint = point.toString();
                if (!mountPoint.isEmpty())
                    volume.mountPoints.append(mountPoint);
            }
        } else if (mountValue.isString() && !mountValue.toString().isEmpty()) {
            volume.mountPoints.append(mountValue.toString());
        }

        if (!volume.device.isEmpty())
            drive->volumes.append(volume);
    }

    const QJsonArray children = object.value(QStringLiteral("children")).toArray();
    for (const QJsonValue &child : children) {
        if (child.isObject())
            collectVolumes(child.toObject(), drive, false);
    }
}

bool SmartUsbDriveManager::readUsbDrives(QString *error)
{
    if (m_lsblkPath.isEmpty()) {
        if (error) *error = tr("USB detection utility lsblk is not installed.");
        return false;
    }
    if (m_udisksctlPath.isEmpty()) {
        if (error) *error = tr("UDisks2 is unavailable. Install the udisks2 package.");
        return false;
    }

    QProcess process;
    process.start(m_lsblkPath, {
        QStringLiteral("--json"),
        QStringLiteral("--bytes"),
        QStringLiteral("--output"),
        QStringLiteral("NAME,PATH,TYPE,TRAN,RM,FSTYPE,LABEL,MODEL,MOUNTPOINTS")
    });
    if (!process.waitForStarted(2500)) {
        if (error) *error = tr("Could not start USB device detection: %1").arg(process.errorString());
        return false;
    }
    if (!process.waitForFinished(4000)) {
        process.kill();
        process.waitForFinished(1000);
        if (error) *error = tr("USB device detection timed out.");
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (error) *error = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        if (error && error->isEmpty())
            *error = tr("Could not read the Linux block-device list.");
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(process.readAllStandardOutput(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = tr("Linux returned an invalid USB device list.");
        return false;
    }

    QVector<UsbDrive> detected;
    const QJsonArray devices = document.object().value(QStringLiteral("blockdevices")).toArray();
    for (const QJsonValue &value : devices) {
        if (!value.isObject())
            continue;

        const QJsonObject object = value.toObject();
        if (object.value(QStringLiteral("type")).toString() != QStringLiteral("disk"))
            continue;

        const QString transport = object.value(QStringLiteral("tran")).toString().toLower();
        const bool removable = object.value(QStringLiteral("rm")).toBool();
        if (transport != QStringLiteral("usb") && !removable)
            continue;

        UsbDrive drive;
        drive.device = object.value(QStringLiteral("path")).toString();
        if (drive.device.isEmpty())
            drive.device = QStringLiteral("/dev/") +
                object.value(QStringLiteral("name")).toString();
        drive.model = object.value(QStringLiteral("model")).toString().trimmed();
        drive.label = drive.model.isEmpty() ? tr("USB storage") : drive.model;
        collectVolumes(object, &drive, true);
        if (!drive.device.isEmpty())
            detected.append(drive);
    }

    m_drives = detected;

    QSet<QString> presentDevices;
    for (const UsbDrive &drive : m_drives) {
        presentDevices.insert(drive.device);
        for (const UsbVolume &volume : drive.volumes)
            presentDevices.insert(volume.device);
    }
    for (auto it = m_mountAttempts.begin(); it != m_mountAttempts.end();) {
        if (!presentDevices.contains(*it))
            it = m_mountAttempts.erase(it);
        else
            ++it;
    }

    if (!m_copyDevice.isEmpty() && !presentDevices.contains(m_copyDevice)) {
        abortCopy(tr("USB drive was removed during copying. The incomplete file was discarded."));
    }

    if (m_selectedDevice.isEmpty()) {
        if (!m_drives.isEmpty())
            m_selectedDevice = m_drives.first().device;
    } else {
        bool selectedStillPresent = false;
        for (const UsbDrive &drive : m_drives) {
            if (drive.device == m_selectedDevice) {
                selectedStillPresent = true;
                break;
            }
        }
        if (!selectedStillPresent)
            m_selectedDevice = m_drives.isEmpty() ? QString() : m_drives.first().device;
    }

    return true;
}

void SmartUsbDriveManager::refresh()
{
    QString error;
    if (!readUsbDrives(&error)) {
        m_drives.clear();
        m_usbFiles.clear();
        m_selectedDevice.clear();
        if (m_copyBusy)
            abortCopy(tr("USB device detection failed. The incomplete copy was discarded."));
        m_lastDriveSignature.clear();
        m_lastFileSignature.clear();
        emit statusUpdated(error, -1, false, false);
        emit drivesUpdated(QStringList(), QStringList(), QString());
        emit filesUpdated(QStringList(), QStringList(), QStringList(), false);
        return;
    }

    // Mount one newly detected filesystem at a time through UDisks2/Polkit.
    // No fixed /media path, shell expansion, sudo, or root GUI process is used.
    if (!m_mountProcess) {
        for (const UsbDrive &drive : m_drives) {
            for (const UsbVolume &volume : drive.volumes) {
                if (volume.mountPoints.isEmpty() &&
                    !m_mountAttempts.contains(volume.device)) {
                    m_mountAttempts.insert(volume.device);
                    startMount(volume.device);
                    publishUiState();
                    return;
                }
            }
        }
    }

    rebuildUsbFiles();
    publishUiState();
}

void SmartUsbDriveManager::startMount(const QString &device)
{
    if (m_mountProcess || device.isEmpty())
        return;

    QProcess *process = new QProcess(this);
    m_mountProcess = process;
    connect(process,
            static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
            this, [this, process, device](int exitCode, QProcess::ExitStatus exitStatus) {
        const QString standardError =
            QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
        const QString standardOutput =
            QString::fromLocal8Bit(process->readAllStandardOutput()).trimmed();
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            m_lastMountError = standardError.isEmpty()
                ? tr("Could not mount %1. Check the filesystem and UDisks2 permissions.").arg(device)
                : standardError;
        } else {
            m_lastMountError.clear();
            Q_UNUSED(standardOutput);
        }
        if (m_mountProcess == process)
            m_mountProcess = nullptr;
        process->deleteLater();
        refresh();
    });
    connect(process, &QProcess::errorOccurred, this,
            [this, process, device](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || m_mountProcess != process)
            return;
        m_lastMountError = tr("Could not start udisksctl for %1: %2")
            .arg(device, process->errorString());
        m_mountProcess = nullptr;
        process->deleteLater();
        publishUiState();
    });

    process->start(m_udisksctlPath, {
        QStringLiteral("mount"),
        QStringLiteral("--block-device"), device
    });
}

int SmartUsbDriveManager::selectedDriveIndex() const
{
    for (int i = 0; i < m_drives.size(); ++i) {
        if (m_drives.at(i).device == m_selectedDevice)
            return i;
    }
    return -1;
}

void SmartUsbDriveManager::retryMounts()
{
    if (m_copyBusy || m_mountProcess)
        return;

    for (const UsbDrive &drive : m_drives) {
        for (const UsbVolume &volume : drive.volumes) {
            if (volume.mountPoints.isEmpty())
                m_mountAttempts.remove(volume.device);
        }
    }
    m_lastMountError.clear();
    refresh();
}

void SmartUsbDriveManager::selectDrive(const QString &device)
{
    if (m_copyBusy || device == m_selectedDevice)
        return;
    m_selectedDevice = device;
    rebuildUsbFiles();
    publishUiState();
}

void SmartUsbDriveManager::scanDriveFiles(const UsbDrive &drive)
{
    QVector<UsbFile> found;
    for (const UsbVolume &volume : drive.volumes) {
        for (const QString &mountPoint : volume.mountPoints) {
            const QString root = QFileInfo(mountPoint).canonicalFilePath();
            if (root.isEmpty())
                continue;

            QDirIterator iterator(
                mountPoint,
                QDir::Files | QDir::Readable | QDir::NoDotAndDotDot,
                QDirIterator::Subdirectories);
            while (iterator.hasNext()) {
                const QString path = iterator.next();
                const QFileInfo info(path);
                if (!info.exists() || !info.isFile() || info.isSymLink() ||
                    !isSupportedGcode(path) || !pathIsWithin(path, root))
                    continue;

                UsbFile file;
                file.path = info.canonicalFilePath();
                file.displayName = QDir(root).relativeFilePath(file.path);
                file.size = info.size();
                found.append(file);
            }
        }
    }

    std::sort(found.begin(), found.end(), [](const UsbFile &left, const UsbFile &right) {
        return left.displayName.compare(right.displayName, Qt::CaseInsensitive) < 0;
    });
    m_usbFiles = found;
}

void SmartUsbDriveManager::rebuildUsbFiles()
{
    m_usbFiles.clear();
    const int index = selectedDriveIndex();
    if (index >= 0)
        scanDriveFiles(m_drives.at(index));

    QStringList paths;
    QStringList names;
    QStringList sizes;
    QString signature;
    for (const UsbFile &file : m_usbFiles) {
        paths.append(file.path);
        names.append(file.displayName);
        sizes.append(QStringLiteral("%1 KB").arg(file.size / 1024.0, 0, 'f', 1));
        signature += file.path + QLatin1Char('|') +
            QString::number(file.size) + QLatin1Char(';');
    }
    const int indexNow = selectedDriveIndex();
    signature.prepend(indexNow >= 0
        ? m_drives.at(indexNow).device + QLatin1Char('|')
        : QStringLiteral("none|"));

    if (signature != m_lastFileSignature) {
        m_lastFileSignature = signature;
        emit filesUpdated(paths, names, sizes, !m_copyBusy && indexNow >= 0);
    }
}

void SmartUsbDriveManager::publishUiState()
{
    QStringList devices;
    QStringList labels;
    for (const UsbDrive &drive : m_drives) {
        devices.append(drive.device);
        QString label = drive.label;
        QString volumeLabel;
        for (const UsbVolume &volume : drive.volumes) {
            if (!volume.label.isEmpty()) {
                volumeLabel = volume.label;
                break;
            }
        }
        if (!volumeLabel.isEmpty() && volumeLabel.compare(label, Qt::CaseInsensitive) != 0)
            label += QStringLiteral(" — ") + volumeLabel;
        labels.append(QStringLiteral("%1 (%2)").arg(label, drive.device));
    }

    QString driveSignature;
    for (int i = 0; i < devices.size(); ++i)
        driveSignature += devices.at(i) + QLatin1Char('|') + labels.at(i) + QLatin1Char(';');
    driveSignature += QLatin1Char('#') + m_selectedDevice;
    if (driveSignature != m_lastDriveSignature) {
        m_lastDriveSignature = driveSignature;
        emit drivesUpdated(devices, labels, m_selectedDevice);
    }

    const int index = selectedDriveIndex();
    bool mounted = false;
    if (index >= 0) {
        for (const UsbVolume &volume : m_drives.at(index).volumes) {
            for (const QString &point : volume.mountPoints) {
                if (QDir(point).exists()) {
                    mounted = true;
                    break;
                }
            }
            if (mounted)
                break;
        }
    }

    QString status;
    if (m_copyBusy) {
        const int percent = m_copyTotal > 0
            ? qBound(0, int((m_copyDone * 100) / m_copyTotal), 100) : 100;
        status = tr("Copying %1 — %2%").arg(m_copyDisplayName).arg(percent);
        emit statusUpdated(status, percent, true, false);
        return;
    }

    if (m_mountProcess) {
        status = tr("USB drive detected — preparing filesystem...");
    } else if (m_drives.isEmpty()) {
        status = tr("USB drive disconnected. Insert a USB pen drive to browse G-code files.");
    } else if (index < 0) {
        status = tr("Select a connected USB drive.");
    } else if (!mounted) {
        status = m_lastMountError.isEmpty()
            ? tr("USB drive connected, but no readable filesystem is mounted.")
            : tr("USB mount error: %1").arg(m_lastMountError);
    } else if (m_usbFiles.isEmpty()) {
        status = tr("USB drive connected. No supported G-code files found.");
    } else {
        status = tr("USB connected — %1 supported G-code file(s) found.")
            .arg(m_usbFiles.size());
    }

    emit statusUpdated(status, -1, false, index >= 0 && !m_mountProcess);
}

QString SmartUsbDriveManager::uniqueDestinationPath(const QString &fileName) const
{
    const QFileInfo sourceInfo(fileName);
    const QString base = sourceInfo.completeBaseName();
    // The internal Jobs list uses lowercase QDir name patterns on Linux.
    // Normalize only the copied filename; the USB source file is never changed.
    const QString suffix = sourceInfo.suffix().toLower();
    const QString normalizedName = suffix.isEmpty()
        ? sourceInfo.fileName()
        : base + QLatin1Char('.') + suffix;
    QString candidate = QDir(m_jobsDirectory).filePath(normalizedName);
    int copyIndex = 2;
    while (QFileInfo::exists(candidate) || QFileInfo(candidate).isSymLink()) {
        const QString uniqueName = suffix.isEmpty()
            ? QStringLiteral("%1 (%2)").arg(base).arg(copyIndex++)
            : QStringLiteral("%1 (%2).%3").arg(base).arg(copyIndex++).arg(suffix);
        candidate = QDir(m_jobsDirectory).filePath(uniqueName);
    }
    return candidate;
}

void SmartUsbDriveManager::copyFile(const QString &sourcePath)
{
    if (m_copyBusy) {
        emit statusUpdated(tr("A USB copy is already in progress."), -1, true, false);
        return;
    }

    const int driveIndex = selectedDriveIndex();
    if (driveIndex < 0) {
        emit statusUpdated(tr("Connect and select a USB drive first."), -1, false, false);
        return;
    }

    const auto selectedFile = std::find_if(
        m_usbFiles.begin(), m_usbFiles.end(),
        [&sourcePath](const UsbFile &file) { return file.path == sourcePath; });
    if (selectedFile == m_usbFiles.end() || !isSupportedGcode(sourcePath)) {
        emit statusUpdated(tr("This is not a supported G-code file on the selected USB drive."),
                           -1, false, true);
        return;
    }

    const QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.exists() || !sourceInfo.isFile() || sourceInfo.isSymLink()) {
        emit statusUpdated(tr("The selected USB file is no longer available."), -1, false, true);
        refresh();
        return;
    }

    QString sourceMount;
    for (const UsbVolume &volume : m_drives.at(driveIndex).volumes) {
        for (const QString &point : volume.mountPoints) {
            if (pathIsWithin(sourcePath, point)) {
                sourceMount = point;
                break;
            }
        }
        if (!sourceMount.isEmpty())
            break;
    }
    if (sourceMount.isEmpty()) {
        emit statusUpdated(tr("The selected file is outside the mounted USB filesystem."),
                           -1, false, true);
        return;
    }

    if (!QDir().mkpath(m_jobsDirectory)) {
        emit statusUpdated(tr("Could not access the internal CNC/Jobs folder."),
                           -1, false, true);
        return;
    }

    m_copySource = new QFile(sourcePath, this);
    if (!m_copySource->open(QIODevice::ReadOnly)) {
        const QString reason = m_copySource->errorString();
        delete m_copySource;
        m_copySource = nullptr;
        emit statusUpdated(tr("Could not read the USB file: %1").arg(reason),
                           -1, false, true);
        return;
    }

    m_copyDestination = new QTemporaryFile(
        QDir(m_jobsDirectory).filePath(QStringLiteral(".smart-usb-copy-XXXXXX")), this);
    if (!m_copyDestination->open(QIODevice::WriteOnly)) {
        const QString reason = m_copyDestination->errorString();
        delete m_copyDestination;
        m_copyDestination = nullptr;
        m_copySource->close();
        delete m_copySource;
        m_copySource = nullptr;
        emit statusUpdated(tr("Could not create the internal job file: %1").arg(reason),
                           -1, false, true);
        return;
    }

    m_copyBusy = true;
    m_copyStagePath = m_copyDestination->fileName();
    m_copyDevice = m_drives.at(driveIndex).device;
    m_copyMountPoint = sourceMount;
    m_copyDisplayName = selectedFile->displayName;
    m_copyTotal = m_copySource->size();
    m_copyDone = 0;

    rebuildUsbFiles();
    emit statusUpdated(tr("Copying %1 — 0%").arg(m_copyDisplayName), 0, true, false);

    if (m_copyTotal == 0) {
        finishCopy();
        return;
    }
    m_copyTimer->start();
}

void SmartUsbDriveManager::copyNextChunk()
{
    if (!m_copyBusy || !m_copySource || !m_copyDestination)
        return;

    const QByteArray chunk = m_copySource->read(256 * 1024);
    if (chunk.isEmpty()) {
        if (m_copySource->error() != QFileDevice::NoError || m_copyDone != m_copyTotal) {
            abortCopy(tr("USB read failed or the drive was removed. The incomplete file was discarded."));
            return;
        }
        finishCopy();
        return;
    }

    qint64 offset = 0;
    while (offset < chunk.size()) {
        const qint64 written = m_copyDestination->write(
            chunk.constData() + offset, chunk.size() - offset);
        if (written <= 0) {
            abortCopy(tr("Could not write the file to internal CNC/Jobs: %1")
                          .arg(m_copyDestination->errorString()));
            return;
        }
        offset += written;
    }

    m_copyDone += chunk.size();
    const int percent = m_copyTotal > 0
        ? qBound(0, int((m_copyDone * 100) / m_copyTotal), 100) : 100;
    emit statusUpdated(tr("Copying %1 — %2%").arg(m_copyDisplayName).arg(percent),
                       percent, true, false);

    if (m_copyDone >= m_copyTotal) {
        QStorageInfo sourceStorage(m_copyMountPoint);
        sourceStorage.refresh();
        if (m_copySource->error() != QFileDevice::NoError ||
            !QFileInfo(m_copySource->fileName()).exists() ||
            !sourceStorage.isReady()) {
            abortCopy(tr("USB drive became unavailable before the copy finished. The incomplete file was discarded."));
            return;
        }
        finishCopy();
    }
}

void SmartUsbDriveManager::abortCopy(const QString &reason)
{
    if (!m_copyBusy)
        return;

    m_copyTimer->stop();
    if (m_copySource) {
        m_copySource->close();
        m_copySource->deleteLater();
        m_copySource = nullptr;
    }
    if (m_copyDestination) {
        m_copyDestination->close();
        m_copyDestination->setAutoRemove(true);
        m_copyDestination->deleteLater();
        m_copyDestination = nullptr;
    }

    m_copyBusy = false;
    m_copyDevice.clear();
    m_copyMountPoint.clear();
    m_copyStagePath.clear();
    m_copyDisplayName.clear();
    m_copyTotal = 0;
    m_copyDone = 0;

    emit statusUpdated(reason, -1, false, selectedDriveIndex() >= 0);
    rebuildUsbFiles();
}

void SmartUsbDriveManager::finishCopy()
{
    if (!m_copyBusy || !m_copySource || !m_copyDestination)
        return;

    m_copyTimer->stop();
    QStorageInfo sourceStorage(m_copyMountPoint);
    sourceStorage.refresh();
    if (m_copyDone != m_copyTotal ||
        m_copySource->error() != QFileDevice::NoError ||
        !QFileInfo(m_copySource->fileName()).exists() ||
        !sourceStorage.isReady()) {
        abortCopy(tr("USB source became unavailable. The incomplete file was discarded."));
        return;
    }

    if (!m_copyDestination->flush()) {
        const QString reason = m_copyDestination->errorString();
        abortCopy(tr("Could not flush the copied data: %1").arg(reason));
        return;
    }

    m_copySource->close();
    m_copyDestination->close();

    // Stage files have no supported G-code suffix, so they never appear in the
    // normal Jobs list. QFile::rename refuses to replace an existing target;
    // retry with a unique suffix if a Wi-Fi upload races this USB transfer.
    QFile stagedFile(m_copyStagePath);
    QString destination;
    bool renamed = false;
    for (int attempt = 0; attempt < 1000; ++attempt) {
        destination = uniqueDestinationPath(QFileInfo(m_copyDisplayName).fileName());
        if (stagedFile.rename(destination)) {
            renamed = true;
            break;
        }
        if (!QFileInfo::exists(destination))
            break;
    }

    if (!renamed) {
        const QString reason = stagedFile.errorString();
        abortCopy(tr("Could not safely add the copied file to CNC/Jobs: %1").arg(reason));
        return;
    }

    const QString displayName = QFileInfo(destination).fileName();
    m_copyDestination->setAutoRemove(false);
    m_copyDestination->deleteLater();
    m_copyDestination = nullptr;
    m_copyStagePath.clear();

    m_copySource->deleteLater();
    m_copySource = nullptr;

    m_copyBusy = false;
    m_copyDevice.clear();
    m_copyMountPoint.clear();
    m_copyDisplayName.clear();
    m_copyTotal = 0;
    m_copyDone = 0;

    refresh();
    emit copyCompleted(destination);
    emit statusUpdated(tr("Copy complete: %1 is now in CNC/Jobs.").arg(displayName),
                       100, false, selectedDriveIndex() >= 0);
}

bool SmartUsbDriveManager::runUdisksctl(
    const QStringList &arguments, QString *error) const
{
    if (m_udisksctlPath.isEmpty()) {
        if (error) *error = tr("udisksctl is not installed.");
        return false;
    }

    QProcess process;
    process.start(m_udisksctlPath, arguments);
    if (!process.waitForStarted(2500)) {
        if (error) *error = process.errorString();
        return false;
    }
    if (!process.waitForFinished(15000)) {
        process.kill();
        process.waitForFinished(1000);
        if (error) *error = tr("UDisks2 operation timed out.");
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        QString message = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        if (message.isEmpty())
            message = QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
        if (error) *error = message.isEmpty() ? tr("UDisks2 operation failed.") : message;
        return false;
    }
    return true;
}

void SmartUsbDriveManager::ejectSelected()
{
    if (m_copyBusy) {
        emit statusUpdated(tr("Wait for the USB copy to finish before safe eject."),
                           -1, true, false);
        return;
    }
    if (m_mountProcess) {
        emit statusUpdated(tr("The USB drive is still being prepared. Try safe eject again shortly."),
                           -1, false, false);
        return;
    }

    const int index = selectedDriveIndex();
    if (index < 0) {
        emit statusUpdated(tr("No USB drive is selected."), -1, false, false);
        return;
    }

    const UsbDrive drive = m_drives.at(index);
    for (int i = drive.volumes.size() - 1; i >= 0; --i) {
        const UsbVolume &volume = drive.volumes.at(i);
        if (volume.mountPoints.isEmpty())
            continue;

        QString error;
        if (!runUdisksctl({
                QStringLiteral("unmount"),
                QStringLiteral("--block-device"), volume.device
            }, &error)) {
            emit statusUpdated(tr("Safe eject stopped. Could not unmount %1: %2")
                                   .arg(volume.device, error),
                               -1, false, true);
            refresh();
            return;
        }
    }

    QString error;
    if (!runUdisksctl({
            QStringLiteral("power-off"),
            QStringLiteral("--block-device"), drive.device
        }, &error)) {
        emit statusUpdated(tr("The filesystems were unmounted, but the USB drive could not be powered off: %1")
                               .arg(error),
                           -1, false, true);
        refresh();
        return;
    }

    m_selectedDevice.clear();
    m_lastMountError.clear();
    refresh();
    emit statusUpdated(tr("USB drive safely ejected. It is now safe to remove it."),
                       -1, false, false);
}
