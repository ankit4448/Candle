#ifndef SMARTUSBDRIVEMANAGER_H
#define SMARTUSBDRIVEMANAGER_H

#include <QObject>
#include <QStringList>
#include <QVector>
#include <QSet>

class QFile;
class QJsonObject;
class QProcess;
class QTemporaryFile;
class QTimer;

class SmartUsbDriveManager : public QObject
{
    Q_OBJECT

public:
    explicit SmartUsbDriveManager(const QString &jobsDirectory, QObject *parent = nullptr);

    void start();
    void refresh();
    void retryMounts();
    void selectDrive(const QString &device);
    void copyFile(const QString &sourcePath);
    void ejectSelected();

signals:
    void drivesUpdated(const QStringList &devices,
                       const QStringList &labels,
                       const QString &selectedDevice);
    void filesUpdated(const QStringList &paths,
                      const QStringList &displayNames,
                      const QStringList &sizes,
                      bool enabled);
    void statusUpdated(const QString &status, int progress,
                       bool copyBusy, bool ejectEnabled);
    void copyCompleted(const QString &destinationPath);

private:
    struct UsbVolume {
        QString device;
        QString fileSystem;
        QString label;
        QStringList mountPoints;
    };

    struct UsbDrive {
        QString device;
        QString model;
        QString label;
        QVector<UsbVolume> volumes;
    };

    struct UsbFile {
        QString path;
        QString displayName;
        qint64 size;
    };

    QString m_jobsDirectory;
    QString m_lsblkPath;
    QString m_udisksctlPath;
    QVector<UsbDrive> m_drives;
    QVector<UsbFile> m_usbFiles;
    QSet<QString> m_mountAttempts;
    QString m_selectedDevice;
    QString m_lastDriveSignature;
    QString m_lastFileSignature;
    QString m_lastMountError;

    QTimer *m_refreshTimer;
    QTimer *m_copyTimer;
    QProcess *m_mountProcess;
    QFile *m_copySource;
    QTemporaryFile *m_copyDestination;
    bool m_copyBusy;
    QString m_copyDevice;
    QString m_copyMountPoint;
    QString m_copyDisplayName;
    QString m_copyStagePath;
    qint64 m_copyTotal;
    qint64 m_copyDone;

    bool readUsbDrives(QString *error);
    void collectVolumes(const QJsonObject &object, UsbDrive *drive, bool includeDisk);
    void startMount(const QString &device);
    void publishUiState();
    void rebuildUsbFiles();
    void scanDriveFiles(const UsbDrive &drive);
    void copyNextChunk();
    void abortCopy(const QString &reason);
    void finishCopy();
    int selectedDriveIndex() const;
    QString uniqueDestinationPath(const QString &fileName) const;
    bool runUdisksctl(const QStringList &arguments, QString *error) const;
    bool isSupportedGcode(const QString &path) const;
    static bool pathIsWithin(const QString &path, const QString &root);
};

#endif
