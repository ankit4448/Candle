#include "smartcncui.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QDateTime>
#include <QPalette>
#include <QStyleFactory>

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QList>
#include <QListWidget>
#include <QListWidgetItem>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHeaderView>
#include <QTableView>
#include <QTableWidget>
#include <QAbstractItemView>
#include <QTimer>
#include <QSpinBox>
#include <QSizePolicy>
#include <QToolButton>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QIcon>
#include <QtMath>
#include <QStyle>


static QIcon makeSmartIcon(const QString &name, const QColor &color)
{
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color, 4.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    if (name == "files") {
        QPainterPath path;
        path.moveTo(9, 20); path.lineTo(25, 20); path.lineTo(31, 27);
        path.lineTo(55, 27); path.lineTo(55, 51); path.lineTo(9, 51);
        path.closeSubpath();
        painter.drawPath(path);
        painter.drawLine(9, 27, 55, 27);
    } else if (name == "jog") {
        painter.drawLine(32, 9, 32, 55);
        painter.drawLine(9, 32, 55, 32);
        painter.drawLine(32, 9, 24, 17); painter.drawLine(32, 9, 40, 17);
        painter.drawLine(32, 55, 24, 47); painter.drawLine(32, 55, 40, 47);
        painter.drawLine(9, 32, 17, 24); painter.drawLine(9, 32, 17, 40);
        painter.drawLine(55, 32, 47, 24); painter.drawLine(55, 32, 47, 40);
    } else if (name == "probe") {
        painter.drawEllipse(QRectF(15, 15, 34, 34));
        painter.drawLine(32, 2, 32, 24);
        painter.drawLine(25, 17, 32, 24); painter.drawLine(39, 17, 32, 24);
        painter.drawLine(6, 54, 58, 54);
    } else if (name == "job") {
        QPainterPath path;
        path.moveTo(20, 9); path.lineTo(52, 32); path.lineTo(20, 55);
        path.closeSubpath();
        painter.setBrush(color);
        painter.drawPath(path);
    } else if (name == "setting") {
        painter.drawEllipse(QRectF(22, 22, 20, 20));
        painter.drawEllipse(QRectF(28, 28, 8, 8));
        const QPointF center(32, 32);
        for (int i = 0; i < 8; ++i) {
            const double angle = i * 3.14159265358979323846 / 4.0;
            QPointF a(center.x() + qCos(angle) * 15, center.y() + qSin(angle) * 15);
            QPointF b(center.x() + qCos(angle) * 25, center.y() + qSin(angle) * 25);
            painter.drawLine(a, b);
        }
    } else if (name == "power") {
        painter.drawEllipse(QRectF(9, 9, 46, 46));
        painter.drawLine(32, 5, 32, 30);
    }

    painter.end();
    return QIcon(pixmap);
}

static const char *kLightStyle = R"(
QWidget#smartCncRoot { background:#e9edf2; color:#111827; font-family:'Segoe UI',Arial,sans-serif; }
QWidget#smartBody, QStackedWidget#smartPages, QWidget#smartFilesPage, QWidget#smartJogPage, QWidget#smartProbePage, QWidget#smartJobPage, QWidget#smartSettingsPage { background:#e9edf2; }
QFrame#smartHeader, QFrame#smartNav { background:#ffffff; border:0; }
QFrame#smartHeader { border-bottom:1px solid #c3ccd8; }
QFrame#smartNav { border-right:1px solid #c3ccd8; }
QFrame#smartCard { background:#ffffff; border:1px solid #c3ccd8; border-radius:12px; }
QLabel { color:#111827; }
QLabel[muted="true"] { color:#4b5563; }
QPushButton { background:#ffffff; color:#111827; border:1px solid #c3ccd8; border-radius:13px; padding:7px 10px; font-size:16px; font-weight:600; }
QPushButton:hover { border-color:#1d4ed8; }
QPushButton:pressed { background:#dce5f1; }
QPushButton:disabled { color:#9ca3af; background:#e5e7eb; border-color:#d1d5db; }
QPushButton[primary="true"] { background:#1d4ed8; color:#ffffff; border-color:#1d4ed8; }
QPushButton[danger="true"] { background:#c81e1e; color:#ffffff; border-color:#c81e1e; }
QToolButton[nav="true"] { border:0; background:transparent; color:#4b5563; font-size:15px; }
QToolButton[navActive="true"] { background:#1d4ed8; color:#ffffff; }
QComboBox, QDoubleSpinBox, QSpinBox { background:#ffffff; color:#111827; border:1px solid #c3ccd8; border-radius:8px; padding:7px; min-height:28px; font-size:16px; }
QListWidget, QTableView, QTableWidget { background:#ffffff; color:#111827; border:1px solid #c3ccd8; border-radius:10px; alternate-background-color:#f5f7fa; font-size:16px; }
QTableWidget#jobFilesTable { border:0; gridline-color:#d6dce5; }
QHeaderView::section { background:#ffffff; color:#111827; border:0; border-bottom:1px solid #c3ccd8; padding:7px 8px; font-size:17px; font-weight:700; }
QPushButton[fileDelete="true"] { background:transparent; color:#b91c1c; border:1px solid #c62828; }
QPushButton[fileDelete="true"]:hover { background:#fff1f2; }
QProgressBar { background:#eef1f6; border:0; border-radius:7px; min-height:13px; text-align:center; color:#111827; }
QProgressBar::chunk { background:#1d4ed8; border-radius:7px; }
)";

static QString smartModalStyle(const QString &specificRules = QString())
{
    // Smart CNC uses the fixed Light Workshop theme.
    QString style = QString(
        "QDialog { background-color:%1; color:%2; border:2px solid %3; border-radius:14px; }"
        "QLabel { color:%2; background:transparent; border:0; }"
        "QLabel[muted=\"true\"] { color:%4; }"
        "QPushButton { background:%5; color:%2; border:1px solid %3; "
        "border-radius:13px; padding:7px 10px; }"
        "QPushButton:hover { border-color:%6; }"
        "QPushButton:pressed { background:%7; }"
        "QPushButton:disabled { color:%8; background:%9; border-color:%3; }"
        "QPushButton[primary=\"true\"] { background:%6; color:%10; border-color:%6; }")
        .arg("#ffffff")
        .arg("#111827")
        .arg("#c3ccd8")
        .arg("#4b5563")
        .arg("#ffffff")
        .arg("#1d4ed8")
        .arg("#dce5f1")
        .arg("#9ca3af")
        .arg("#e5e7eb")
        .arg("#ffffff");

    style += specificRules;
    return style;
}

SmartCncUi::SmartCncUi(QWidget *parent)
    : QWidget(parent),
      m_visualizerHost(nullptr),
      m_heightMapHost(nullptr),
      m_heightMapTable(nullptr),
      m_pages(nullptr),
      m_jogStepXY(1.0),
      m_jogStepZ(0.1),
      m_toolChangeDialog(nullptr),
      m_toastLabel(nullptr)
{
    setObjectName("smartCncRoot");
    setAttribute(Qt::WA_StyledBackground, true);
    setMinimumSize(1024, 600);
    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    buildHeader(root);
    buildNavigationAndPages(root);
    setJogSteps(m_jogStepXY, m_jogStepZ);
}

QWidget *SmartCncUi::makeCard(QWidget *parent)
{
    QFrame *card = new QFrame(parent);
    card->setProperty("class", "smartCard");
    card->setObjectName("smartCard");
    card->setFrameShape(QFrame::StyledPanel);
    return card;
}

QLabel *SmartCncUi::makeValueLabel(const QString &name, const QString &value, QWidget *parent)
{
    QLabel *label = new QLabel(value, parent);
    label->setObjectName(name);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setStyleSheet("font:600 20px 'Consolas','Courier New',monospace;");
    return label;
}

QPushButton *SmartCncUi::makeButton(const QString &text, const QString &name,
                                    QWidget *parent, const QString &kind)
{
    QPushButton *button = new QPushButton(text, parent);
    button->setObjectName(name);
    button->setMinimumHeight(54);
    if (kind == "primary") button->setProperty("primary", true);
    if (kind == "danger") button->setProperty("danger", true);
    if (kind == "nav") button->setProperty("nav", true);
    return button;
}

void SmartCncUi::buildHeader(QVBoxLayout *root)
{
    QFrame *header = new QFrame(this);
    header->setObjectName("smartHeader");
    header->setFixedHeight(68);
    QHBoxLayout *layout = new QHBoxLayout(header);
    layout->setContentsMargins(10, 7, 10, 7);
    layout->setSpacing(8);

    QPushButton *power = makeButton("", "btnPower", header, "danger");
    power->setFixedSize(56, 52);
    power->setToolTip("Shutdown Machine");
    power->setIcon(makeSmartIcon("power", Qt::white));
    power->setIconSize(QSize(36, 36));
    power->setStyleSheet("font-size:27px; padding:0;");
    layout->addWidget(power);

    QFrame *stateCard = qobject_cast<QFrame *>(makeCard(header));
    stateCard->setFixedSize(150, 52);
    QVBoxLayout *stateLayout = new QVBoxLayout(stateCard);
    stateLayout->setContentsMargins(10, 4, 10, 4);
    stateLayout->setSpacing(0);
    QLabel *state = new QLabel("Not connected", stateCard);
    state->setObjectName("lblMachineState");
    state->setStyleSheet("font-size:17px; font-weight:700;");
    QLabel *hint = new QLabel("Connect GRBL controller", stateCard);
    hint->setObjectName("lblStateHint");
    hint->setProperty("muted", true);
    hint->setStyleSheet("font-size:10px;");
    stateLayout->addWidget(state);
    stateLayout->addWidget(hint);
    layout->addWidget(stateCard);

    const QString axes[] = {"X", "Y", "Z"};
    for (int i = 0; i < 3; ++i) {
        QFrame *axisCard = qobject_cast<QFrame *>(makeCard(header));
        axisCard->setFixedSize(156, 52);
        QHBoxLayout *axisLayout = new QHBoxLayout(axisCard);
        axisLayout->setContentsMargins(9, 4, 9, 4);
        axisLayout->setSpacing(5);
        QLabel *axis = new QLabel(axes[i], axisCard);
        axis->setObjectName(QString("lblAxis%1").arg(axes[i]));
        axis->setStyleSheet("font-size:18px; font-weight:700;");
        axisLayout->addWidget(axis);
        QVBoxLayout *values = new QVBoxLayout();
        values->setContentsMargins(0,0,0,0);
        values->setSpacing(0);
        QLabel *work = makeValueLabel(QString("lblWork%1").arg(axes[i]), "0.000", axisCard);
        QLabel *machine = new QLabel("M 0.000", axisCard);
        machine->setObjectName(QString("lblMachine%1").arg(axes[i]));
        machine->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        machine->setProperty("muted", true);
        machine->setStyleSheet("font:10px 'Consolas','Courier New',monospace;");
        values->addWidget(work);
        values->addWidget(machine);
        axisLayout->addLayout(values, 1);
        layout->addWidget(axisCard);
    }

    QWidget *deviceInfo = new QWidget(header);
    deviceInfo->setMinimumWidth(95);
    deviceInfo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    QVBoxLayout *deviceInfoLayout = new QVBoxLayout(deviceInfo);
    deviceInfoLayout->setContentsMargins(0, 2, 0, 2);
    deviceInfoLayout->setSpacing(1);

    QLabel *network = new QLabel(tr("Wi-Fi hotspot"), deviceInfo);
    network->setObjectName("lblNetworkStatus");
    network->setProperty("muted", true);
    network->setStyleSheet("font-size:11px;");
    deviceInfoLayout->addWidget(network);

    QLabel *loaded = new QLabel(tr("No file loaded"), deviceInfo);
    loaded->setObjectName("lblLoadedFile");
    loaded->setMinimumWidth(0);
    loaded->setMaximumWidth(QWIDGETSIZE_MAX);
    loaded->setWordWrap(false);
    loaded->setTextInteractionFlags(Qt::NoTextInteraction);
    loaded->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    loaded->setProperty("muted", true);
    loaded->setToolTip(tr("Currently loaded G-code file"));
    deviceInfoLayout->addWidget(loaded);
    layout->addWidget(deviceInfo, 1);

    QPushButton *stop = makeButton("SOFT STOP", "btnEmergencyStop", header, "danger");
    stop->setFixedSize(150, 52);
    stop->setToolTip("Software stop only. A hardware emergency-stop circuit is still required.");
    layout->addWidget(stop);
    root->addWidget(header);
}

void SmartCncUi::buildNavigationAndPages(QVBoxLayout *root)
{
    QWidget *body = new QWidget(this);
    body->setObjectName("smartBody");
    body->setAttribute(Qt::WA_StyledBackground, true);
    QHBoxLayout *bodyLayout = new QHBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(0);

    QFrame *nav = new QFrame(body);
    nav->setObjectName("smartNav");
    nav->setFixedWidth(96);
    QVBoxLayout *navLayout = new QVBoxLayout(nav);
    navLayout->setContentsMargins(6, 8, 6, 8);
    navLayout->setSpacing(6);
    const QStringList names = {"FILES", "JOG", "PROBE", "JOB", "SETTING"};
    const QStringList iconNames = {"files", "jog", "probe", "job", "setting"};
    for (int i = 0; i < names.size(); ++i) {
        QToolButton *tab = new QToolButton(nav);
        tab->setObjectName(QString("nav%1").arg(names[i].toLower()));
        tab->setText(names[i]);
        tab->setIcon(makeSmartIcon(iconNames[i], QColor("#4b5563")));
        tab->setIconSize(QSize(28, 28));
        tab->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        tab->setCheckable(true);
        tab->setProperty("nav", true);
        tab->setMinimumHeight(0);
        tab->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        tab->setStyleSheet("font-size:14px; font-weight:700; border-radius:14px; padding:6px;");
        navLayout->addWidget(tab, 1);
    }

    m_pages = new QStackedWidget(body);
    m_pages->setObjectName("smartPages");
    m_pages->addWidget(buildFilesPage());
    m_pages->addWidget(buildJogPage());
    m_pages->addWidget(buildProbePage());
    m_pages->addWidget(buildJobPage());
    m_pages->addWidget(buildSettingsPage());
    m_pages->setCurrentIndex(1);

    bodyLayout->addWidget(nav);
    bodyLayout->addWidget(m_pages, 1);
    root->addWidget(body, 1);
    showPage(1);
}

QWidget *SmartCncUi::buildFilesPage()
{
    QWidget *page = new QWidget(this);
    page->setObjectName("smartFilesPage");
    page->setAttribute(Qt::WA_StyledBackground, true);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(10);

    // Storage card reflects the Raspberry Pi filesystem containing CNC/Jobs.
    QFrame *storage = qobject_cast<QFrame *>(makeCard(page));
    storage->setFixedHeight(100);
    QVBoxLayout *storageLayout = new QVBoxLayout(storage);
    storageLayout->setContentsMargins(18, 9, 18, 8);
    storageLayout->setSpacing(5);

    QHBoxLayout *storageRow = new QHBoxLayout();
    storageRow->setContentsMargins(0, 0, 0, 0);
    storageRow->setSpacing(14);

    QVBoxLayout *storageText = new QVBoxLayout();
    storageText->setContentsMargins(0, 0, 0, 0);
    storageText->setSpacing(1);
    QLabel *storageTitle = new QLabel(tr("Storage"), storage);
    storageTitle->setProperty("muted", true);
    storageTitle->setStyleSheet("font-size:14px;");
    QLabel *storageFree = new QLabel(tr("Checking..."), storage);
    storageFree->setObjectName("lblStorageFree");
    storageFree->setStyleSheet("font-size:23px; font-weight:800;");
    storageText->addWidget(storageTitle);
    storageText->addWidget(storageFree);
    storageRow->addLayout(storageText, 0);

    QProgressBar *storageBar = new QProgressBar(storage);
    storageBar->setObjectName("barStorageUsage");
    storageBar->setRange(0, 100);
    storageBar->setValue(0);
    storageBar->setTextVisible(false);
    storageBar->setMinimumWidth(120);
    storageBar->setFixedHeight(16);
    storageRow->addWidget(storageBar, 1);

    QLabel *storageUsed = new QLabel(tr("Storage unavailable"), storage);
    storageUsed->setObjectName("lblStorageUsed");
    storageUsed->setProperty("muted", true);
    storageUsed->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    storageUsed->setMinimumWidth(150);
    storageUsed->setStyleSheet("font-size:13px;");
    storageRow->addWidget(storageUsed, 0);
    storageLayout->addLayout(storageRow, 1);

    QLabel *uploadHint = new QLabel(
        tr("Wireless upload: Connect laptop/mobile to the Smart-PCB-CNC hotspot. "
           "Upload page opens automatically; fallback: http://10.42.0.1:8080"),
        storage);
    uploadHint->setObjectName("lblWirelessUploadHint");
    uploadHint->setProperty("muted", true);
    uploadHint->setWordWrap(false);
    uploadHint->setStyleSheet("font-size:12px;");
    storageLayout->addWidget(uploadHint);
    layout->addWidget(storage);

    QFrame *usbCard = qobject_cast<QFrame *>(makeCard(page));
    usbCard->setFixedHeight(168);
    QVBoxLayout *usbLayout = new QVBoxLayout(usbCard);
    usbLayout->setContentsMargins(10, 7, 10, 7);
    usbLayout->setSpacing(4);

    QHBoxLayout *usbHeading = new QHBoxLayout();
    usbHeading->setContentsMargins(2, 0, 2, 0);
    QLabel *usbTitle = new QLabel(tr("USB DRIVE"), usbCard);
    usbTitle->setStyleSheet("font-size:16px; font-weight:800;");
    usbHeading->addWidget(usbTitle);

    QComboBox *usbDrive = new QComboBox(usbCard);
    usbDrive->setObjectName("cboUsbDrive");
    usbDrive->setMinimumSize(250, 36);
    usbDrive->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    usbDrive->addItem(tr("No USB drive connected"), QString());
    usbDrive->setEnabled(false);
    usbHeading->addWidget(usbDrive, 1);

    QPushButton *refreshUsb = makeButton(tr("REFRESH"), "btnRefreshUsb", usbCard);
    refreshUsb->setMinimumSize(92, 36);
    refreshUsb->setStyleSheet("font-size:12px; font-weight:700;");
    usbHeading->addWidget(refreshUsb);

    QPushButton *ejectUsb = makeButton(tr("SAFE EJECT"), "btnEjectUsb", usbCard);
    ejectUsb->setMinimumSize(112, 36);
    ejectUsb->setStyleSheet("font-size:12px; font-weight:800;");
    ejectUsb->setEnabled(false);
    usbHeading->addWidget(ejectUsb);
    usbLayout->addLayout(usbHeading);

    QHBoxLayout *usbStatusRow = new QHBoxLayout();
    usbStatusRow->setContentsMargins(2, 0, 2, 0);
    QLabel *usbStatus = new QLabel(
        tr("USB drive disconnected. Insert a USB pen drive to browse G-code files."),
        usbCard);
    usbStatus->setObjectName("lblUsbStatus");
    usbStatus->setProperty("muted", true);
    usbStatus->setStyleSheet("font-size:12px; font-weight:600;");
    usbStatus->setWordWrap(false);
    usbStatusRow->addWidget(usbStatus, 1);

    QProgressBar *usbProgress = new QProgressBar(usbCard);
    usbProgress->setObjectName("barUsbCopyProgress");
    usbProgress->setRange(0, 100);
    usbProgress->setValue(0);
    usbProgress->setTextVisible(false);
    usbProgress->setFixedSize(135, 10);
    usbProgress->hide();
    usbStatusRow->addWidget(usbProgress, 0);
    usbLayout->addLayout(usbStatusRow);

    QTableWidget *usbTable = new QTableWidget(0, 3, usbCard);
    usbTable->setObjectName("usbFilesTable");
    usbTable->setHorizontalHeaderLabels({tr("USB file"), tr("Size"), tr("Action")});
    usbTable->verticalHeader()->hide();
    usbTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    usbTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    usbTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    usbTable->setColumnWidth(1, 88);
    usbTable->setColumnWidth(2, 178);
    usbTable->horizontalHeader()->setMinimumHeight(25);
    usbTable->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    usbTable->verticalHeader()->setDefaultSectionSize(38);
    usbTable->setShowGrid(false);
    usbTable->setFrameShape(QFrame::NoFrame);
    usbTable->setSelectionMode(QAbstractItemView::NoSelection);
    usbTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    usbTable->setFocusPolicy(Qt::NoFocus);
    usbTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    usbTable->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    usbTable->setAlternatingRowColors(false);
    usbLayout->addWidget(usbTable, 1);

    QLabel *usbEmpty = new QLabel(tr("No supported G-code files on the selected USB drive."),
                                  usbCard);
    usbEmpty->setObjectName("lblUsbFilesEmpty");
    usbEmpty->setProperty("muted", true);
    usbEmpty->setAlignment(Qt::AlignCenter);
    usbEmpty->setStyleSheet("font-size:12px;");
    usbEmpty->setMinimumHeight(30);
    usbEmpty->hide();
    usbLayout->addWidget(usbEmpty);
    layout->addWidget(usbCard);

    connect(usbDrive, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this, usbDrive](int index) {
        if (m_selectUsbDriveHandler)
            m_selectUsbDriveHandler(usbDrive->itemData(index).toString());
    });
    connect(refreshUsb, &QPushButton::clicked, this, [this] {
        if (m_refreshUsbDriveHandler)
            m_refreshUsbDriveHandler();
    });
    connect(ejectUsb, &QPushButton::clicked, this, [this] {
        if (m_ejectUsbDriveHandler)
            m_ejectUsbDriveHandler();
    });

    QFrame *listCard = qobject_cast<QFrame *>(makeCard(page));
    QVBoxLayout *listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(12, 8, 12, 9);
    listLayout->setSpacing(5);

    QHBoxLayout *listHeading = new QHBoxLayout();
    listHeading->setContentsMargins(4, 0, 4, 0);
    QLabel *filesTitle = new QLabel(tr("Files in CNC / Jobs"), listCard);
    filesTitle->setStyleSheet("font-size:17px; font-weight:700;");
    listHeading->addWidget(filesTitle);
    listHeading->addStretch(1);
    QPushButton *refresh = makeButton(tr("REFRESH"), "btnRefreshFiles", listCard);
    refresh->setMinimumSize(112, 42);
    refresh->setStyleSheet("font-size:14px; font-weight:700;");
    listHeading->addWidget(refresh);
    listLayout->addLayout(listHeading);

    QTableWidget *table = new QTableWidget(0, 3, listCard);
    table->setObjectName("jobFilesTable");
    table->setHorizontalHeaderLabels({tr("File name"), tr("Size"), tr("Actions")});
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    table->setColumnWidth(1, 122);
    table->setColumnWidth(2, 258);
    table->horizontalHeader()->setMinimumHeight(40);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table->horizontalHeaderItem(1)->setTextAlignment(Qt::AlignCenter);
    table->horizontalHeaderItem(2)->setTextAlignment(Qt::AlignCenter);
    table->verticalHeader()->setDefaultSectionSize(60);
    table->setShowGrid(false);
    table->setFrameShape(QFrame::NoFrame);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setFocusPolicy(Qt::NoFocus);
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setAlternatingRowColors(false);
    listLayout->addWidget(table, 1);

    QLabel *empty = new QLabel(
        tr("No G-code files found. Connect a laptop/mobile to the hotspot and upload a job."),
        listCard);
    empty->setObjectName("lblJobsEmpty");
    empty->setProperty("muted", true);
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    empty->setMinimumHeight(72);
    empty->hide();
    listLayout->addWidget(empty);
    layout->addWidget(listCard, 1);
    return page;
}

QWidget *SmartCncUi::buildJogPage()
{
    QWidget *page = new QWidget(this);
    page->setObjectName("smartJogPage");
    page->setAttribute(Qt::WA_StyledBackground, true);
    QHBoxLayout *layout = new QHBoxLayout(page);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(10);

    // Left area: three rows of XY/Z incremental motion buttons.
    QWidget *left = new QWidget(page);
    left->setFixedWidth(538);
    QVBoxLayout *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(8);

    QGridLayout *pad = new QGridLayout();
    pad->setSpacing(8);
    const struct { const char *name; const char *text; int row; int col; } pads[] = {
        {"btnJogNW", "↖", 0, 0}, {"btnJogYPlus", "↑\nY+", 0, 1},
        {"btnJogNE", "↗", 0, 2}, {"btnJogZPlus", "↑\nZ+", 0, 3},
        {"btnJogXMinus", "←\nX−", 1, 0}, {"btnJogStop", "STOP", 1, 1},
        {"btnJogXPlus", "X+\n→", 1, 2},
        {"btnJogSW", "↙", 2, 0}, {"btnJogYMinus", "↓\nY−", 2, 1},
        {"btnJogSE", "↘", 2, 2}, {"btnJogZMinus", "↓\nZ−", 2, 3}
    };
    for (const auto &item : pads) {
        const QString kind = QString(item.name) == "btnJogStop"
            ? QString("danger") : QString();
        QPushButton *button = makeButton(item.text, item.name, left, kind);
        button->setMinimumSize(0, 112);
        button->setStyleSheet("font-size:22px; font-weight:700;");
        pad->addWidget(button, item.row, item.col);
    }
    leftLayout->addLayout(pad, 1);

    auto addStepRow = [this, left](QVBoxLayout *parent, const QString &caption,
                                   const QString &axis, const QList<double> &values) {
        QWidget *row = new QWidget(left);
        QHBoxLayout *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(7);
        QLabel *label = new QLabel(caption, row);
        label->setProperty("muted", true);
        label->setFixedWidth(56);
        rowLayout->addWidget(label);
        for (double value : values) {
            const QString valueText = QString::number(value, 'g', 3);
            const QString objectName = QString("btnStep%1_%2")
                .arg(axis).arg(valueText);
            QPushButton *button = makeButton(valueText, objectName, row);
            button->setMinimumHeight(64);
            button->setStyleSheet("font-size:20px; font-weight:700;");
            rowLayout->addWidget(button, 1);
        }
        parent->addWidget(row);
    };

    addStepRow(leftLayout, "Step XY", "XY", {0.01, 0.1, 1.0, 5.0, 10.0});
    addStepRow(leftLayout, "Step Z", "Z", {0.01, 0.1, 1.0, 5.0});
    layout->addWidget(left);

    // Right area: home/unlock/reset, zeroing and jog-feed control.
    QWidget *right = new QWidget(page);
    right->setFixedWidth(360);
    QGridLayout *rightLayout = new QGridLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setHorizontalSpacing(8);
    rightLayout->setVerticalSpacing(8);

    const struct { const char *name; const char *text; int row; int col; } actions[] = {
        {"btnHome", "Home", 0, 0}, {"btnUnlock", "Unlock", 0, 1},
        {"btnReset", "Reset", 1, 0}, {"btnSpindle", "Spindle off", 1, 1},
        {"btnZeroZ", "Zero Z", 2, 0}, {"btnZeroXY", "Zero XY", 2, 1}
    };
    for (const auto &item : actions) {
        QPushButton *button = makeButton(item.text, item.name, right);
        button->setMinimumHeight(112);
        button->setStyleSheet("font-size:20px; font-weight:600;");
        rightLayout->addWidget(button, item.row, item.col);
    }

    QPushButton *goZero = makeButton("Go to XY zero", "btnGoXYZero", right, "primary");
    goZero->setMinimumHeight(72);
    goZero->setStyleSheet("font-size:22px; font-weight:700;");
    rightLayout->addWidget(goZero, 3, 0, 1, 2);

    QPushButton *feed = new QPushButton(right);
    feed->setObjectName("btnJogFeed");
    feed->setMinimumHeight(72);
    feed->setProperty("numericValue", 300.0);
    feed->setProperty("numericDecimals", 0);
    feed->setToolTip(tr("Tap to edit jog feed in millimetres per minute."));
    QHBoxLayout *feedLayout = new QHBoxLayout(feed);
    feedLayout->setContentsMargins(16, 4, 16, 4);
    QLabel *feedLabel = new QLabel(tr("Jog feed (mm/min)"), feed);
    feedLabel->setProperty("muted", true);
    feedLabel->setStyleSheet("font-size:15px; font-weight:400;");
    feedLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    feedLayout->addWidget(feedLabel, 1);
    QLabel *feedValue = new QLabel("300", feed);
    feedValue->setObjectName("btnJogFeedValue");
    feedValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    feedValue->setStyleSheet("font-size:24px; font-weight:700;");
    feedValue->setAttribute(Qt::WA_TransparentForMouseEvents);
    feedLayout->addWidget(feedValue);
    rightLayout->addWidget(feed, 4, 0, 1, 2);

    rightLayout->setRowStretch(0, 1);
    rightLayout->setRowStretch(1, 1);
    rightLayout->setRowStretch(2, 1);
    layout->addWidget(right);

    return page;
}

QWidget *SmartCncUi::buildProbePage()
{
    QWidget *page = new QWidget(this);
    page->setObjectName("smartProbePage");
    page->setAttribute(Qt::WA_StyledBackground, true);
    QHBoxLayout *layout = new QHBoxLayout(page);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(10);

    QFrame *left = qobject_cast<QFrame *>(makeCard(page));
    // Give the Height Map matrix more horizontal room while keeping the
    // PROBE page within the fixed 1024 px layout.
    left->setFixedWidth(350);
    QVBoxLayout *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(10, 10, 10, 10);
    leftLayout->setSpacing(8);

    auto makeNumericButton = [left](const QString &caption, const QString &name,
                                    double value, int decimals, int minHeight) {
        QPushButton *button = new QPushButton(left);
        button->setObjectName(name);
        button->setMinimumHeight(minHeight);
        button->setProperty("numericValue", value);
        button->setProperty("numericDecimals", decimals);
        button->setStyleSheet("text-align:left; padding:0;");

        QHBoxLayout *buttonLayout = new QHBoxLayout(button);
        buttonLayout->setContentsMargins(16, 0, 16, 0);
        buttonLayout->setSpacing(8);

        QLabel *title = new QLabel(caption, button);
        title->setAttribute(Qt::WA_TransparentForMouseEvents);
        title->setProperty("muted", true);
        title->setMinimumWidth(0);
        title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        title->setStyleSheet("font-size:15px; font-weight:400;");
        buttonLayout->addWidget(title, 1);

        QLabel *number = new QLabel(QString::number(value, 'f', decimals), button);
        number->setAttribute(Qt::WA_TransparentForMouseEvents);
        number->setObjectName(name + "Value");
        number->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        number->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        number->setStyleSheet("font:700 24px 'Consolas','Courier New',monospace;");
        buttonLayout->addWidget(number);
        return button;
    };

    QPushButton *plate = makeNumericButton(
        "Probe plate thickness (mm)", "btnProbePlate", 1.60, 2, 72);
    leftLayout->addWidget(plate);

    QGridLayout *fields = new QGridLayout();
    fields->setHorizontalSpacing(8);
    fields->setVerticalSpacing(8);
    const struct {
        const char *caption;
        const char *name;
        double value;
        int decimals;
        int row;
        int col;
    } inputs[] = {
        {"Size X", "btnProbeSizeX", 100.0, 2, 0, 0},
        {"Size Y", "btnProbeSizeY", 80.0, 2, 0, 1},
        {"Points X", "btnProbePointsX", 10, 0, 1, 0},
        {"Points Y", "btnProbePointsY", 10, 0, 1, 1},
        {"Zt (mm)", "btnProbeZTop", 2.0, 2, 2, 0},
        {"Zb (mm)", "btnProbeZBottom", -1.0, 2, 2, 1},
        {"Feed", "btnProbeFeed", 50, 0, 3, 0}
    };
    for (const auto &input : inputs) {
        QPushButton *button = makeNumericButton(
            QString::fromLatin1(input.caption), QString::fromLatin1(input.name),
            input.value, input.decimals, 84);
        fields->addWidget(button, input.row, input.col);
    }

    QPushButton *probeZ = makeButton("Probe Z", "btnProbeZ", left, "primary");
    probeZ->setMinimumHeight(84);
    probeZ->setStyleSheet("font-size:22px; font-weight:700;");
    fields->addWidget(probeZ, 3, 1);
    fields->setColumnStretch(0, 1);
    fields->setColumnStretch(1, 1);
    leftLayout->addLayout(fields);

    QLabel *detected = new QLabel("Detected Z: not probed", left);
    detected->setObjectName("lblDetectedZ");
    detected->setProperty("muted", true);
    detected->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    detected->setStyleSheet("font-size:13px;");
    leftLayout->addWidget(detected);

    QLabel *probeContact = new QLabel("P", left);
    probeContact->setObjectName("lblProbeContact");
    probeContact->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    probeContact->setFixedHeight(24);
    probeContact->setStyleSheet("font-size:22px; font-weight:900; color:#dc2626; padding-right:8px;");
    probeContact->setVisible(false);
    leftLayout->addWidget(probeContact);
    leftLayout->addStretch(1);
    layout->addWidget(left);

    QFrame *right = qobject_cast<QFrame *>(makeCard(page));
    right->setFixedWidth(548);
    QVBoxLayout *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(10, 10, 10, 10);
    rightLayout->setSpacing(8);

    QHBoxLayout *titleLayout = new QHBoxLayout();
    QLabel *mapTitle = new QLabel("Height map (mm)", right);
    mapTitle->setStyleSheet("font-size:16px; font-weight:700;");
    QLabel *summary = new QLabel("0 of 100 points", right);
    summary->setObjectName("lblHeightMapSummary");
    summary->setProperty("muted", true);
    summary->setStyleSheet("font-size:13px;");
    titleLayout->addWidget(mapTitle);
    titleLayout->addStretch();
    titleLayout->addWidget(summary);
    rightLayout->addLayout(titleLayout);

    m_heightMapHost = new QWidget(right);
    m_heightMapHost->setObjectName("heightMapHost");
    m_heightMapHost->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_heightMapHost->setMinimumHeight(304);
    QVBoxLayout *mapLayout = new QVBoxLayout(m_heightMapHost);
    mapLayout->setContentsMargins(0, 0, 0, 0);
    mapLayout->setSpacing(0);

    // Use a dedicated Smart UI view rather than moving Candle's legacy widget.
    // It displays the exact same HeightMapTableModel used by Candle's native
    // probing and interpolation pipeline.
    m_heightMapTable = new QTableView(m_heightMapHost);
    m_heightMapTable->setObjectName("smartHeightMapTable");
    m_heightMapTable->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_heightMapTable->setMinimumHeight(304);
    m_heightMapTable->setAlternatingRowColors(true);
    m_heightMapTable->setShowGrid(true);
    m_heightMapTable->setGridStyle(Qt::DashLine);
    m_heightMapTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_heightMapTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_heightMapTable->setFocusPolicy(Qt::NoFocus);
    // Keep explicit axis labels visible so every configured probing column,
    // including X10 at the maximum setting, is identifiable in the matrix.
    m_heightMapTable->horizontalHeader()->show();
    m_heightMapTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_heightMapTable->horizontalHeader()->setFixedHeight(32);
    m_heightMapTable->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
    m_heightMapTable->verticalHeader()->show();
    m_heightMapTable->verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    // Y10 is wider than the previous 38 px row-header area at 1024x600.
    m_heightMapTable->verticalHeader()->setFixedWidth(54);
    m_heightMapTable->verticalHeader()->setDefaultAlignment(Qt::AlignCenter);
    m_heightMapTable->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_heightMapTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    mapLayout->addWidget(m_heightMapTable, 1);
    rightLayout->addWidget(m_heightMapHost, 1);

    QProgressBar *progress = new QProgressBar(right);
    progress->setObjectName("progressProbe");
    progress->setRange(0, 100);
    progress->setValue(0);
    progress->setTextVisible(false);
    progress->setFixedHeight(10);
    rightLayout->addWidget(progress);

    QGridLayout *actions = new QGridLayout();
    actions->setHorizontalSpacing(7);
    actions->setVerticalSpacing(0);
    const struct { const char *name; const char *text; const char *kind; } buttons[] = {
        {"btnProbeStart", "Start", "primary"},
        {"btnProbeCancel", "Cancel", ""},
        {"btnProbeApply", "Apply", ""},
        {"btnProbeClear", "Clear", ""}
    };
    for (int i = 0; i < 4; ++i) {
        QPushButton *button = makeButton(
            buttons[i].text, buttons[i].name, right, QString::fromLatin1(buttons[i].kind));
        button->setMinimumHeight(84);
        actions->addWidget(button, 0, i);
    }
    rightLayout->addLayout(actions);
    layout->addWidget(right);

    return page;
}

QWidget *SmartCncUi::buildJobPage()
{
    QWidget *page = new QWidget(this);
    page->setObjectName("smartJobPage");
    page->setAttribute(Qt::WA_StyledBackground, true);
    QHBoxLayout *layout = new QHBoxLayout(page);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(10);

    // Left: retain the native OpenGL toolpath visualizer.
    QFrame *visualizerCard = qobject_cast<QFrame *>(makeCard(page));
    visualizerCard->setFixedWidth(528);
    QVBoxLayout *visualizerLayout = new QVBoxLayout(visualizerCard);
    visualizerLayout->setContentsMargins(10, 10, 10, 10);
    visualizerLayout->setSpacing(7);

    QLabel *fileName = new QLabel("No file loaded", visualizerCard);
    fileName->setObjectName("lblJobFile");
    fileName->setStyleSheet("font-size:18px; font-weight:700;");
    fileName->setMinimumHeight(24);
    visualizerLayout->addWidget(fileName);

    m_visualizerHost = new QWidget(visualizerCard);
    m_visualizerHost->setObjectName("visualizerHost");
    QVBoxLayout *hostLayout = new QVBoxLayout(m_visualizerHost);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    hostLayout->setSpacing(0);
    visualizerLayout->addWidget(m_visualizerHost, 1);

    QLabel *metadata = new QLabel("149.8 x 88.9 mm    Height map: off    Buffer 0", visualizerCard);
    metadata->setObjectName("lblJobMetadata");
    metadata->setProperty("muted", true);
    metadata->setStyleSheet("font-size:11px; font-family:'Consolas','Courier New',monospace;");
    metadata->setMinimumHeight(18);
    visualizerLayout->addWidget(metadata);
    layout->addWidget(visualizerCard);

    // Right: exact five-stage control stack from the supplied HTML.
    QWidget *right = new QWidget(page);
    right->setFixedWidth(370);
    QVBoxLayout *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(10);

    QFrame *progressCard = qobject_cast<QFrame *>(makeCard(right));
    progressCard->setFixedHeight(112);
    QVBoxLayout *progressLayout = new QVBoxLayout(progressCard);
    progressLayout->setContentsMargins(18, 12, 18, 12);
    progressLayout->setSpacing(8);

    QHBoxLayout *progressInfo = new QHBoxLayout();
    QLabel *percent = new QLabel("0%", progressCard);
    percent->setObjectName("lblJobPercent");
    percent->setStyleSheet("font-size:40px; font-weight:700;");
    QLabel *time = new QLabel("Estimated --", progressCard);
    time->setObjectName("lblJobTime");
    time->setProperty("muted", true);
    time->setStyleSheet("font-size:13px;");
    progressInfo->addWidget(percent);
    progressInfo->addStretch();
    progressInfo->addWidget(time);
    progressLayout->addLayout(progressInfo);

    QProgressBar *progress = new QProgressBar(progressCard);
    progress->setObjectName("progressJob");
    progress->setRange(0, 100);
    progress->setValue(0);
    progress->setTextVisible(false);
    progress->setFixedHeight(14);
    progressLayout->addWidget(progress);
    rightLayout->addWidget(progressCard);

    QPushButton *start = makeButton("START JOB", "btnJobStart", right, "primary");
    start->setFixedHeight(120);
    start->setStyleSheet("font-size:30px; font-weight:700;");
    rightLayout->addWidget(start);

    QGridLayout *pause = new QGridLayout();
    pause->setSpacing(10);
    QPushButton *pauseButton = makeButton("PAUSE", "btnJobPause", right);
    QPushButton *resumeButton = makeButton("RESUME", "btnJobResume", right);
    pauseButton->setFixedHeight(80);
    resumeButton->setFixedHeight(80);
    pauseButton->setStyleSheet("font-size:22px;");
    resumeButton->setStyleSheet("font-size:22px;");
    pause->addWidget(pauseButton, 0, 0);
    pause->addWidget(resumeButton, 0, 1);
    rightLayout->addLayout(pause);

    QPushButton *abort = makeButton("ABORT", "btnJobAbort", right, "danger");
    abort->setFixedHeight(80);
    abort->setStyleSheet("font-size:22px;");
    rightLayout->addWidget(abort);

    QGridLayout *extras = new QGridLayout();
    extras->setSpacing(10);
    QPushButton *check = makeButton("CHECK AREA", "btnCheckArea", right);
    QPushButton *tool = makeButton("CHANGE TOOL", "btnToolChange", right);
    check->setFixedHeight(80);
    tool->setFixedHeight(80);
    check->setStyleSheet("font-size:20px;");
    tool->setStyleSheet("font-size:20px;");
    extras->addWidget(check, 0, 0);
    extras->addWidget(tool, 0, 1);
    rightLayout->addLayout(extras);

    layout->addWidget(right);
    return page;
}

QWidget *SmartCncUi::buildSettingsPage()
{
    QWidget *page = new QWidget(this);
    page->setObjectName("smartSettingsPage");
    page->setAttribute(Qt::WA_StyledBackground, true);

    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->addStretch(1);

    // Maintenance remains a placeholder until the dedicated secure
    // Raspberry Pi maintenance service is implemented.
    QPushButton *maintenance = makeButton("MAINTENANCE", "btnMaintenance", page, "primary");
    maintenance->setFixedHeight(110);
    maintenance->setStyleSheet("font-size:26px; font-weight:700;");
    maintenance->setEnabled(false);
    maintenance->setToolTip(
        tr("Engineer authentication and Raspberry Pi desktop hand-off will be enabled with the maintenance service."));
    layout->addWidget(maintenance);

    layout->addStretch(1);
    return page;
}

QWidget *SmartCncUi::visualizerHost() const { return m_visualizerHost; }
QWidget *SmartCncUi::heightMapHost() const { return m_heightMapHost; }

void SmartCncUi::setHeightMapModel(QAbstractItemModel *model)
{
    if (!m_heightMapTable)
        return;

    m_heightMapTable->setModel(model);

    // Apply the stretch mode after the model is attached so every newly
    // created probing column is sized to the available table width.
    QHeaderView *horizontalHeader = m_heightMapTable->horizontalHeader();
    horizontalHeader->setMinimumSectionSize(28);
    horizontalHeader->setSectionResizeMode(QHeaderView::Stretch);
    horizontalHeader->resizeSections(QHeaderView::Stretch);

    m_heightMapTable->setVisible(true);
    m_heightMapTable->updateGeometry();
    m_heightMapTable->viewport()->update();
}

void SmartCncUi::refreshHeightMapTable()
{
    if (!m_heightMapTable)
        return;

    // Model resets recreate the section layout when the X/Y grid changes.
    // Reapply the mode so a 10-column grid always fits inside the card.
    QHeaderView *horizontalHeader = m_heightMapTable->horizontalHeader();
    horizontalHeader->setMinimumSectionSize(28);
    horizontalHeader->setSectionResizeMode(QHeaderView::Stretch);
    horizontalHeader->resizeSections(QHeaderView::Stretch);

    m_heightMapTable->updateGeometry();
    m_heightMapTable->viewport()->update();
}

QPushButton *SmartCncUi::button(const QString &name) const { return findChild<QPushButton *>(name); }
QToolButton *SmartCncUi::navButton(const QString &name) const { return findChild<QToolButton *>(name); }
QComboBox *SmartCncUi::combo(const QString &name) const { return findChild<QComboBox *>(name); }
QDoubleSpinBox *SmartCncUi::spinBox(const QString &name) const { return findChild<QDoubleSpinBox *>(name); }

double SmartCncUi::numericValue(const QString &name) const
{
    QPushButton *field = button(name);
    return field ? field->property("numericValue").toDouble() : qQNaN();
}

void SmartCncUi::setNumericValue(const QString &name, double value)
{
    QPushButton *field = button(name);
    if (!field)
        return;
    field->setProperty("numericValue", value);
    const int decimals = field->property("numericDecimals").toInt();
    if (QLabel *display = findChild<QLabel *>(name + "Value"))
        display->setText(QString::number(value, 'f', decimals));
}

void SmartCncUi::setDetectedZ(const QString &text)
{
    if (QLabel *label = findChild<QLabel *>("lblDetectedZ"))
        label->setText("Detected Z: " + text);
}

void SmartCncUi::setProbeContact(bool active)
{
    if (QLabel *indicator = findChild<QLabel *>("lblProbeContact"))
        indicator->setVisible(active);
}

QListWidget *SmartCncUi::recentFilesList() const { return findChild<QListWidget *>("recentFilesList"); }

bool SmartCncUi::visualizerPageActive() const
{
    return m_pages && m_pages->currentIndex() == 3;
}

void SmartCncUi::setJogSteps(double xy, double z)
{
    m_jogStepXY = xy;
    m_jogStepZ = z;

    const struct { const char *axis; double value; } active[] = {
        {"XY", m_jogStepXY}, {"Z", m_jogStepZ}
    };
    for (const auto &selection : active) {
        const QString prefix = QString("btnStep%1_").arg(selection.axis);
        const QList<QPushButton *> buttons = findChildren<QPushButton *>();
        for (QPushButton *button : buttons) {
            if (!button->objectName().startsWith(prefix))
                continue;
            bool ok = false;
            const double buttonValue = button->text().toDouble(&ok);
            const bool selected = ok && qFuzzyCompare(buttonValue + 1.0, selection.value + 1.0);
            button->setProperty("primary", selected);
            button->style()->unpolish(button);
            button->style()->polish(button);
            button->update();
        }
    }
}

double SmartCncUi::jogStepXY() const { return m_jogStepXY; }
double SmartCncUi::jogStepZ() const { return m_jogStepZ; }

void SmartCncUi::showPage(int page)
{
    if (!m_pages || page < 0 || page >= m_pages->count()) return;
    m_pages->setCurrentIndex(page);
    const QString names[] = {"files","jog","probe","job","setting"};
    const QString icons[] = {"files","jog","probe","job","setting"};
    const QColor normalIcon("#4b5563");
    const QColor activeIcon("#ffffff");
    for (int i=0;i<5;++i) {
        QToolButton *tab = navButton(QString("nav%1").arg(names[i]));
        if (tab) {
            tab->setChecked(i == page);
            tab->setProperty("navActive", i == page);
            tab->setIcon(makeSmartIcon(icons[i], i == page ? activeIcon : normalIcon));
            tab->style()->unpolish(tab);
            tab->style()->polish(tab);
        }
    }
}

void SmartCncUi::setStatus(const QString &status, const QString &hint, bool connected)
{
    QLabel *state = findChild<QLabel *>("lblMachineState");
    QLabel *stateHint = findChild<QLabel *>("lblStateHint");
    if (state && state->text() != status) state->setText(status);
    if (stateHint && stateHint->text() != hint) stateHint->setText(hint);
    // Use a clear status border; only repolish when the status color actually changes.
    QWidget *stateWidget = state ? state->parentWidget() : nullptr;
    if (stateWidget) {
        const bool alarm = status.contains("Alarm", Qt::CaseInsensitive) ||
                           status.contains("Door", Qt::CaseInsensitive) ||
                           status.contains("Error", Qt::CaseInsensitive);
        const QString background = "#ffffff";
        const QString style = QString("QFrame#smartCard { background:%1; border:2px solid %2; border-radius:10px; }")
            .arg(background).arg(alarm ? "#dc2626" : connected ? "#16a34a" : "#9ca3af");
        if (style != m_lastStatusStyle) {
            stateWidget->setStyleSheet(style);
            m_lastStatusStyle = style;
        }
    }
}

void SmartCncUi::setCoordinates(double wx, double wy, double wz,
                                double mx, double my, double mz)
{
    const QString vals[] = {QString::number(wx,'f',3),QString::number(wy,'f',3),QString::number(wz,'f',3)};
    const QString machines[] = {QString("M %1").arg(mx,0,'f',3),QString("M %1").arg(my,0,'f',3),QString("M %1").arg(mz,0,'f',3)};
    const QString axes[] = {"X","Y","Z"};
    for(int i=0;i<3;++i) {
        QLabel *work = findChild<QLabel *>(QString("lblWork%1").arg(axes[i]));
        QLabel *machine = findChild<QLabel *>(QString("lblMachine%1").arg(axes[i]));
        if(work && work->text() != vals[i]) work->setText(vals[i]);
        if(machine && machine->text() != machines[i]) machine->setText(machines[i]);
    }
}

void SmartCncUi::setLoadedFile(const QString &fileName, int lineCount)
{
    const QString display = fileName.isEmpty()
        ? tr("No file loaded") : QFileInfo(fileName).fileName();
    QLabel *loaded = findChild<QLabel *>("lblLoadedFile");
    QLabel *jobFile = findChild<QLabel *>("lblJobFile");
    if (loaded) {
        loaded->setToolTip(display);
        const int availableWidth = qMax(80, loaded->width());
        const QString visible = QFontMetrics(loaded->font()).elidedText(
            display, Qt::ElideRight, availableWidth);
        if (loaded->text() != visible)
            loaded->setText(visible);
    }
    Q_UNUSED(lineCount)
    if (jobFile && jobFile->text() != display)
        jobFile->setText(display);
}

void SmartCncUi::setJobProgress(int percent, const QString &timeText)
{
    percent = qBound(0, percent, 100);
    if (QProgressBar *progress = findChild<QProgressBar *>("progressJob"))
        if (progress->value() != percent) progress->setValue(percent);
    if (QLabel *label = findChild<QLabel *>("lblJobPercent")) {
        const QString value = QString("%1%").arg(percent);
        if (label->text() != value) label->setText(value);
    }
    if (QLabel *time = findChild<QLabel *>("lblJobTime"))
        if (time->text() != timeText) time->setText(timeText);
}

void SmartCncUi::setJobMetadata(const QString &sizeText,
                                const QString &heightMapText, int buffer)
{
    const QString value = QString("%1    Height map: %2    Buffer %3")
        .arg(sizeText, heightMapText).arg(qMax(0, buffer));
    if (QLabel *label = findChild<QLabel *>("lblJobMetadata"))
        if (label->text() != value) label->setText(value);
}

void SmartCncUi::showJobCompleteDialog(const QString &fileName, const QString &elapsed)
{
    QDialog dialog(this, Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setObjectName("jobCompleteDialog");
    dialog.setAttribute(Qt::WA_StyledBackground, true);
    dialog.setAutoFillBackground(true);
    dialog.setPalette(qApp->palette());
    dialog.setWindowModality(Qt::ApplicationModal);
    dialog.setFixedSize(460, 250);
    dialog.setStyleSheet(smartModalStyle(
        "QLabel#jobCompleteTitle { font-size:30px; font-weight:700; }"
        "QPushButton { min-height:84px; font-size:28px; font-weight:700; }"));

    QVBoxLayout *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 22, 24, 22);
    layout->setSpacing(16);

    QLabel *title = new QLabel(tr("Job complete"), &dialog);
    title->setObjectName("jobCompleteTitle");
    title->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);

    QLabel *file = new QLabel(fileName, &dialog);
    file->setAlignment(Qt::AlignCenter);
    file->setProperty("muted", true);
    file->setStyleSheet("font-size:17px;");
    layout->addWidget(file);

    QLabel *time = new QLabel(tr("Time elapsed: %1").arg(elapsed), &dialog);
    time->setAlignment(Qt::AlignCenter);
    layout->addWidget(time);

    QPushButton *ok = new QPushButton(tr("OK"), &dialog);
    ok->setProperty("primary", true);
    layout->addWidget(ok);
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}

void SmartCncUi::setToolChangeHandlers(
    const std::function<void()> &probeHandler,
    const std::function<void()> &resumeHandler)
{
    m_toolChangeProbeHandler = probeHandler;
    m_toolChangeResumeHandler = resumeHandler;
}

void SmartCncUi::showToolChangeDialog(bool hasJob, const QString &status, bool probed)
{
    if (!m_toolChangeDialog) {
        QDialog *dialog = new QDialog(this, Qt::Dialog | Qt::FramelessWindowHint);
        dialog->setObjectName("toolChangeDialog");
        dialog->setAttribute(Qt::WA_StyledBackground, true);
        dialog->setAutoFillBackground(true);
        dialog->setPalette(qApp->palette());
        dialog->setWindowModality(Qt::ApplicationModal);
        dialog->setFixedSize(600, 350);
        dialog->setStyleSheet(smartModalStyle(
            "QLabel#toolChangeTitle { font-size:26px; font-weight:700; }"
            "QLabel#toolChangeInstructions { font-size:18px; }"
            "QPushButton { min-height:88px; font-size:22px; font-weight:700; }"));

        QVBoxLayout *layout = new QVBoxLayout(dialog);
        layout->setContentsMargins(24, 20, 24, 20);
        layout->setSpacing(15);

        QLabel *title = new QLabel(tr("Change tool"), dialog);
        title->setObjectName("toolChangeTitle");
        layout->addWidget(title);

        QLabel *instructions = new QLabel(
            tr("Spindle is off. Z is at the top and XY is at zero.\n"
               "1. Change the bit.\n"
               "2. Attach the probe clip and tap Probe Z.\n"
               "3. Remove the clip and tap Resume."), dialog);
        instructions->setObjectName("toolChangeInstructions");
        instructions->setWordWrap(true);
        layout->addWidget(instructions, 1);

        QLabel *message = new QLabel(dialog);
        message->setObjectName("lblToolChangeStatus");
        message->setProperty("muted", true);
        message->setStyleSheet("font-size:14px;");
        layout->addWidget(message);

        QGridLayout *actions = new QGridLayout();
        actions->setSpacing(12);
        QPushButton *probe = new QPushButton(tr("Probe Z"), dialog);
        probe->setObjectName("btnToolChangeProbe");
        probe->setProperty("primary", true);
        QPushButton *resume = new QPushButton(hasJob ? tr("Resume job") : tr("Done"), dialog);
        resume->setObjectName("btnToolChangeResume");
        actions->addWidget(probe, 0, 0);
        actions->addWidget(resume, 0, 1);
        layout->addLayout(actions);

        // These controls are created lazily with the modal dialog. Connect
        // them here, not during initial Smart UI setup before they exist.
        connect(probe, &QPushButton::clicked, this, [this] {
            if (m_toolChangeProbeHandler)
                m_toolChangeProbeHandler();
        });
        connect(resume, &QPushButton::clicked, this, [this] {
            if (m_toolChangeResumeHandler)
                m_toolChangeResumeHandler();
        });

        connect(dialog, &QDialog::finished, this, [this, dialog] {
            if (m_toolChangeDialog == dialog)
                m_toolChangeDialog = nullptr;
            dialog->deleteLater();
        });
        m_toolChangeDialog = dialog;
    }

    updateToolChangeDialog(hasJob, status, probed);
    m_toolChangeDialog->show();
    m_toolChangeDialog->raise();
    m_toolChangeDialog->activateWindow();
}

void SmartCncUi::updateToolChangeDialog(bool hasJob, const QString &status, bool probed)
{
    if (!m_toolChangeDialog)
        return;
    if (QLabel *message = m_toolChangeDialog->findChild<QLabel *>("lblToolChangeStatus"))
        message->setText(status);
    if (QPushButton *probe = m_toolChangeDialog->findChild<QPushButton *>("btnToolChangeProbe")) {
        const bool touchOffBusy =
            status.contains("probing", Qt::CaseInsensitive) ||
            status.contains("touching off", Qt::CaseInsensitive) ||
            status.contains("applying", Qt::CaseInsensitive);
        probe->setEnabled(!touchOffBusy);
        probe->setText(probed ? tr("Probe again") : tr("Probe Z"));
    }
    if (QPushButton *resume = m_toolChangeDialog->findChild<QPushButton *>("btnToolChangeResume")) {
        resume->setText(hasJob ? tr("Resume job") : tr("Done"));
        resume->setEnabled(probed);
        resume->setProperty("primary", probed);
        resume->style()->unpolish(resume);
        resume->style()->polish(resume);
    }
}

void SmartCncUi::hideToolChangeDialog()
{
    if (m_toolChangeDialog)
        m_toolChangeDialog->accept();
}

void SmartCncUi::showToast(const QString &message)
{
    if (!m_toastLabel) {
        m_toastLabel = new QLabel(this);
        m_toastLabel->setObjectName("smartToast");
        m_toastLabel->setAlignment(Qt::AlignCenter);
        m_toastLabel->setStyleSheet(
            "QLabel { background:#111827; color:#ffffff; border-radius:10px; "
            "padding:10px 16px; font-size:15px; font-weight:600; }");
    }
    m_toastLabel->setText(message);
    m_toastLabel->adjustSize();
    m_toastLabel->setMinimumWidth(250);
    m_toastLabel->move((width() - m_toastLabel->width()) / 2, 76);
    m_toastLabel->show();
    m_toastLabel->raise();
    QTimer::singleShot(2200, m_toastLabel, &QWidget::hide);
}

void SmartCncUi::setRecentFiles(const QStringList &paths)
{
    QListWidget *list = recentFilesList();
    if (!list) return;
    bool unchanged = list->count() == paths.size();
    if (unchanged) {
        for (int i = 0; i < paths.size(); ++i) {
            if (list->item(i)->data(Qt::UserRole).toString() != paths.at(i)) {
                unchanged = false;
                break;
            }
        }
    }
    if (unchanged) return;
    list->clear();
    for (const QString &path : paths) {
        if (path.isEmpty()) continue;
        QListWidgetItem *item = new QListWidgetItem(QFileInfo(path).fileName(), list);
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
    }
    if (list->count() == 0) {
        QListWidgetItem *item = new QListWidgetItem("No recent G-code files", list);
        item->setFlags(Qt::NoItemFlags);
    }
}

void SmartCncUi::setFileManagerHandlers(
    const std::function<void(const QString &)> &loadHandler,
    const std::function<void(const QString &)> &deleteHandler,
    const std::function<void()> &refreshHandler)
{
    m_loadJobFileHandler = loadHandler;
    m_deleteJobFileHandler = deleteHandler;
    m_refreshJobFilesHandler = refreshHandler;

    if (QPushButton *refresh = button("btnRefreshFiles")) {
        connect(refresh, &QPushButton::clicked, this, [this] {
            if (m_refreshJobFilesHandler)
                m_refreshJobFilesHandler();
        });
    }
}

void SmartCncUi::setStorageInfo(qint64 totalBytes, qint64 availableBytes)
{
    QLabel *freeLabel = findChild<QLabel *>("lblStorageFree");
    QLabel *usedLabel = findChild<QLabel *>("lblStorageUsed");
    QProgressBar *bar = findChild<QProgressBar *>("barStorageUsage");
    if (!freeLabel || !usedLabel || !bar)
        return;

    if (totalBytes <= 0 || availableBytes < 0) {
        freeLabel->setText(tr("Storage unavailable"));
        usedLabel->setText(tr("Check CNC/Jobs storage"));
        bar->setValue(0);
        return;
    }

    const qint64 available = qMin(availableBytes, totalBytes);
    const qint64 used = qMax<qint64>(0, totalBytes - available);
    const double gib = 1024.0 * 1024.0 * 1024.0;
    const QString freeText = QString("%1 GB free").arg(available / gib, 0, 'f', 1);
    const QString usedText = QString("%1 of %2 GB used")
        .arg(used / gib, 0, 'f', 1)
        .arg(totalBytes / gib, 0, 'f', 1);
    const int percent = qBound(0, qRound((double(used) * 100.0) / double(totalBytes)), 100);

    if (freeLabel->text() != freeText)
        freeLabel->setText(freeText);
    if (usedLabel->text() != usedText)
        usedLabel->setText(usedText);
    if (bar->value() != percent)
        bar->setValue(percent);
}

void SmartCncUi::setJobFiles(const QStringList &paths, const QString &loadedPath,
                             const QString &activePath, bool actionsEnabled)
{
    QTableWidget *table = findChild<QTableWidget *>("jobFilesTable");
    QLabel *empty = findChild<QLabel *>("lblJobsEmpty");
    if (!table || !empty)
        return;

    const QString loadedCanonical = QFileInfo(loadedPath).canonicalFilePath();
    const QString activeCanonical = QFileInfo(activePath).canonicalFilePath();
    QString signature = QString("%1|%2|").arg(actionsEnabled ? "1" : "0")
        .arg(loadedCanonical + "|" + activeCanonical);
    for (const QString &path : paths) {
        const QFileInfo info(path);
        signature += info.absoluteFilePath() + "|" +
            QString::number(info.size()) + "|" +
            QString::number(info.lastModified().toMSecsSinceEpoch()) + ";";
    }
    if (signature == m_lastJobFilesSignature)
        return;
    m_lastJobFilesSignature = signature;

    table->setRowCount(0);
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile() || info.isSymLink())
            continue;

        const QString canonical = info.canonicalFilePath();
        const bool isLoaded = !loadedCanonical.isEmpty() && canonical == loadedCanonical;
        const bool isActive = !activeCanonical.isEmpty() && canonical == activeCanonical;
        const int row = table->rowCount();
        table->insertRow(row);
        table->setRowHeight(row, 60);

        QWidget *nameCell = new QWidget(table);
        QVBoxLayout *nameLayout = new QVBoxLayout(nameCell);
        nameLayout->setContentsMargins(7, 3, 5, 3);
        nameLayout->setSpacing(1);
        QLabel *name = new QLabel(info.fileName(), nameCell);
        name->setStyleSheet("font-size:18px; font-weight:700;");
        name->setToolTip(info.absoluteFilePath());
        name->setWordWrap(false);
        nameLayout->addWidget(name);
        QLabel *state = new QLabel(isActive ? tr("Running") :
                                   isLoaded ? tr("Loaded") : QString(), nameCell);
        state->setProperty("muted", true);
        state->setStyleSheet(isActive
            ? "font-size:12px; font-weight:700; color:#dc2626;"
            : "font-size:12px; font-weight:700; color:#1d4ed8;");
        state->setVisible(isActive || isLoaded);
        nameLayout->addWidget(state);
        table->setCellWidget(row, 0, nameCell);

        QLabel *size = new QLabel(QString("%1 KB").arg(info.size() / 1024.0, 0, 'f', 1), table);
        size->setAlignment(Qt::AlignCenter);
        size->setStyleSheet("font:16px 'Consolas','Courier New',monospace;");
        size->setToolTip(QString::number(info.size()) + tr(" bytes"));
        table->setCellWidget(row, 1, size);

        QWidget *actions = new QWidget(table);
        QHBoxLayout *actionsLayout = new QHBoxLayout(actions);
        actionsLayout->setContentsMargins(2, 4, 2, 4);
        actionsLayout->setSpacing(8);

        QPushButton *load = makeButton(isLoaded ? tr("Loaded") : tr("Load"),
                                       "btnLoadJobFile", actions,
                                       isLoaded ? QString("primary") : QString());
        load->setMinimumSize(104, 48);
        load->setEnabled(actionsEnabled && !isLoaded);
        load->setToolTip(isLoaded ? tr("This file is already loaded") :
                                   tr("Load this G-code file and return to JOG"));
        connect(load, &QPushButton::clicked, this, [this, path] {
            if (m_loadJobFileHandler)
                m_loadJobFileHandler(path);
        });
        actionsLayout->addWidget(load, 1);

        QPushButton *remove = makeButton(tr("Delete"), "btnDeleteJobFile", actions);
        remove->setProperty("fileDelete", true);
        if (remove->style()) {
            remove->style()->unpolish(remove);
            remove->style()->polish(remove);
        }
        remove->setMinimumSize(104, 48);
        remove->setEnabled(actionsEnabled && !isActive);
        remove->setToolTip(isActive ? tr("The active CNC job cannot be deleted") :
                                     tr("Permanently delete this file from CNC/Jobs"));
        connect(remove, &QPushButton::clicked, this, [this, path] {
            if (m_deleteJobFileHandler)
                m_deleteJobFileHandler(path);
        });
        actionsLayout->addWidget(remove, 1);
        table->setCellWidget(row, 2, actions);
    }

    const bool hasFiles = table->rowCount() > 0;
    table->setVisible(hasFiles);
    empty->setVisible(!hasFiles);
}


void SmartCncUi::setUsbManagerHandlers(
    const std::function<void(const QString &)> &copyHandler,
    const std::function<void(const QString &)> &selectHandler,
    const std::function<void()> &ejectHandler,
    const std::function<void()> &refreshHandler)
{
    m_copyUsbFileHandler = copyHandler;
    m_selectUsbDriveHandler = selectHandler;
    m_ejectUsbDriveHandler = ejectHandler;
    m_refreshUsbDriveHandler = refreshHandler;
}

void SmartCncUi::setUsbDriveList(const QStringList &devices,
                                 const QStringList &labels,
                                 const QString &selectedDevice)
{
    QComboBox *combo = findChild<QComboBox *>(QStringLiteral("cboUsbDrive"));
    if (!combo)
        return;

    QString signature;
    for (int i = 0; i < devices.size(); ++i)
        signature += devices.at(i) + QLatin1Char('|') +
            (i < labels.size() ? labels.at(i) : devices.at(i)) + QLatin1Char(';');
    if (signature != m_lastUsbDriveSignature) {
        m_lastUsbDriveSignature = signature;
        const QSignalBlocker blocker(combo);
        combo->clear();
        for (int i = 0; i < devices.size(); ++i)
            combo->addItem(i < labels.size() ? labels.at(i) : devices.at(i), devices.at(i));
        if (combo->count() == 0)
            combo->addItem(tr("No USB drive connected"), QString());
    }

    int selectedIndex = -1;
    for (int i = 0; i < combo->count(); ++i) {
        if (combo->itemData(i).toString() == selectedDevice) {
            selectedIndex = i;
            break;
        }
    }
    {
        const QSignalBlocker blocker(combo);
        combo->setCurrentIndex(selectedIndex >= 0 ? selectedIndex : 0);
    }
    combo->setEnabled(!devices.isEmpty());
}

void SmartCncUi::setUsbFiles(const QStringList &paths,
                             const QStringList &displayNames,
                             const QStringList &sizes,
                             bool enabled)
{
    QTableWidget *table = findChild<QTableWidget *>(QStringLiteral("usbFilesTable"));
    QLabel *empty = findChild<QLabel *>(QStringLiteral("lblUsbFilesEmpty"));
    if (!table || !empty)
        return;

    QString signature = enabled ? QStringLiteral("1|") : QStringLiteral("0|");
    for (int i = 0; i < paths.size(); ++i) {
        signature += paths.at(i) + QLatin1Char('|');
        if (i < sizes.size())
            signature += sizes.at(i);
        signature += QLatin1Char(';');
    }
    if (signature != m_lastUsbFilesSignature) {
        m_lastUsbFilesSignature = signature;
        table->setRowCount(0);
        for (int i = 0; i < paths.size(); ++i) {
            const QString path = paths.at(i);
            const QString displayName = i < displayNames.size()
                ? displayNames.at(i) : QFileInfo(path).fileName();
            const QString sizeText = i < sizes.size() ? sizes.at(i) : QString();

            const int row = table->rowCount();
            table->insertRow(row);
            table->setRowHeight(row, 38);

            QLabel *name = new QLabel(displayName, table);
            name->setStyleSheet("font-size:14px; font-weight:700;");
            name->setToolTip(path);
            name->setContentsMargins(5, 0, 3, 0);
            table->setCellWidget(row, 0, name);

            QLabel *size = new QLabel(sizeText, table);
            size->setAlignment(Qt::AlignCenter);
            size->setStyleSheet("font:12px 'Consolas','Courier New',monospace;");
            table->setCellWidget(row, 1, size);

            QPushButton *copy = makeButton(tr("COPY TO MACHINE"), "btnCopyUsbFile", table,
                                           QStringLiteral("primary"));
            copy->setMinimumHeight(32);
            copy->setStyleSheet("font-size:11px; font-weight:800;");
            copy->setEnabled(enabled);
            connect(copy, &QPushButton::clicked, this, [this, path] {
                if (m_copyUsbFileHandler)
                    m_copyUsbFileHandler(path);
            });
            table->setCellWidget(row, 2, copy);
        }
    } else {
        for (int row = 0; row < table->rowCount(); ++row) {
            if (QWidget *cell = table->cellWidget(row, 2)) {
                if (QPushButton *copy = cell->findChild<QPushButton *>())
                    copy->setEnabled(enabled);
            }
        }
    }

    const bool hasFiles = table->rowCount() > 0;
    table->setVisible(hasFiles);
    empty->setVisible(!hasFiles);
    if (!hasFiles)
        empty->setText(tr("No supported G-code files on the selected USB drive."));
}

void SmartCncUi::setUsbStatus(const QString &status, int progress,
                              bool copyBusy, bool ejectEnabled)
{
    if (QLabel *label = findChild<QLabel *>(QStringLiteral("lblUsbStatus")))
        label->setText(status);

    if (QProgressBar *bar = findChild<QProgressBar *>(QStringLiteral("barUsbCopyProgress"))) {
        bar->setVisible(copyBusy || progress >= 0);
        if (progress >= 0)
            bar->setValue(qBound(0, progress, 100));
    }

    if (QPushButton *eject = button(QStringLiteral("btnEjectUsb")))
        eject->setEnabled(ejectEnabled && !copyBusy);
    if (QPushButton *refresh = button(QStringLiteral("btnRefreshUsb")))
        refresh->setEnabled(!copyBusy);
    if (QComboBox *combo = findChild<QComboBox *>(QStringLiteral("cboUsbDrive")))
        combo->setEnabled(!copyBusy && combo->count() > 0 &&
                          !combo->itemData(0).toString().isEmpty());

    QTableWidget *table = findChild<QTableWidget *>(QStringLiteral("usbFilesTable"));
    if (table) {
        for (int row = 0; row < table->rowCount(); ++row) {
            QWidget *cell = table->cellWidget(row, 2);
            QPushButton *copy = cell ? cell->findChild<QPushButton *>() : nullptr;
            if (copy)
                copy->setEnabled(!copyBusy && ejectEnabled);
        }
    }
}

void SmartCncUi::setSpindleActive(bool active)
{
    QPushButton *button = this->button("btnSpindle");
    if(button) {
        const QString text = active ? "SPINDLE ON" : "SPINDLE OFF";
        if (button->text() != text) button->setText(text);
    }
}

void SmartCncUi::setHeightMapSummary(const QString &summary, int percent)
{
    if (QLabel *label = findChild<QLabel *>("lblHeightMapSummary"))
        if (label->text() != summary) label->setText(summary);
    if (QProgressBar *progress = findChild<QProgressBar *>("progressProbe")) {
        const int value = qBound(0,percent,100);
        if (progress->value() != value) progress->setValue(value);
    }
}

void SmartCncUi::applyTheme()
{
    // Use the fixed Light Workshop palette for every Qt-created popup/dialog.
    if (qApp) {
        if (!qApp->style() ||
            qApp->style()->objectName().compare("fusion", Qt::CaseInsensitive) != 0) {
            if (QStyle *fusion = QStyleFactory::create("Fusion"))
                qApp->setStyle(fusion);
        }

        const QColor window("#e9edf2");
        const QColor surface("#ffffff");
        const QColor alternate("#f5f7fa");
        const QColor text("#111827");
        const QColor border("#c3ccd8");
        const QColor accent("#1d4ed8");
        const QColor disabled("#9ca3af");

        QPalette palette;
        palette.setColor(QPalette::Window, window);
        palette.setColor(QPalette::WindowText, text);
        palette.setColor(QPalette::Base, surface);
        palette.setColor(QPalette::AlternateBase, alternate);
        palette.setColor(QPalette::ToolTipBase, surface);
        palette.setColor(QPalette::ToolTipText, text);
        palette.setColor(QPalette::Text, text);
        palette.setColor(QPalette::Button, surface);
        palette.setColor(QPalette::ButtonText, text);
        palette.setColor(QPalette::BrightText, QColor("#ef4444"));
        palette.setColor(QPalette::Link, accent);
        palette.setColor(QPalette::Highlight, accent);
        palette.setColor(QPalette::HighlightedText, QColor("#ffffff"));
        palette.setColor(QPalette::Mid, border);
        palette.setColor(QPalette::Dark, window);
        palette.setColor(QPalette::Light, surface);
        palette.setColor(QPalette::Disabled, QPalette::WindowText, disabled);
        palette.setColor(QPalette::Disabled, QPalette::Text, disabled);
        palette.setColor(QPalette::Disabled, QPalette::ButtonText, disabled);
        qApp->setPalette(palette);
    }

    setStyleSheet(QString::fromUtf8(kLightStyle));

    for (const QString &axis : {QString("X"), QString("Y"), QString("Z")}) {
        if (QLabel *label = findChild<QLabel *>(QString("lblAxis%1").arg(axis)))
            label->setStyleSheet("font-size:18px; font-weight:700; color:#1d4ed8;");
    }

    m_lastStatusStyle.clear();
    if (m_pages)
        showPage(m_pages->currentIndex());

    // Re-polish the Smart CNC widget tree after applying the fixed palette.
    if (style()) {
        style()->unpolish(this);
        style()->polish(this);
    }
    const QList<QWidget *> themedWidgets = findChildren<QWidget *>();
    for (QWidget *widget : themedWidgets) {
        if (!widget)
            continue;
        if (widget->style()) {
            widget->style()->unpolish(widget);
            widget->style()->polish(widget);
        }
        widget->update();
    }
    update();
}
