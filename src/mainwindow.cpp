#include "mainwindow.h"
#include "zwoimporter.h"
#include <QAbstractItemView>
#include <QComboBox>
#include <QColor>
#include <QFileDialog>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPaintEvent>
#include <QPushButton>
#include <QStatusBar>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>
#include <QIcon>
#include <QPixmap>
#include <QStackedWidget>
#include <QTimer>
#include <QVariant>
#include <QFrame>
#include <algorithm>

static QString clockText(int seconds)
{
    seconds=qMax(0,seconds);
    return QString("%1:%2").arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0'));
}

static QPixmap kinetiqoLogo(int size)
{
    QPixmap logo(":/branding/kinetiqo-logo.png");
    if (logo.isNull()) return {};
    return logo.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

class WorkoutProfileWidget final : public QWidget {
public:
    explicit WorkoutProfileWidget(QWidget *parent=nullptr):QWidget(parent){setMinimumHeight(230);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
    void setWorkout(const Workout &workout,int ftp){m_workout=workout;m_ftp=ftp;update();}
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#191e26"));
        const QRectF area=QRectF(rect()).adjusted(28,18,-18,-28);
        p.setPen(QPen(QColor("#303a49"),1));
        for(int i=0;i<4;++i){qreal y=area.bottom()-i*area.height()/3.0;p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));}
        p.setPen(QColor("#9aa6b5"));p.setFont(QFont("Sans Serif",9));
        p.drawText(QRectF(0,area.top()-12,26,18),Qt::AlignRight|Qt::AlignVCenter,"500");
        p.drawText(QRectF(0,area.bottom()-10,26,18),Qt::AlignRight|Qt::AlignVCenter,"0");
        if(m_workout.intervals.isEmpty())return;
        int total=0;for(const auto &v:m_workout.intervals)total+=qMax(1,v.durationSeconds);
        qreal x=area.left();const qreal gap=3;
        const QColor colors[] = {QColor("#344155"),QColor("#24495a"),QColor("#24483d"),QColor("#5a4827"),QColor("#59392f"),QColor("#343d60")};
        for(int i=0;i<m_workout.intervals.size();++i){
            const auto &v=m_workout.intervals.at(i);
            qreal w=area.width()*qMax(1,v.durationSeconds)/qMax(1,total);
            qreal fraction=qMax(v.startPowerFraction,v.endPowerFraction);
            qreal h=area.height()*qBound(0.06,fraction,1.0);
            QRectF bar(x,area.bottom()-h,qMax(2.0,w-gap),h);
            p.setPen(Qt::NoPen);p.setBrush(colors[i%6]);p.drawRoundedRect(bar,5,5);
            if(w>35){p.setPen(QColor("#d2dbe8"));p.setFont(QFont("Sans Serif",8,QFont::DemiBold));p.drawText(QRectF(x,area.bottom()+5,w,16),Qt::AlignHCenter,QString::number(qRound(v.endPowerFraction*m_ftp))+" W");}
            x+=w;
        }
    }
private:
    Workout m_workout;
    int m_ftp=200;
};

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    connect(&m_engine,&WorkoutEngine::updated,this,&MainWindow::updateExecution);
    connect(&m_sensors,&SensorManager::telemetryChanged,&m_engine,&WorkoutEngine::setTelemetry);
    connect(&m_sensors,&SensorManager::telemetryChanged,this,&MainWindow::updateSensorReadouts);
    connect(&m_sensors,&SensorManager::devicesChanged,this,[this](const QStringList &devices){m_sensorDevices->clear();m_sensorDevices->addItems(devices);});
    connect(&m_sensors,&SensorManager::statusChanged,this,[this](const QString &status){m_sensorStatus->setText(status);});
    connect(&m_sensors, &SensorManager::antPlusDevicesChanged, this, [this](const QStringList &devices) {
        const int selected = m_antPlusDevices->currentIndex();
        m_antPlusDevices->clear();
        m_antPlusDevices->addItems(devices);
        if (selected >= 0 && selected < devices.size()) m_antPlusDevices->setCurrentIndex(selected);
    });
    connect(&m_engine,&WorkoutEngine::finished,this,[this]{
        m_startPauseButton->setText("Workout complete");m_startPauseButton->setEnabled(false);
        QMessageBox::information(this,"Workout complete","Workout finished.");
    });
    buildUi();refreshWorkouts();resize(1180,760);
}
void MainWindow::buildUi()
{
    setWindowTitle("Kinetiqo Trainer");
    setMinimumSize(980, 680);
    if (const auto logo = kinetiqoLogo(128); !logo.isNull()) setWindowIcon(QIcon(logo));

    setStyleSheet(R"(
        QMainWindow, QWidget {
            background: #101318;
            color: #e6eaf0;
            font-family: "Segoe UI", "Inter", sans-serif;
            font-size: 10pt;
        }
        QFrame#surfaceCard, QFrame#metricCard {
            background: #191e26;
            border: 1px solid #2b3340;
            border-radius: 16px;
        }
        QLabel { color: #e6eaf0; }
        QLabel#mutedLabel { color: #9aa6b5; }
        QLabel#eyebrow { color: #a6b1c0; font-size: 9pt; font-weight: 700; }
        QPushButton {
            background: #252c37; color: #e6eaf0;
            border: 1px solid #394454; border-radius: 10px;
            padding: 9px 14px; font-weight: 600;
        }
        QPushButton:hover { background: #303a49; border-color: #53647a; }
        QPushButton:pressed { background: #202733; }
        QPushButton:disabled { color: #687485; background: #1b2028; }
        QPushButton#primaryButton {
            background: #4169e1; color: #ffffff; border: 1px solid #5278ed;
            padding: 11px 18px;
        }
        QPushButton#primaryButton:hover { background: #5278ed; }
        QPushButton#flatButton { background: transparent; border: 0; color: #c4cedb; text-align: left; }
        QPushButton#flatButton:hover { background: #252c37; }
        QComboBox {
            background: #202733; color: #f1f5f9;
            border: 1px solid #465366; border-radius: 9px;
            padding: 8px 10px; min-height: 20px;
        }
        QComboBox:hover { border-color: #71839b; }
        QComboBox QAbstractItemView {
            background: #202733; color: #f1f5f9;
            border: 1px solid #465366; selection-background-color: #3456a8;
            selection-color: #ffffff; outline: 0;
        }
        QComboBox QAbstractItemView::item { min-height: 28px; padding: 5px 8px; }
        QTableWidget {
            background: #171c24; alternate-background-color: #1d2430;
            color: #e6eaf0; border: 1px solid #2b3340; border-radius: 14px;
            gridline-color: transparent; selection-background-color: #304777;
            selection-color: #ffffff; outline: 0;
        }
        QTableWidget::item { padding: 10px 12px; border: 0; border-bottom: 1px solid #29313d; }
        QHeaderView::section {
            background: #202733; color: #aeb9c8; border: 0;
            border-bottom: 1px solid #303a49; padding: 12px;
            font-size: 9pt; font-weight: 700;
        }
        QStatusBar { background: #151a21; color: #9aa6b5; border-top: 1px solid #2b3340; }
        QToolTip { background: #252c37; color: #f1f5f9; border: 1px solid #465366; }
    )");;

    m_pages = new QStackedWidget(this);
    auto *library = new QWidget(m_pages);
    library->setStyleSheet("background:#101318;");
    auto *layout = new QVBoxLayout(library);
    layout->setContentsMargins(30, 26, 30, 22);
    layout->setSpacing(18);

    // Brand header
    auto *header = new QHBoxLayout();
    header->setSpacing(12);
    auto *logoLabel = new QLabel(library);
    logoLabel->setFixedSize(48, 48);
    const auto logo = kinetiqoLogo(48);
    if (!logo.isNull()) logoLabel->setPixmap(logo);
    header->addWidget(logoLabel);

    auto *brand = new QVBoxLayout();
    brand->setSpacing(1);
    auto *brandTitle = new QLabel("Kinetiqo Trainer", library);
    brandTitle->setStyleSheet("font-size:22px;font-weight:800;color:#f1f5f9;");
    auto *brandSubtitle = new QLabel("Your indoor cycling workspace", library);
    brandSubtitle->setObjectName("mutedLabel");
    brand->addWidget(brandTitle);
    brand->addWidget(brandSubtitle);
    header->addLayout(brand);
    header->addStretch();

    auto *ftpButton = new QPushButton(QString("FTP   %1 W").arg(m_repository.ftp()), library);
    ftpButton->setToolTip("Change your Functional Threshold Power");
    connect(ftpButton, &QPushButton::clicked, this, [this, ftpButton] {
        editFtp();
        ftpButton->setText(QString("FTP   %1 W").arg(m_repository.ftp()));
    });
    header->addWidget(ftpButton);
    layout->addLayout(header);

    // Bluetooth is a separate, compact card instead of competing with workout actions.
    auto *sensorCard = new QFrame(library);
    sensorCard->setObjectName("surfaceCard");
    auto *sensorLayout = new QHBoxLayout(sensorCard);
    sensorLayout->setContentsMargins(18, 14, 18, 14);
    sensorLayout->setSpacing(10);
    auto *sensorText = new QVBoxLayout();
    sensorText->setSpacing(3);
    auto *sensorTitle = new QLabel("TRAINER & SENSORS", sensorCard);
    sensorTitle->setObjectName("eyebrow");
    m_sensorStatus = new QLabel(m_sensors.statusText(), sensorCard);
    m_sensorStatus->setObjectName("mutedLabel");
    sensorText->addWidget(sensorTitle);
    sensorText->addWidget(m_sensorStatus);
    sensorLayout->addLayout(sensorText, 1);

    auto *scanButton = new QPushButton("Scan Bluetooth", sensorCard);
    connect(scanButton, &QPushButton::clicked, &m_sensors, &SensorManager::startDiscovery);
    sensorLayout->addWidget(scanButton);
    m_sensorDevices = new QComboBox(sensorCard);
    m_sensorDevices->setMinimumWidth(210);
    m_sensorDevices->setCurrentIndex(-1);
    sensorLayout->addWidget(m_sensorDevices);
    auto *connectButton = new QPushButton("Connect", sensorCard);
    connect(connectButton, &QPushButton::clicked, this, [this] {
        if (!m_sensors.connectDevice(m_sensorDevices->currentIndex()))
            QMessageBox::information(this, "Bluetooth", "Scan for devices and select one first.");
    });
    sensorLayout->addWidget(connectButton);
    auto *disconnectButton = new QPushButton("Disconnect", sensorCard);
    connect(disconnectButton, &QPushButton::clicked, &m_sensors, &SensorManager::disconnectAll);
    sensorLayout->addWidget(disconnectButton);
    layout->addWidget(sensorCard);

    // ANT+ uses a USB receiver and has its own clearly branded discovery flow.
    auto *antCard = new QFrame(library);
    antCard->setObjectName("surfaceCard");
    auto *antLayout = new QHBoxLayout(antCard);
    antLayout->setContentsMargins(18, 12, 18, 12);
    antLayout->setSpacing(10);
    auto *antBadge = new QLabel("ANT+", antCard);
    antBadge->setAlignment(Qt::AlignCenter);
    antBadge->setStyleSheet("QLabel { color: #FFFFFF; background: #E87524; border-radius: 7px; padding: 6px 10px; font-weight: 800; letter-spacing: 1px; }");
    antLayout->addWidget(antBadge);
    auto *antDescription = new QLabel("USB receiver  ·  Power meters  ·  Heart rate  ·  FE-C", antCard);
    antDescription->setObjectName("mutedLabel");
    antLayout->addWidget(antDescription, 1);
    auto *keyButton = new QPushButton("Network key", antCard);
    connect(keyButton, &QPushButton::clicked, this, [this] {
        bool accepted = false;
        const QString key = QInputDialog::getText(this, "ANT+ network key",
            "Enter the 8-byte ANT+ network key (16 hexadecimal characters). It is stored locally.",
            QLineEdit::Password, QString(), &accepted);
        if (accepted && !key.trimmed().isEmpty()) m_sensors.configureAntPlusNetworkKey(key);
    });
    antLayout->addWidget(keyButton);
    auto *antScanButton = new QPushButton("Scan ANT+", antCard);
    connect(antScanButton, &QPushButton::clicked, this, [this] {
        if (!m_sensors.antPlusNetworkKeyConfigured()) {
            QMessageBox::information(this, "ANT+", "Configure your ANT+ network key first.");
            return;
        }
        m_sensors.startAntPlusDiscovery();
    });
    antLayout->addWidget(antScanButton);
    m_antPlusDevices = new QComboBox(antCard);
    m_antPlusDevices->setMinimumWidth(210);
    m_antPlusDevices->setCurrentIndex(-1);
    antLayout->addWidget(m_antPlusDevices);
    auto *antConnectButton = new QPushButton("Connect", antCard);
    connect(antConnectButton, &QPushButton::clicked, this, [this] {
        if (!m_sensors.connectAntPlusDevice(m_antPlusDevices->currentIndex()))
            QMessageBox::information(this, "ANT+", "Scan for ANT+ devices and select one first.");
    });
    antLayout->addWidget(antConnectButton);
    layout->addWidget(antCard);


    // Live sensor values remain visible in the library, not only during workouts.
    auto *readouts = new QHBoxLayout();
    readouts->setSpacing(10);
    auto addReadout = [&](const QString &caption, const QString &symbol, const QString &accent, QLabel **value) {
        auto *card = new QFrame(library);
        card->setObjectName("metricCard");
        auto *row = new QHBoxLayout(card);
        row->setContentsMargins(14, 9, 14, 9);
        row->setSpacing(10);
        auto *glyph = new QLabel(symbol, card);
        glyph->setStyleSheet(QString("font-size:22px;font-weight:800;color:%1;").arg(accent));
        auto *column = new QVBoxLayout();
        column->setSpacing(1);
        auto *label = new QLabel(caption, card);
        label->setObjectName("eyebrow");
        *value = new QLabel("—", card);
        (*value)->setStyleSheet("font-size:18px;font-weight:800;color:#f1f5f9;");
        column->addWidget(label);
        column->addWidget(*value);
        row->addWidget(glyph);
        row->addLayout(column, 1);
        readouts->addWidget(card, 1);
    };
    addReadout("HEART RATE", "♥", "#ff647c", &m_libraryHeartRate);
    addReadout("POWER", "⚡", "#f5bd4f", &m_libraryPower);
    addReadout("CADENCE", "↻", "#62c7a5", &m_libraryCadence);
    layout->addLayout(readouts);

    // Library actions
    auto *section = new QHBoxLayout();
    auto *sectionText = new QVBoxLayout();
    sectionText->setSpacing(2);
    auto *sectionTitle = new QLabel("Workout library", library);
    sectionTitle->setStyleSheet("font-size:19px;font-weight:750;color:#f1f5f9;");
    auto *sectionSubtitle = new QLabel("Choose a session or import a Zwift workout file.", library);
    sectionSubtitle->setObjectName("mutedLabel");
    sectionText->addWidget(sectionTitle);
    sectionText->addWidget(sectionSubtitle);
    section->addLayout(sectionText);
    section->addStretch();

    auto *refreshButton = new QPushButton("Refresh", library);
    connect(refreshButton, &QPushButton::clicked, this, &MainWindow::refreshWorkouts);
    section->addWidget(refreshButton);
    auto *importButton = new QPushButton("Import ZWO", library);
    importButton->setObjectName("primaryButton");
    connect(importButton, &QPushButton::clicked, this, &MainWindow::importZwo);
    section->addWidget(importButton);
    layout->addLayout(section);

    m_workoutTable = new QTableWidget(0, 3, library);
    m_workoutTable->setHorizontalHeaderLabels({"Workout", "Duration", "Intervals"});
    m_workoutTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_workoutTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_workoutTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_workoutTable->verticalHeader()->hide();
    m_workoutTable->setAlternatingRowColors(true);
    m_workoutTable->setShowGrid(false);
    m_workoutTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_workoutTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_workoutTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_workoutTable->setMinimumHeight(280);
    connect(m_workoutTable, &QTableWidget::cellDoubleClicked, this, [this](int, int) {
        openSelectedWorkout();
    });
    layout->addWidget(m_workoutTable, 1);

    auto *footer = new QHBoxLayout();
    m_statusLabel = new QLabel(library);
    m_statusLabel->setObjectName("mutedLabel");
    footer->addWidget(m_statusLabel);
    footer->addStretch();
    auto *openButton = new QPushButton("Open selected workout", library);
    openButton->setObjectName("primaryButton");
    connect(openButton, &QPushButton::clicked, this, &MainWindow::openSelectedWorkout);
    footer->addWidget(openButton);
    layout->addLayout(footer);
    m_pages->addWidget(library);

    // Workout execution
    auto *execution = new QWidget(m_pages);
    execution->setStyleSheet("background:#101318;");
    auto *root = new QHBoxLayout(execution);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(18);

    auto *sidebar = new QFrame(execution);
    sidebar->setObjectName("surfaceCard");
    sidebar->setFixedWidth(286);
    auto *side = new QVBoxLayout(sidebar);
    side->setContentsMargins(18, 18, 18, 18);
    side->setSpacing(12);
    auto *back = new QPushButton("←  Workout library", sidebar);
    back->setObjectName("flatButton");
    connect(back, &QPushButton::clicked, this, &MainWindow::showLibrary);
    side->addWidget(back);

    auto *sideTitle = new QLabel("WORKOUT PLAN", sidebar);
    sideTitle->setObjectName("eyebrow");
    side->addWidget(sideTitle);
    m_intervalTable = new QTableWidget(0, 2, sidebar);
    m_intervalTable->setHorizontalHeaderLabels({"Interval", "Time"});
    m_intervalTable->horizontalHeader()->hide();
    m_intervalTable->verticalHeader()->hide();
    m_intervalTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_intervalTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_intervalTable->setShowGrid(false);
    m_intervalTable->setFocusPolicy(Qt::NoFocus);
    m_intervalTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_intervalTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_intervalTable->setStyleSheet(
        "QTableWidget{background:transparent;border:0;border-radius:0;}"
        "QTableWidget::item{border:0;padding:8px 6px;font-size:9pt;font-weight:600;}"
    );
    side->addWidget(m_intervalTable, 1);

    m_executionFtpLabel = new QLabel(QString("Your FTP   %1 W").arg(m_repository.ftp()), sidebar);
    m_executionFtpLabel->setStyleSheet("font-size:11pt;font-weight:700;color:#d6deea;padding-top:10px;");
    side->addWidget(m_executionFtpLabel);
    root->addWidget(sidebar);

    auto *main = new QWidget(execution);
    auto *body = new QVBoxLayout(main);
    body->setContentsMargins(8, 8, 8, 8);
    body->setSpacing(14);

    auto *top = new QHBoxLayout();
    auto *titleBox = new QVBoxLayout();
    titleBox->setSpacing(3);
    m_intervalName = new QLabel("Workout", main);
    m_intervalName->setStyleSheet("font-size:25px;font-weight:800;color:#f1f5f9;");
    titleBox->addWidget(m_intervalName);
    m_totalCountdown = new QLabel("IF —     TSS —     Duration —", main);
    m_totalCountdown->setObjectName("mutedLabel");
    titleBox->addWidget(m_totalCountdown);
    top->addLayout(titleBox);
    top->addStretch();
    auto *sensorBadge = new QLabel("WORKOUT SESSION", main);
    sensorBadge->setStyleSheet(
        "background:#25385e;color:#a9c2ff;border-radius:12px;"
        "padding:9px 12px;font-size:9pt;font-weight:800;"
    );
    top->addWidget(sensorBadge);
    body->addLayout(top);

    auto *chartCard = new QFrame(main);
    chartCard->setObjectName("surfaceCard");
    auto *chartLayout = new QVBoxLayout(chartCard);
    chartLayout->setContentsMargins(14, 12, 14, 12);
    m_workoutChart = new WorkoutProfileWidget(chartCard);
    chartLayout->addWidget(m_workoutChart);
    body->addWidget(chartCard, 1);

    auto *metrics = new QHBoxLayout();
    metrics->setSpacing(10);
    auto addMetric = [&](const QString &name, QLabel **value) {
        auto *card = new QFrame(main);
        card->setObjectName("metricCard");
        auto *box = new QVBoxLayout(card);
        box->setContentsMargins(14, 12, 14, 12);
        box->setSpacing(6);
        auto *label = new QLabel(name, card);
        label->setObjectName("eyebrow");
        *value = new QLabel("—", card);
        (*value)->setStyleSheet("font-size:22px;font-weight:800;color:#182230;");
        box->addWidget(label);
        box->addWidget(*value);
        metrics->addWidget(card, 1);
    };
    addMetric("INTERVAL LEFT", &m_intervalCountdown);
    addMetric("TARGET POWER", &m_targetPower);
    addMetric("POWER", &m_currentPower);
    addMetric("CADENCE", &m_cadence);
    addMetric("HEART RATE", &m_heartRate);
    body->addLayout(metrics);

    auto *controls = new QHBoxLayout();
    m_startPauseButton = new QPushButton("▶  Start workout", main);
    m_startPauseButton->setObjectName("primaryButton");
    m_startPauseButton->setStyleSheet(
        "QPushButton#primaryButton{font-size:11pt;padding:12px 22px;border-radius:12px;}"
    );
    connect(m_startPauseButton, &QPushButton::clicked, this, [this] {
        const auto snapshot = m_engine.snapshot();
        if (snapshot.state == WorkoutSnapshot::State::Running) {
            m_engine.pause();
            m_startPauseButton->setText("▶  Resume");
        } else if (snapshot.state == WorkoutSnapshot::State::Paused) {
            m_engine.resume();
            m_startPauseButton->setText("Ⅱ  Pause");
        } else {
            m_engine.start();
            m_startPauseButton->setText("Ⅱ  Pause");
        }
    });
    controls->addWidget(m_startPauseButton);
    auto *stop = new QPushButton("Stop", main);
    connect(stop, &QPushButton::clicked, this, [this] {
        m_engine.stop();
        m_startPauseButton->setText("▶  Start workout");
        m_startPauseButton->setEnabled(true);
    });
    controls->addWidget(stop);
    controls->addStretch();
    auto *status = new QLabel("Power targets are calculated from your configured FTP.", main);
    status->setObjectName("mutedLabel");
    controls->addWidget(status);
    body->addLayout(controls);

    root->addWidget(main, 1);
    m_pages->addWidget(execution);
    setCentralWidget(m_pages);
    statusBar()->showMessage("Workout data is stored locally on this device.");
}
void MainWindow::refreshWorkouts()
{
    m_workoutTable->setRowCount(0);QString error;const auto items=m_repository.workouts(&error);
    if(!error.isEmpty()){QMessageBox::critical(this,"Database error",error);return;}
    for(const auto &w:items){const int row=m_workoutTable->rowCount();m_workoutTable->insertRow(row);auto *name=new QTableWidgetItem(w.name);name->setData(Qt::UserRole,w.id);m_workoutTable->setItem(row,0,name);m_workoutTable->setItem(row,1,new QTableWidgetItem(clockText(w.durationSeconds)));m_workoutTable->setItem(row,2,new QTableWidgetItem(QString::number(w.intervals.size())));m_workoutTable->setRowHeight(row,50);}
    if (items.isEmpty())
        m_statusLabel->setText("No workouts yet — import a .zwo file to get started.");
    else
        m_statusLabel->setText(QString("%1 workout%2 in your library")
            .arg(items.size()).arg(items.size() == 1 ? "" : "s"));
}
void MainWindow::importZwo()
{
    const QString path=QFileDialog::getOpenFileName(this,"Import workout",{},"Zwift workouts (*.zwo)");if(path.isEmpty())return;
    Workout workout;QString error;if(!ZwoImporter::readFile(path,&workout,&error)){QMessageBox::warning(this,"Import failed",error);return;}
    if(!m_repository.addWorkout(workout,&error)){QMessageBox::critical(this,"Database error",error);return;}refreshWorkouts();
}
void MainWindow::editFtp()
{
    bool accepted=false;const int value=QInputDialog::getInt(this,"Functional Threshold Power","FTP in watts:",m_repository.ftp(),50,1000,1,&accepted);if(!accepted)return;
    QString error;
    if(!m_repository.setFtp(value,&error)) {
        QMessageBox::critical(this,"Could not save FTP",error);
        return;
    }
    if (m_executionFtpLabel)
        m_executionFtpLabel->setText(QString("Your FTP   %1 W").arg(m_repository.ftp()));
}
void MainWindow::openSelectedWorkout()
{
    const int row=m_workoutTable->currentRow();if(row<0){QMessageBox::information(this,"Select workout","Select a workout first.");return;}
    const qint64 id=m_workoutTable->item(row,0)->data(Qt::UserRole).toLongLong();Workout workout;QString error;
    if(!m_repository.workoutById(id,&workout,&error)){QMessageBox::critical(this,"Workout error",error);return;}
    if(workout.intervals.isEmpty()){QMessageBox::warning(this,"No intervals","This workout has no executable interval data.");return;}
    m_displayWorkout=workout;m_engine.loadWorkout(workout,m_repository.ftp());
    static_cast<WorkoutProfileWidget*>(m_workoutChart)->setWorkout(workout,m_repository.ftp());
    m_intervalTable->setRowCount(0);const QColor colors[]={QColor("#dfe6f0"),QColor("#cfeaf2"),QColor("#d8f0e5"),QColor("#fff0cc"),QColor("#fbe1d8"),QColor("#e2e8fb")};
    for(int i=0;i<workout.intervals.size();++i){const auto &v=workout.intervals.at(i);m_intervalTable->insertRow(i);
        auto *name=new QTableWidgetItem(v.name.isEmpty()?QString("%1 W").arg(qRound(v.endPowerFraction*m_repository.ftp())):v.name);
        auto *duration=new QTableWidgetItem(clockText(v.durationSeconds));name->setBackground(colors[i%6]);duration->setBackground(colors[i%6]);name->setForeground(QColor("#e1e8f0"));duration->setForeground(QColor("#1f2c42"));m_intervalTable->setItem(i,0,name);m_intervalTable->setItem(i,1,duration);m_intervalTable->setRowHeight(i,36);
    }
    m_startPauseButton->setText("▶  Start workout");m_startPauseButton->setEnabled(true);m_pages->setCurrentIndex(1);updateExecution(m_engine.snapshot());
}
void MainWindow::showLibrary(){m_engine.stop();m_pages->setCurrentIndex(0);}
void MainWindow::updateSensorReadouts(const WorkoutTelemetry &telemetry)
{
    if (m_libraryHeartRate)
        m_libraryHeartRate->setText(telemetry.heartRateAvailable
            ? QString("%1 bpm").arg(telemetry.heartRateBpm) : QStringLiteral("—"));
    if (m_libraryPower)
        m_libraryPower->setText(telemetry.powerAvailable
            ? QString("%1 W").arg(qRound(telemetry.powerWatts)) : QStringLiteral("—"));
    if (m_libraryCadence)
        m_libraryCadence->setText(telemetry.cadenceAvailable
            ? QString("%1 rpm").arg(telemetry.cadenceRpm) : QStringLiteral("—"));
}

void MainWindow::updateExecution(const WorkoutSnapshot &s)
{
    if(s.intervalIndex>=0){m_intervalName->setText(m_displayWorkout.name);m_intervalCountdown->setText(clockText(s.intervalRemainingSeconds));
        m_totalCountdown->setText(QString("IF —     TSS —     %1 / %2").arg(clockText(s.elapsedSeconds),clockText(m_displayWorkout.durationSeconds)));
        m_targetPower->setText(QString::number(qRound(s.targetPowerWatts))+" W");
        for(int r=0;r<m_intervalTable->rowCount();++r){const QColor base=QColor(r%6==0?"#dfe6f0":r%6==1?"#cfeaf2":r%6==2?"#d8f0e5":r%6==3?"#fff0cc":r%6==4?"#fbe1d8":"#e2e8fb");m_intervalTable->item(r,0)->setBackground(r==s.intervalIndex?base.darker(112):base);m_intervalTable->item(r,1)->setBackground(r==s.intervalIndex?base.darker(112):base);}
    }
    m_currentPower->setText(s.telemetry.powerAvailable?QString::number(qRound(s.telemetry.powerWatts))+" W":"—");
    m_cadence->setText(s.telemetry.cadenceAvailable?QString::number(s.telemetry.cadenceRpm)+" rpm":"—");
    m_heartRate->setText(s.telemetry.heartRateAvailable?QString::number(s.telemetry.heartRateBpm)+" bpm":"—");
}
