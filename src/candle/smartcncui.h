#ifndef SMARTCNCUI_H
#define SMARTCNCUI_H

#include <QWidget>
#include <QStringList>
#include <functional>

class QVBoxLayout;
class QComboBox;
class QDoubleSpinBox;
class QDialog;
class QLabel;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QTableView;
class QTableWidget;
class QAbstractItemModel;

class SmartCncUi : public QWidget
{
public:
    explicit SmartCncUi(QWidget *parent = nullptr);

    QWidget *visualizerHost() const;
    QWidget *heightMapHost() const;
    void setHeightMapModel(QAbstractItemModel *model);
    void refreshHeightMapTable();
    QPushButton *button(const QString &objectName) const;
    QToolButton *navButton(const QString &objectName) const;
    QComboBox *combo(const QString &objectName) const;
    QDoubleSpinBox *spinBox(const QString &objectName) const;
    double numericValue(const QString &objectName) const;
    void setNumericValue(const QString &objectName, double value);
    void setDetectedZ(const QString &text);
    void setProbeContact(bool active);
    QListWidget *recentFilesList() const;

    void showPage(int page);
    void setJogSteps(double xy, double z);
    double jogStepXY() const;
    double jogStepZ() const;
    bool visualizerPageActive() const;
    void setStatus(const QString &status, const QString &hint, bool connected);
    void setCoordinates(double wx, double wy, double wz,
                        double mx, double my, double mz);
    void setLoadedFile(const QString &fileName, int lineCount);
    void setJobProgress(int percent, const QString &timeText);
    void setJobMetadata(const QString &sizeText, const QString &heightMapText, int buffer);
    void showJobCompleteDialog(const QString &fileName, const QString &elapsed);
    void setToolChangeHandlers(const std::function<void()> &probeHandler,
                               const std::function<void()> &resumeHandler);
    void showToolChangeDialog(bool hasJob, const QString &status, bool probed);
    void updateToolChangeDialog(bool hasJob, const QString &status, bool probed);
    void hideToolChangeDialog();
    void showToast(const QString &message);
    void setRecentFiles(const QStringList &paths);
    void setFileManagerHandlers(
        const std::function<void(const QString &)> &loadHandler,
        const std::function<void(const QString &)> &deleteHandler,
        const std::function<void()> &refreshHandler);
    void setJobFiles(const QStringList &paths, const QString &loadedPath,
                     const QString &activePath, bool actionsEnabled);
    void setStorageInfo(qint64 totalBytes, qint64 availableBytes);
    void setUsbDriveList(const QStringList &devices, const QStringList &labels,
                         const QString &selectedDevice);
    void setUsbFiles(const QStringList &paths, const QStringList &displayNames,
                     const QStringList &sizes, bool enabled);
    void setUsbStatus(const QString &status, int progress, bool copyBusy,
                      bool ejectEnabled);
    void setUsbManagerHandlers(
        const std::function<void(const QString &)> &copyHandler,
        const std::function<void(const QString &)> &selectHandler,
        const std::function<void()> &ejectHandler,
        const std::function<void()> &refreshHandler);
    void setSpindleActive(bool active);
    void setHeightMapSummary(const QString &summary, int percent);
    void applyTheme();

private:
    QWidget *m_visualizerHost;
    QWidget *m_heightMapHost;
    QTableView *m_heightMapTable;
    QStackedWidget *m_pages;
    double m_jogStepXY;
    double m_jogStepZ;
    QDialog *m_toolChangeDialog;
    std::function<void()> m_toolChangeProbeHandler;
    std::function<void()> m_toolChangeResumeHandler;
    QLabel *m_toastLabel;
    QString m_lastStatusStyle;
    QString m_lastJobFilesSignature;
    QString m_lastUsbDriveSignature;
    QString m_lastUsbFilesSignature;
    std::function<void(const QString &)> m_copyUsbFileHandler;
    std::function<void(const QString &)> m_selectUsbDriveHandler;
    std::function<void()> m_ejectUsbDriveHandler;
    std::function<void()> m_refreshUsbDriveHandler;
    std::function<void(const QString &)> m_loadJobFileHandler;
    std::function<void(const QString &)> m_deleteJobFileHandler;
    std::function<void()> m_refreshJobFilesHandler;

    QLabel *makeValueLabel(const QString &name, const QString &value, QWidget *parent);
    QPushButton *makeButton(const QString &text, const QString &name,
                            QWidget *parent, const QString &kind = QString());
    QWidget *makeCard(QWidget *parent);
    void buildHeader(QVBoxLayout *root);
    void buildNavigationAndPages(QVBoxLayout *root);
    QWidget *buildFilesPage();
    QWidget *buildJogPage();
    QWidget *buildProbePage();
    QWidget *buildJobPage();
    QWidget *buildSettingsPage();
};

#endif
