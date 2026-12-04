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
#include <QImage>
#include <QPainter>
#include <QPaintEvent>
#include <QRadialGradient>
#include <QShowEvent>
#include <QHideEvent>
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
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QListWidget>
#include <QSettings>
#include <QSpinBox>
#include <QStyle>
#include <QFont>
#include <QApplication>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QScrollArea>
#include <QGroupBox>
#include <algorithm>
#include <cmath>
#include <functional>
#include <QSet>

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

static QPixmap tintedIconPixmap(const QString &resourcePath, const QSize &size, const QColor &tint = QColor())
{
    QPixmap source(resourcePath);
    if (source.isNull()) return {};
    QPixmap scaled = source.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!tint.isValid()) return scaled;

    QPixmap colored(scaled.size());
    colored.fill(Qt::transparent);
    QPainter painter(&colored);
    painter.drawPixmap(0, 0, scaled);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(colored.rect(), tint);
    return colored;
}

class SignalBarsWidget final : public QWidget {
public:
    explicit SignalBarsWidget(int bars = 4, int targetHeight = 18, QWidget *parent = nullptr)
        : QWidget(parent), m_bars(qBound(0, bars, 4))
    {
        const int h = qMax(16, targetHeight);
        const int w = qMax(24, qRound(h * 1.45));
        setFixedSize(w, h);
        setAttribute(Qt::WA_TranslucentBackground);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal ratios[4] = {0.35, 0.55, 0.78, 1.0};
        const qreal step = width() / 4.0;
        const qreal barWidth = qMax(3.0, step * 0.55);
        const qreal radius = barWidth / 2.0;
        for (int i = 0; i < 4; ++i) {
            const qreal h = qMax(4.0, height() * ratios[i]);
            const qreal x = i * step + (step - barWidth) / 2.0;
            const QRectF bar(x, height() - h, barWidth, h);
            painter.setPen(Qt::NoPen);
            painter.setBrush(i < m_bars ? QColor("#eab308") : QColor("#333333"));
            painter.drawRoundedRect(bar, radius, radius);
        }
    }

private:
    int m_bars = 4;
};

class AmbientDialog : public QDialog {
public:
    explicit AmbientDialog(QWidget *parent = nullptr)
        : QDialog(parent), m_buffer(240, 135, QImage::Format_RGB32)
    {
        setAttribute(Qt::WA_OpaquePaintEvent);
        m_timer.setInterval(66); // ~15 FPS calm drift for minimal CPU/GPU usage
        connect(&m_timer, &QTimer::timeout, this, [this] {
            m_phase += 0.012;
            renderFrame();
            update();
        });
        renderFrame();
    }

protected:
    void showEvent(QShowEvent *event) override
    {
        QDialog::showEvent(event);
        renderFrame();
        m_timer.start();
    }

    void hideEvent(QHideEvent *event) override
    {
        m_timer.stop();
        QDialog::hideEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(rect(), m_buffer);
    }

private:
    void renderFrame()
    {
        m_buffer.fill(QColor(0, 0, 0));
        QPainter painter(&m_buffer);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const qreal w = m_buffer.width();
        const qreal h = m_buffer.height();

        struct BlobSpec {
            qreal cxBase, cyBase, ax, ay, fx, fy, phaseOffset, radiusScale;
            QColor color;
        };
        const BlobSpec blobs[3] = {
            {0.28, 0.34, 0.22, 0.18, 0.70, 0.50, 0.0, 0.72, QColor(32, 92, 196, 96)},
            {0.72, 0.42, 0.20, 0.22, 0.55, 0.80, 2.1, 0.68, QColor(18, 138, 150, 84)},
            {0.48, 0.74, 0.24, 0.16, 0.45, 0.65, 4.2, 0.66, QColor(42, 132, 102, 74)}
        };
        for (const auto &b : blobs) {
            const qreal cx = w * (b.cxBase + b.ax * std::sin(m_phase * b.fx + b.phaseOffset));
            const qreal cy = h * (b.cyBase + b.ay * std::cos(m_phase * b.fy + b.phaseOffset));
            const qreal r = qMax(w, h) * b.radiusScale;
            QRadialGradient grad(cx, cy, r);
            QColor mid = b.color;
            mid.setAlpha(qRound(b.color.alpha() * 0.42));
            QColor edge = b.color;
            edge.setAlpha(0);
            grad.setColorAt(0.0, b.color);
            grad.setColorAt(0.45, mid);
            grad.setColorAt(1.0, edge);
            painter.setPen(Qt::NoPen);
            painter.setBrush(grad);
            painter.drawEllipse(QPointF(cx, cy), r, r);
        }
    }

    QImage m_buffer;
    QTimer m_timer;
    qreal m_phase = 0.0;
};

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
    buildUi();refreshWorkouts();
}
void MainWindow::buildUi()
{
    setWindowTitle("Kinetiqo Trainer");
    setMinimumSize(1024, 720);
    if (const auto logo = kinetiqoLogo(128); !logo.isNull()) setWindowIcon(QIcon(logo));

    setStyleSheet(R"(
        QMainWindow, QWidget {
            background: #101318;
            color: #e6eaf0;
            font-family: Arial, "Segoe UI", sans-serif;
            font-size: 13pt;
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
    brandTitle->setStyleSheet("font-size:30px;font-weight:800;color:#f1f5f9;");
    auto *brandSubtitle = new QLabel("Your indoor cycling workspace", library);
    brandSubtitle->setObjectName("mutedLabel");
    brand->addWidget(brandTitle);
    brand->addWidget(brandSubtitle);
    header->addLayout(brand);
    header->addStretch();

    auto makeHeaderAction = [this, library, header](const QString &glyph, const QString &tip, const std::function<void()> &action) {
        auto *button = new QPushButton(glyph, library);
        button->setToolTip(tip);
        button->setFixedSize(62, 62);
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet("QPushButton{font-family:Arial;font-size:30px;font-weight:600;background:#171c24;color:#e8f0ff;border:1px solid #354153;border-radius:18px;padding:2px;} QPushButton:hover{background:#202a38;border:1px solid #65d8ff;color:#65d8ff;}");
        connect(button, &QPushButton::clicked, this, action);
        header->addWidget(button);
    };
    makeHeaderAction("●", "User profile", [this] { openProfile(); });
    makeHeaderAction("⌘", "Device setup", [this] { openDeviceSetup(); });
    makeHeaderAction("⏻", "Quit Kinetiqo Trainer", [this] { confirmQuit(); });
    layout->addLayout(header);

    // Hidden compatibility models are retained for SensorManager's existing discovery signals.
    m_sensorStatus = new QLabel(m_sensors.statusText(), library);
    m_sensorDevices = new QComboBox(library);
    m_antPlusDevices = new QComboBox(library);
    m_sensorStatus->hide();
    m_sensorDevices->hide();
    m_antPlusDevices->hide();

    auto *deviceHint = new QLabel("Sensors are managed from Device setup  ·  automatic reconnect is enabled for remembered devices", library);
    deviceHint->setObjectName("mutedLabel");
    deviceHint->setStyleSheet("font-size:13pt;color:#8f9caf;padding:5px 2px;");
    layout->addWidget(deviceHint);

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
    sectionTitle->setStyleSheet("font-size:25px;font-weight:750;color:#f1f5f9;");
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
    auto addExecutionAction = [this, main, top](const QString &glyph, const QString &tip, const std::function<void()> &action) {
        auto *button = new QPushButton(glyph, main);
        button->setToolTip(tip);
        button->setFixedSize(54,54);
        button->setStyleSheet("QPushButton{font-family:Arial;font-size:26px;background:#171c24;color:#e8f0ff;border:1px solid #354153;border-radius:16px;padding:2px;} QPushButton:hover{border:1px solid #65d8ff;color:#65d8ff;}");
        connect(button,&QPushButton::clicked,this,action);
        top->addWidget(button);
    };
    addExecutionAction("●","User profile",[this]{openProfile();});
    addExecutionAction("⌘","Device setup",[this]{openDeviceSetup();});
    addExecutionAction("⏻","Quit Kinetiqo Trainer",[this]{confirmQuit();});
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
        (*value)->setStyleSheet("font-size:30px;font-weight:800;color:#f1f5f9;");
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

static QColor heartRateZoneColor(int bpm)
{
    QSettings settings;
    const int maximum = qBound(100, settings.value("profile/maxHeartRate", 188).toInt(), 240);
    const QList<int> defaults{57, 60, 70, 80, 90, 100};
    const QVariantList stored = settings.value("profile/hrZonePercentages").toList();
    QList<int> bounds;
    for (int i = 0; i < 6; ++i)
        bounds.append(i < stored.size() ? stored.at(i).toInt() : defaults.at(i));
    const double percent = maximum > 0 ? 100.0 * bpm / maximum : 0.0;
    if (percent < bounds.at(1)) return QColor("#38a8ff"); // Zone 1 — blue
    if (percent < bounds.at(2)) return QColor("#35d07f"); // Zone 2 — green
    if (percent < bounds.at(3)) return QColor("#f2d34f"); // Zone 3 — yellow
    if (percent < bounds.at(4)) return QColor("#ff963b"); // Zone 4 — orange
    return QColor("#ff4f5e");                            // Zone 5 — red
}

void MainWindow::confirmQuit()
{
    QDialog dialog(this);
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setAttribute(Qt::WA_TranslucentBackground);
    dialog.setModal(true);
    dialog.setStyleSheet("QDialog{background:rgba(0,0,0,190);} QLabel{color:#f3f6fc;}");
    auto *root = new QVBoxLayout(&dialog);
    root->setContentsMargins(24,24,24,24);
    root->addStretch();
    auto *panel = new QFrame(&dialog);
    panel->setObjectName("quitPanel");
    panel->setStyleSheet("QFrame#quitPanel{background:#080a0f;border:1px solid #39485c;border-radius:28px;}");
    panel->setMaximumWidth(560);
    auto *box = new QVBoxLayout(panel);
    box->setContentsMargins(44,38,44,38);
    box->setSpacing(22);
    auto *title = new QLabel("Are you sure you want to quit?", panel);
    title->setAlignment(Qt::AlignCenter);
    title->setStyleSheet("font-size:27px;font-weight:800;");
    box->addWidget(title);
    auto *actions = new QHBoxLayout();
    auto *yes = new QPushButton("⏻\\nYES", panel);
    auto *no = new QPushButton("✕\\nNO", panel);
    for (auto *button : {yes,no}) {
        button->setMinimumSize(150,112);
        button->setStyleSheet("QPushButton{font-size:23px;font-weight:800;background:#171d27;border:1px solid #39485c;border-radius:20px;padding:15px;} QPushButton:hover{border:1px solid #65d8ff;background:#202b39;}");
    }
    yes->setStyleSheet(yes->styleSheet()+"QPushButton{color:#ff6878;}");
    no->setStyleSheet(no->styleSheet()+"QPushButton{color:#66d7a4;}");
    actions->addWidget(yes);
    actions->addWidget(no);
    box->addLayout(actions);
    root->addWidget(panel,0,Qt::AlignHCenter);
    root->addStretch();
    connect(yes,&QPushButton::clicked,&dialog,&QDialog::accept);
    connect(no,&QPushButton::clicked,&dialog,&QDialog::reject);
    dialog.resize(size());
    dialog.exec();
    if (dialog.result()==QDialog::Accepted) QApplication::quit();
}

void MainWindow::openProfile()
{
    QSettings settings;
    QDialog dialog(this);
    dialog.setWindowTitle("User profile");
    dialog.setMinimumWidth(760);
    dialog.setStyleSheet("QDialog{background:#080a0f;color:#f3f6fc;} QLabel{color:#eaf0fa;} QLineEdit,QSpinBox{background:#151b25;color:#fff;border:1px solid #39485c;border-radius:10px;padding:10px;font-size:15px;min-height:24px;} QTableWidget{background:#111720;color:#f3f6fc;gridline-color:#283342;border:1px solid #344255;border-radius:12px;} QHeaderView::section{background:#202a37;color:#d9e4f2;padding:10px;border:0;font-weight:700;} QPushButton{background:#202a37;color:#f3f6fc;border:1px solid #39485c;border-radius:10px;padding:12px 20px;font-weight:700;} QPushButton#saveButton{background:#245d4a;border-color:#42c98a;}");
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(32,28,32,28);
    layout->setSpacing(18);
    auto *title = new QLabel("USER PROFILE", &dialog);
    title->setStyleSheet("font-size:25px;font-weight:800;letter-spacing:2px;color:#65d8ff;");
    layout->addWidget(title);
    auto *form = new QFormLayout();
    form->setHorizontalSpacing(22);
    form->setVerticalSpacing(12);
    auto *name = new QLineEdit(settings.value("profile/name").toString(),&dialog);
    auto *ftp = new QSpinBox(&dialog); ftp->setRange(50,1000); ftp->setValue(m_repository.ftp()); ftp->setSuffix(" W");
    auto *height = new QSpinBox(&dialog); height->setRange(100,230); height->setValue(settings.value("profile/heightCm",182).toInt()); height->setSuffix(" cm");
    auto *weight = new QSpinBox(&dialog); weight->setRange(30,250); weight->setValue(settings.value("profile/weightKg",82).toInt()); weight->setSuffix(" kg");
    auto *maxHr = new QSpinBox(&dialog); maxHr->setRange(100,240); maxHr->setValue(settings.value("profile/maxHeartRate",188).toInt()); maxHr->setSuffix(" bpm");
    form->addRow("Name",name); form->addRow("FTP",ftp); form->addRow("Height",height); form->addRow("Weight",weight); form->addRow("Maximum HR",maxHr);
    layout->addLayout(form);
    auto *zoneTitle = new QLabel("HEART RATE ZONES",&dialog);
    zoneTitle->setStyleSheet("font-size:19px;font-weight:800;color:#65d8ff;padding-top:8px;");
    layout->addWidget(zoneTitle);
    auto *zones = new QTableWidget(6,3,&dialog);
    zones->setHorizontalHeaderLabels({"Boundary","% of max HR","Calculated BPM"});
    zones->verticalHeader()->hide();
    zones->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    zones->setMinimumHeight(300);
    zones->setEditTriggers(QAbstractItemView::NoEditTriggers);
    const QStringList labels={"Zone 1 start","Zone 2 start","Zone 3 start","Zone 4 start","Zone 5 start","Maximum HR"};
    const QList<int> defaults{57,60,70,80,90,100};
    const QVariantList saved=settings.value("profile/hrZonePercentages").toList();
    QList<QSpinBox*> percentages;
    auto recalculate=[&] {
        for(int row=0;row<6;++row) {
            const int percent=percentages.at(row)->value();
            auto *value=new QTableWidgetItem(QString::number(qRound(maxHr->value()*percent/100.0))+" bpm");
            value->setTextAlignment(Qt::AlignCenter);
            value->setForeground(QColor("#65d8ff"));
            zones->setItem(row,2,value);
        }
    };
    for(int row=0;row<6;++row) {
        auto *label=new QTableWidgetItem(labels.at(row)); label->setFlags(label->flags() & ~Qt::ItemIsEditable); zones->setItem(row,0,label);
        auto *percent=new QSpinBox(zones); percent->setRange(1,100); percent->setSuffix(" %");
        percent->setValue(row<saved.size()?saved.at(row).toInt():defaults.at(row));
        zones->setCellWidget(row,1,percent); percentages.append(percent);
        connect(percent,qOverload<int>(&QSpinBox::valueChanged),&dialog,[&]{recalculate();});
    }
    connect(maxHr,qOverload<int>(&QSpinBox::valueChanged),&dialog,[&]{recalculate();});
    recalculate();
    layout->addWidget(zones);
    auto *note=new QLabel("Zone boundaries follow the editable percentages. BPM values update immediately when maximum HR or a percentage changes.",&dialog);
    note->setWordWrap(true); note->setStyleSheet("color:#92a2b7;font-size:13px;");
    layout->addWidget(note);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel,&dialog);
    buttons->button(QDialogButtonBox::Save)->setObjectName("saveButton");
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        bool valid=percentages.last()->value()==100;
        for(int i=1;i<6;++i) valid=valid && percentages.at(i)->value()>percentages.at(i-1)->value();
        if(!valid) {
            QMessageBox::warning(&dialog,"Invalid HR zones","Percentages must increase from Zone 1 to 100% maximum HR.");
            return;
        }
        QString error;
        if(!m_repository.setFtp(ftp->value(),&error)) {
            QMessageBox::critical(&dialog,"Could not save FTP",error); return;
        }
        settings.setValue("profile/name",name->text().trimmed());
        settings.setValue("profile/heightCm",height->value());
        settings.setValue("profile/weightKg",weight->value());
        settings.setValue("profile/maxHeartRate",maxHr->value());
        QVariantList values; for(auto *percent:percentages) values.append(percent->value());
        settings.setValue("profile/hrZonePercentages",values);
        if(m_executionFtpLabel) m_executionFtpLabel->setText(QString("Your FTP   %1 W").arg(m_repository.ftp()));
        dialog.accept();
    });
    dialog.exec();
}

void MainWindow::openDeviceSetup()
{
    AmbientDialog dialog(this);
    dialog.setWindowTitle("Device setup");
    dialog.setModal(true);
    dialog.setStyleSheet("QLabel{color:#f3f6fc;background:transparent;} QPushButton{background:rgba(21,28,39,215);color:#edf4ff;border:1px solid #354357;border-radius:16px;padding:14px;font-weight:700;} QPushButton:hover{border:1px solid #65d8ff;background:rgba(32,43,57,230);} QListWidget{background:#111720;color:#edf4ff;border:1px solid #344255;border-radius:12px;} QListWidget::item{padding:12px;border-bottom:1px solid #273344;} QListWidget::item:selected{background:#25405a;}");
    dialog.setWindowState(Qt::WindowFullScreen);
    auto *root=new QVBoxLayout(&dialog); root->setContentsMargins(36,28,36,28); root->setSpacing(20);
    auto *header=new QHBoxLayout();
    auto *heading=new QLabel("DEVICE SETUP",&dialog); heading->setStyleSheet("font-size:30px;font-weight:800;color:#65d8ff;letter-spacing:2px;");
    header->addWidget(heading); header->addStretch();
    auto *scan=new QPushButton("↻   Scan devices",&dialog);
    auto *key=new QPushButton("ANT+ network key",&dialog);
    auto *close=new QPushButton("←   Back",&dialog);
    header->addWidget(scan); header->addWidget(key); header->addWidget(close); root->addLayout(header);
    auto *status=new QLabel("Remembered sensors will be reconnected automatically when found.",&dialog);
    status->setStyleSheet("font-size:16px;color:#9babc0;"); root->addWidget(status);
    auto *grid=new QGridLayout(); grid->setSpacing(18);
    const QString roles[]={"Heart rate","Cadence","Power meter","Trainer"};
    const QString glyphs[]={"♥","↻","ϟ","🚴"};
    const QString keys[]={"heartRate","cadence","power","trainer"};
    const QString accents[]={"#ff647c","#65d8ff","#f5c451","#7ee0aa"};
    QLabel *valueLabels[4]{};
    QLabel *stateLabels[4]{};
    QPushButton *cards[4]{};
    for(int i=0;i<4;++i) {
        auto *card=new QPushButton(&dialog); card->setMinimumHeight(210);
        card->setStyleSheet(QString("QPushButton{background:#111720;border:2px solid #354357;border-radius:24px;text-align:left;padding:22px;} QPushButton:hover{border:2px solid %1;}").arg(accents[i]));
        auto *cardLayout=new QVBoxLayout(card); cardLayout->setSpacing(8);
        auto *glyphLabel=new QLabel(glyphs[i],card); glyphLabel->setStyleSheet(QString("font-size:42px;color:%1;").arg(accents[i]));
        auto *nameLabel=new QLabel(roles[i].toUpper(),card); nameLabel->setStyleSheet("font-size:18px;font-weight:800;letter-spacing:1px;");
        valueLabels[i]=new QLabel("Not connected",card); valueLabels[i]->setStyleSheet("font-size:24px;font-weight:800;color:#718096;");
        stateLabels[i]=new QLabel("Tap to choose a device",card); stateLabels[i]->setStyleSheet("font-size:14px;color:#91a0b5;");
        cardLayout->addWidget(glyphLabel); cardLayout->addWidget(nameLabel); cardLayout->addWidget(valueLabels[i]); cardLayout->addWidget(stateLabels[i]); cardLayout->addStretch();
        grid->addWidget(card,i/2,i%2); cards[i]=card;
    }
    root->addLayout(grid,1);
    auto *connecting=new QHBoxLayout();
    auto *spinner=new QLabel("K",&dialog); spinner->setStyleSheet("font-size:28px;font-weight:900;color:#65d8ff;");
    auto *connectingText=new QLabel("",&dialog); connectingText->setStyleSheet("font-size:17px;color:#d9e6f5;");
    auto *cancel=new QPushButton("Cancel connection",&dialog); cancel->hide();
    connecting->addWidget(spinner); connecting->addWidget(connectingText,1); connecting->addWidget(cancel); root->addLayout(connecting);
    auto *timer=new QTimer(&dialog); timer->setInterval(160);
    const QString frames[]={"K","К","Ҡ","Ҝ"};
    int frame=0;
    connect(timer,&QTimer::timeout,&dialog,[&]{spinner->setText(frames[(frame++)%4]);});
    QTimer *connectionTimeout=new QTimer(&dialog); connectionTimeout->setSingleShot(true);
    QString pendingRole;
    QSet<QString> autoTried;
    bool connected=false;
    auto setPending=[&](const QString &role,const QString &device){
        pendingRole=role; connected=false;
        connectingText->setText("Connecting to "+device+"…");
        cancel->show(); timer->start(); connectionTimeout->start(20000);
    };
    auto clearPending=[&]{
        timer->stop(); connectionTimeout->stop(); cancel->hide(); connectingText->clear(); pendingRole.clear();
    };
    auto refreshValues=[&](const WorkoutTelemetry &t){
        const bool available[]={t.heartRateAvailable,t.cadenceAvailable,t.powerAvailable,t.powerAvailable};
        const QString values[]={t.heartRateAvailable?QString::number(t.heartRateBpm)+" bpm":"Not connected",
                                t.cadenceAvailable?QString::number(t.cadenceRpm)+" rpm":"Not connected",
                                t.powerAvailable?QString::number(qRound(t.powerWatts))+" W":"Not connected",
                                t.powerAvailable?QString::number(qRound(t.powerWatts))+" W":"Not connected"};
        for(int i=0;i<4;++i){
            valueLabels[i]->setText(values[i]);
            valueLabels[i]->setStyleSheet(QString("font-size:24px;font-weight:800;color:%1;").arg(available[i]?accents[i]:"#718096"));
            cards[i]->setStyleSheet(QString("QPushButton{background:#111720;border:2px solid %1;border-radius:24px;text-align:left;padding:22px;}").arg(available[i]?accents[i]:"#354357"));
            stateLabels[i]->setText(available[i]?"CONNECTED  ·  live data":"Tap to choose a device");
        }
        if(!pendingRole.isEmpty()) {
            int roleIndex=QStringList{"heartRate","cadence","power","trainer"}.indexOf(pendingRole);
            if(roleIndex>=0 && available[roleIndex]) { connected=true; clearPending(); }
        }
    };
    connect(&m_sensors,&SensorManager::telemetryChanged,&dialog,refreshValues);
    connect(&m_sensors,&SensorManager::statusChanged,&dialog,[&](const QString &s){
        status->setText(s);
        if(s.contains("disconnected",Qt::CaseInsensitive)) {
            for(int i=0;i<4;++i) {
                const QString remembered=QSettings().value("devices/"+keys[i]).toString();
                if(!remembered.isEmpty()) stateLabels[i]->setText("Reconnecting to "+remembered+"…");
            }
            QTimer::singleShot(1200,&dialog,[&]{m_sensors.startDiscovery();});
        }
        if(!pendingRole.isEmpty() && (s.contains("error",Qt::CaseInsensitive) || s.contains("no supported",Qt::CaseInsensitive))) {
            stateLabels[QStringList{"heartRate","cadence","power","trainer"}.indexOf(pendingRole)]->setText("Connection failed");
            clearPending();
        }
        if(!pendingRole.isEmpty() && (s.contains("Subscribed to",Qt::CaseInsensitive) || s.contains("ANT+ sensor connected",Qt::CaseInsensitive))) {
            connected=true; clearPending();
        }
    });
    connect(&m_sensors,&SensorManager::devicesChanged,&dialog,[&](const QStringList &devices){
        for(int i=0;i<4;++i) {
            const QString saved=QSettings().value("devices/"+keys[i]).toString();
            if(saved.isEmpty() || autoTried.contains(keys[i])) continue;
            for(int index=0;index<devices.size();++index) if(devices.at(index).contains(saved,Qt::CaseInsensitive)) {
                autoTried.insert(keys[i]); setPending(keys[i],saved); m_sensors.connectDevice(index); break;
            }
        }
    });
    connect(&m_sensors,&SensorManager::antPlusDevicesChanged,&dialog,[&](const QStringList &devices){
        for(int i=0;i<4;++i) {
            const QString saved=QSettings().value("devices/"+keys[i]).toString();
            if(saved.isEmpty() || autoTried.contains(keys[i])) continue;
            for(int index=0;index<devices.size();++index) if(devices.at(index).contains(saved,Qt::CaseInsensitive)) {
                autoTried.insert(keys[i]); setPending(keys[i],saved); m_sensors.connectAntPlusDevice(index); break;
            }
        }
    });
    connect(connectionTimeout,&QTimer::timeout,&dialog,[&]{
        if(!pendingRole.isEmpty()) {
            const int i=QStringList{"heartRate","cadence","power","trainer"}.indexOf(pendingRole);
            if(i>=0) stateLabels[i]->setText("Connection timed out");
            m_sensors.disconnectAll(); clearPending();
        }
    });
    connect(cancel,&QPushButton::clicked,&dialog,[&]{m_sensors.disconnectAll();clearPending();status->setText("Connection cancelled");});
    connect(scan,&QPushButton::clicked,&dialog,[&]{
        autoTried.clear(); status->setText("Scanning for BLE and ANT+ devices…");
        m_sensors.startDiscovery();
        if(m_sensors.antPlusNetworkKeyConfigured()) m_sensors.startAntPlusDiscovery();
    });
    connect(key,&QPushButton::clicked,&dialog,[&]{
        bool ok=false;
        const QString value=QInputDialog::getText(&dialog,"ANT+ network key","8-byte key (16 hexadecimal characters):",QLineEdit::Password,{},&ok);
        if(ok && !value.trimmed().isEmpty()) m_sensors.configureAntPlusNetworkKey(value);
    });
    connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    const QString roleIcons[]={":/icons/hr.png",":/icons/cadence.png",":/icons/power.png",":/icons/trainer.png"};
    for(int i=0;i<4;++i) connect(cards[i],&QPushButton::clicked,&dialog,[&,i]{
        QScreen *activeScreen=dialog.screen()?dialog.screen():QGuiApplication::primaryScreen();
        const QRect screenGeom=activeScreen?activeScreen->geometry():QRect(0,0,1920,1080);
        const int screenH=qMax(480,screenGeom.height());
        const int screenW=qMax(800,screenGeom.width());

        constexpr qreal kHeaderScale=0.07;
        constexpr qreal kButtonScale=0.07;
        constexpr qreal kRegularTextScale=0.05;
        constexpr qreal kEdgeSafeZone=0.20;
        constexpr qreal kBoxCornerRatio=0.20;
        constexpr int kScrollbarThreshold=10;

        const int headerFontPx=qMax(24,qRound(screenH*kHeaderScale));
        const int buttonIconSize=qMax(24,qRound(screenH*kButtonScale));
        const int regularTextPx=qMax(18,qRound(screenH*kRegularTextScale));
        const int topSafeHeight=qRound(screenH*kEdgeSafeZone);
        const int bottomSafeHeight=qRound(screenH*kEdgeSafeZone);
        const int maxListHeight=qMax(180,screenH-topSafeHeight-bottomSafeHeight);
        const int rowHeight=qMax(48,qRound(regularTextPx*1.55));
        const int rowSpacing=qMax(10,qRound(screenH*0.012));
        const int rowRadius=qRound(rowHeight*kBoxCornerRatio);
        const int protoIconSize=qMax(24,qRound(regularTextPx*0.90));
        const int actionIconSize=qMax(28,qRound(regularTextPx*1.00));
        const int signalBarHeight=qMax(18,qRound(regularTextPx*0.65));
        const int liveTextPx=qMax(14,qRound(regularTextPx*0.65));

        AmbientDialog picker(&dialog);
        picker.setWindowTitle(roles[i]);
        picker.setModal(true);
        picker.setWindowFlags(Qt::Window|Qt::FramelessWindowHint);
        picker.setGeometry(screenGeom);
        picker.setStyleSheet("QScrollArea{background:transparent;border:0;} QScrollArea > QWidget > QWidget{background:transparent;} QScrollBar:vertical{width:8px;background:rgba(255,255,255,15);border-radius:4px;} QScrollBar::handle:vertical{background:rgba(255,255,255,75);border-radius:4px;min-height:28px;} QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}");

        auto *pbox=new QVBoxLayout(&picker);
        pbox->setContentsMargins(0,0,0,0);
        pbox->setSpacing(0);

        // Top 20% safe zone: holds header (7%) and leave button (7%) while keeping top 20% clear above the list.
        auto *topZone=new QWidget(&picker);
        topZone->setFixedHeight(topSafeHeight);
        topZone->setAttribute(Qt::WA_TranslucentBackground);
        topZone->setStyleSheet("background:transparent;");
        auto *topZoneLayout=new QVBoxLayout(topZone);
        topZoneLayout->setContentsMargins(42,24,42,0);
        topZoneLayout->setSpacing(0);

        auto *topBar=new QHBoxLayout();
        topBar->setSpacing(18);
        auto *roleIcon=new QLabel(topZone);
        roleIcon->setFixedSize(headerFontPx,headerFontPx);
        roleIcon->setAlignment(Qt::AlignCenter);
        roleIcon->setStyleSheet("background:transparent;");
        roleIcon->setPixmap(tintedIconPixmap(roleIcons[i],QSize(headerFontPx,headerFontPx)));
        auto *ptitle=new QLabel(roles[i],topZone);
        ptitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;").arg(headerFontPx));
        topBar->addWidget(roleIcon);
        topBar->addWidget(ptitle);
        topBar->addStretch(1);

        auto *leaveBtn=new QPushButton(topZone);
        leaveBtn->setIcon(QIcon(":/icons/left-arrow.png"));
        leaveBtn->setIconSize(QSize(buttonIconSize,buttonIconSize));
        leaveBtn->setFixedSize(buttonIconSize+12,buttonIconSize+12);
        leaveBtn->setCursor(Qt::PointingHandCursor);
        leaveBtn->setFocusPolicy(Qt::NoFocus);
        leaveBtn->setToolTip("Back");
        leaveBtn->setStyleSheet(QString("QPushButton{background:transparent;border:0;padding:0;border-radius:%1px;} QPushButton:hover{background:rgba(255,255,255,0.12);}").arg((buttonIconSize+12)/2));
        connect(leaveBtn,&QPushButton::clicked,&picker,&QDialog::accept);
        topBar->addWidget(leaveBtn);
        topZoneLayout->addLayout(topBar);
        topZoneLayout->addStretch(1);
        pbox->addWidget(topZone);

        // Middle 60% zone: centered device list, bounded so 20% top & 20% bottom always stay free.
        auto *middleZone=new QWidget(&picker);
        middleZone->setAttribute(Qt::WA_TranslucentBackground);
        middleZone->setStyleSheet("background:transparent;");
        auto *middleLayout=new QVBoxLayout(middleZone);
        middleLayout->setContentsMargins(42,0,42,0);
        middleLayout->setSpacing(0);
        middleLayout->addStretch(1);

        auto *scroll=new QScrollArea(middleZone);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setAttribute(Qt::WA_TranslucentBackground);
        scroll->viewport()->setAutoFillBackground(false);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setFixedWidth(qMin(screenW-84,qMax(640,qRound(screenW*0.72))));
        scroll->setMaximumHeight(maxListHeight);

        auto *rowsHost=new QWidget(scroll);
        rowsHost->setAttribute(Qt::WA_TranslucentBackground);
        rowsHost->setStyleSheet("background:transparent;");
        auto *rowsLayout=new QVBoxLayout(rowsHost);
        rowsLayout->setContentsMargins(0,0,0,0);
        rowsLayout->setSpacing(rowSpacing);
        scroll->setWidget(rowsHost);
        middleLayout->addWidget(scroll,0,Qt::AlignHCenter);
        middleLayout->addStretch(1);
        pbox->addWidget(middleZone,1);

        // Bottom 20% safe zone: kept clear below the list, with bottom-right Rescan button (7% screen height).
        auto *bottomZone=new QWidget(&picker);
        bottomZone->setFixedHeight(bottomSafeHeight);
        bottomZone->setAttribute(Qt::WA_TranslucentBackground);
        bottomZone->setStyleSheet("background:transparent;");
        auto *bottomZoneLayout=new QVBoxLayout(bottomZone);
        bottomZoneLayout->setContentsMargins(42,0,42,24);
        bottomZoneLayout->setSpacing(0);
        bottomZoneLayout->addStretch(1);
        auto *bottomBar=new QHBoxLayout();
        bottomBar->addStretch(1);
        auto *rescanBtn=new QPushButton(bottomZone);
        rescanBtn->setIcon(QIcon(":/icons/reload.png"));
        rescanBtn->setIconSize(QSize(buttonIconSize,buttonIconSize));
        rescanBtn->setFixedSize(buttonIconSize+12,buttonIconSize+12);
        rescanBtn->setCursor(Qt::PointingHandCursor);
        rescanBtn->setFocusPolicy(Qt::NoFocus);
        rescanBtn->setToolTip("Rescan");
        rescanBtn->setStyleSheet(QString("QPushButton{background:transparent;border:0;padding:0;border-radius:%1px;} QPushButton:hover{background:rgba(255,255,255,0.12);}").arg((buttonIconSize+12)/2));
        bottomBar->addWidget(rescanBtn);
        bottomZoneLayout->addLayout(bottomBar);
        pbox->addWidget(bottomZone);

        QList<QLabel*> liveValueLabels;
        QList<QPointer<QPushButton>> connectingButtons;
        bool blinkBright=true;
        auto *blinkTimer=new QTimer(&picker);
        blinkTimer->setInterval(350);

        auto applyConnectingIcon=[actionIconSize](QPushButton *btn,bool bright){
            if(!btn) return;
            const QString iconPath=bright?QStringLiteral(":/icons/plug_on.png"):QStringLiteral(":/icons/plug_off.png");
            const QColor tint=bright?QColor("#ffffff"):QColor("#4a4a4a");
            btn->setIcon(QIcon(tintedIconPixmap(iconPath,QSize(actionIconSize,actionIconSize),tint)));
        };

        connect(blinkTimer,&QTimer::timeout,&picker,[&]{
            blinkBright=!blinkBright;
            for(const auto &btn:connectingButtons) {
                if(btn) applyConnectingIcon(btn.data(),blinkBright);
            }
        });

        auto formatLiveValue=[i](const WorkoutTelemetry &t)->QString {
            if(i==0) return t.heartRateAvailable?QString::number(t.heartRateBpm)+" BPM":QStringLiteral("0 BPM");
            if(i==1) return t.cadenceAvailable?QString::number(t.cadenceRpm)+" RPM":QStringLiteral("0 RPM");
            return t.powerAvailable?QString::number(qRound(t.powerWatts))+" WATT":QStringLiteral("0 WATT");
        };

        auto updateLiveReadouts=[&](const WorkoutTelemetry &t){
            const QString text=formatLiveValue(t);
            for(auto *lbl:liveValueLabels) {
                if(lbl) lbl->setText(text);
            }
        };

        auto rebuildRows=[&]{
            liveValueLabels.clear();
            connectingButtons.clear();
            blinkTimer->stop();
            while(QLayoutItem *item=rowsLayout->takeAt(0)) {
                if(QWidget *w=item->widget()) w->deleteLater();
                delete item;
            }
            const auto sensors=m_sensors.discoveredSensors(keys[i]);
            if(sensors.isEmpty()) {
                scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                auto *empty=new QLabel("Scanning for devices…",rowsHost);
                empty->setAlignment(Qt::AlignCenter);
                empty->setStyleSheet(QString("color:#7a7a7a;font-size:%1px;font-weight:600;padding:16px;background:transparent;").arg(regularTextPx));
                rowsLayout->addWidget(empty);
                scroll->setFixedHeight(qMin(maxListHeight,rowHeight+24));
                return;
            }

            const WorkoutTelemetry currentTelemetry=m_engine.snapshot().telemetry;
            const QString liveText=formatLiveValue(currentTelemetry);
            for(const auto &sensor:sensors) {
                auto *row=new QFrame(rowsHost);
                row->setFixedHeight(rowHeight);
                row->setStyleSheet(QString("QFrame{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}").arg(rowRadius));

                auto *rowLayout=new QHBoxLayout(row);
                rowLayout->setContentsMargins(20,0,16,0);
                rowLayout->setSpacing(18);

                auto *protoIconLabel=new QLabel(row);
                protoIconLabel->setFixedSize(protoIconSize+4,protoIconSize+4);
                protoIconLabel->setAlignment(Qt::AlignCenter);
                protoIconLabel->setStyleSheet("background:transparent;border:0;");
                const QString protoIcon=sensor.protocol=="ANT+"?":/icons/ant.png":":/icons/bluetooth.png";
                protoIconLabel->setPixmap(tintedIconPixmap(protoIcon,QSize(protoIconSize,protoIconSize)));
                rowLayout->addWidget(protoIconLabel);

                auto *nameLabel=new QLabel(sensor.displayName,row);
                nameLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:%2;background:transparent;border:0;")
                                         .arg(regularTextPx)
                                         .arg(sensor.connected||!sensor.connecting?"#f5f5f5":"#8d8d8d"));
                rowLayout->addWidget(nameLabel,1);

                auto *bars=new SignalBarsWidget(sensor.signalBars,signalBarHeight,row);
                rowLayout->addWidget(bars);

                if(sensor.connected) {
                    const int dotSize=qMax(10,qRound(liveTextPx*0.35));
                    auto *dot=new QFrame(row);
                    dot->setFixedSize(dotSize,dotSize);
                    dot->setStyleSheet(QString("background:#69ff94;border-radius:%1px;border:0;").arg(dotSize/2));
                    rowLayout->addWidget(dot);

                    auto *valLabel=new QLabel(liveText,row);
                    valLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#9cf2b2;background:transparent;border:0;").arg(liveTextPx));
                    rowLayout->addWidget(valLabel);
                    liveValueLabels.append(valLabel);
                }

                auto *pairBtn=new QPushButton(row);
                const int btnBox=actionIconSize+12;
                pairBtn->setFixedSize(btnBox,btnBox);
                pairBtn->setIconSize(QSize(actionIconSize,actionIconSize));
                pairBtn->setCursor(Qt::PointingHandCursor);
                pairBtn->setFocusPolicy(Qt::NoFocus);
                pairBtn->setStyleSheet(QString("QPushButton{background:transparent;border:0;padding:0;border-radius:%1px;} QPushButton:hover{background:rgba(255,255,255,0.12);}").arg(btnBox/2));
                if(sensor.connected) {
                    pairBtn->setIcon(QIcon(tintedIconPixmap(":/icons/plug_connected.png",QSize(actionIconSize,actionIconSize),QColor("#69ff94"))));
                    auto *glow=new QGraphicsDropShadowEffect(pairBtn);
                    glow->setBlurRadius(28);
                    glow->setOffset(0,0);
                    glow->setColor(QColor(105,255,148,235));
                    pairBtn->setGraphicsEffect(glow);
                    pairBtn->setToolTip("Connected — click to unpair");
                } else if(sensor.connecting) {
                    applyConnectingIcon(pairBtn,blinkBright);
                    pairBtn->setEnabled(false);
                    pairBtn->setToolTip("Connecting…");
                    connectingButtons.append(pairBtn);
                } else {
                    pairBtn->setIcon(QIcon(":/icons/add.png"));
                    pairBtn->setToolTip("Connect device");
                }

                connect(pairBtn,&QPushButton::clicked,&picker,[&,sensor,i]{
                    if(sensor.connected) {
                        m_sensors.disconnectSensor(sensor.protocol,sensor.index);
                        if(QSettings().value("devices/"+keys[i]).toString()==sensor.identifier) {
                            QSettings().remove("devices/"+keys[i]);
                        }
                        stateLabels[i]->setText("Tap to choose a device");
                        return;
                    }
                    QSettings().setValue("devices/"+keys[i],sensor.identifier);
                    setPending(keys[i],sensor.identifier);
                    const bool started=sensor.protocol=="BLE"?m_sensors.connectDevice(sensor.index):m_sensors.connectAntPlusDevice(sensor.index);
                    if(!started) {
                        stateLabels[i]->setText("Could not start connection");
                        clearPending();
                        return;
                    }
                    stateLabels[i]->setText("Connecting to "+sensor.displayName+"…");
                });

                rowLayout->addWidget(pairBtn);
                rowsLayout->addWidget(row);
            }
            if(!connectingButtons.isEmpty()) blinkTimer->start();
            const bool forceScrollbar=sensors.size()>=kScrollbarThreshold;
            scroll->setVerticalScrollBarPolicy(forceScrollbar?Qt::ScrollBarAlwaysOn:Qt::ScrollBarAsNeeded);
            const int contentHeight=static_cast<int>(sensors.size())*(rowHeight+rowSpacing)-rowSpacing;
            scroll->setFixedHeight(qBound(rowHeight,contentHeight,maxListHeight));
        };

        connect(rescanBtn,&QPushButton::clicked,&picker,[&]{
            m_sensors.startDiscovery();
            if(m_sensors.antPlusNetworkKeyConfigured()) {
                m_sensors.startAntPlusDiscovery();
            }
            rebuildRows();
        });

        connect(&m_sensors,&SensorManager::devicesChanged,&picker,[&](const QStringList &){rebuildRows();});
        connect(&m_sensors,&SensorManager::antPlusDevicesChanged,&picker,[&](const QStringList &){rebuildRows();});
        connect(&m_sensors,&SensorManager::sensorStateChanged,&picker,[&]{rebuildRows();});
        connect(&m_sensors,&SensorManager::telemetryChanged,&picker,updateLiveReadouts);

        rebuildRows();
        if(!m_sensors.isDiscovering()) m_sensors.startDiscovery();
        if(m_sensors.antPlusNetworkKeyConfigured() && !m_sensors.isAntPlusRunning()) {
            m_sensors.startAntPlusDiscovery();
        }
        picker.showFullScreen();
        picker.exec();
    });
    refreshValues(m_engine.snapshot().telemetry);
    m_sensors.startDiscovery();
    if(m_sensors.antPlusNetworkKeyConfigured()) m_sensors.startAntPlusDiscovery();
    dialog.exec();
    m_sensors.stopDiscovery();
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
    if (m_libraryHeartRate) {
        m_libraryHeartRate->setText(telemetry.heartRateAvailable
            ? QString("%1 bpm").arg(telemetry.heartRateBpm) : QStringLiteral("—"));
        const QColor zone = telemetry.heartRateAvailable ? heartRateZoneColor(telemetry.heartRateBpm) : QColor("#788496");
        m_libraryHeartRate->setStyleSheet(QString("font-size:24px;font-weight:800;color:%1;").arg(zone.name()));
    }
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
    if (s.telemetry.heartRateAvailable) {
        const QColor zone = heartRateZoneColor(s.telemetry.heartRateBpm);
        m_heartRate->setStyleSheet(QString("font-size:30px;font-weight:800;color:%1;").arg(zone.name()));
    } else {
        m_heartRate->setStyleSheet("font-size:30px;font-weight:800;color:#788496;");
    }
}
