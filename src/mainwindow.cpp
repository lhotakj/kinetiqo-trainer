#include "mainwindow.h"
#include "zwoimporter.h"
#include <QAbstractItemView>
#include <QComboBox>
#include <QColor>
#include <QFileDialog>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPaintEvent>
#include <QPushButton>
#include <QStatusBar>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>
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

class WorkoutProfileWidget final : public QWidget {
public:
    explicit WorkoutProfileWidget(QWidget *parent=nullptr):QWidget(parent){setMinimumHeight(230);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
    void setWorkout(const Workout &workout,int ftp){m_workout=workout;m_ftp=ftp;update();}
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#f4f6fb"));
        const QRectF area=QRectF(rect()).adjusted(28,18,-18,-28);
        p.setPen(QPen(QColor("#d4dbe8"),1));
        for(int i=0;i<4;++i){qreal y=area.bottom()-i*area.height()/3.0;p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));}
        p.setPen(QColor("#526078"));p.setFont(QFont("Sans Serif",9));
        p.drawText(QRectF(0,area.top()-12,26,18),Qt::AlignRight|Qt::AlignVCenter,"500");
        p.drawText(QRectF(0,area.bottom()-10,26,18),Qt::AlignRight|Qt::AlignVCenter,"0");
        if(m_workout.intervals.isEmpty())return;
        int total=0;for(const auto &v:m_workout.intervals)total+=qMax(1,v.durationSeconds);
        qreal x=area.left();const qreal gap=3;
        const QColor colors[] = {QColor("#aebdca"),QColor("#18afd7"),QColor("#35bd87"),QColor("#f4b51b"),QColor("#f16b45"),QColor("#3b66d8")};
        for(int i=0;i<m_workout.intervals.size();++i){
            const auto &v=m_workout.intervals.at(i);
            qreal w=area.width()*qMax(1,v.durationSeconds)/qMax(1,total);
            qreal fraction=qMax(v.startPowerFraction,v.endPowerFraction);
            qreal h=area.height()*qBound(0.06,fraction,1.0);
            QRectF bar(x,area.bottom()-h,qMax(2.0,w-gap),h);
            p.setPen(Qt::NoPen);p.setBrush(colors[i%6]);p.drawRoundedRect(bar,5,5);
            if(w>35){p.setPen(QColor("#26354e"));p.setFont(QFont("Sans Serif",8,QFont::DemiBold));p.drawText(QRectF(x,area.bottom()+5,w,16),Qt::AlignHCenter,QString::number(qRound(v.endPowerFraction*m_ftp))+" W");}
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
    connect(&m_sensors,&SensorManager::devicesChanged,this,[this](const QStringList &devices){m_sensorDevices->clear();m_sensorDevices->addItems(devices);});
    connect(&m_sensors,&SensorManager::statusChanged,this,[this](const QString &status){m_sensorStatus->setText(status);});
    connect(&m_engine,&WorkoutEngine::finished,this,[this]{
        m_startPauseButton->setText("Workout complete");m_startPauseButton->setEnabled(false);
        QMessageBox::information(this,"Workout complete","Workout finished.");
    });
    buildUi();refreshWorkouts();resize(1180,760);
}
void MainWindow::buildUi()
{
    setWindowTitle("Kinetiqo Trainer");
    setStyleSheet(R"(
        QMainWindow,QWidget {font-family:'Segoe UI',sans-serif;color:#27344c;}
        QPushButton {background:#e8edf5;border:0;border-radius:12px;padding:10px 16px;font-weight:600;}
        QPushButton:hover {background:#d7e1f1;}
        QTableWidget {border:0;gridline-color:transparent;selection-background-color:#294ebd;}
    )");
    m_pages=new QStackedWidget(this);
    auto *library=new QWidget(m_pages);auto *layout=new QVBoxLayout(library);layout->setContentsMargins(28,24,28,24);layout->setSpacing(16);
    auto *header=new QHBoxLayout();header->addWidget(new QLabel("<h1>Kinetiqo Trainer</h1><p>Indoor cycling workout library</p>",library));header->addStretch();
    auto *ftpButton=new QPushButton("FTP: "+QString::number(m_repository.ftp())+" W",library);
    connect(ftpButton,&QPushButton::clicked,this,[this,ftpButton]{editFtp();ftpButton->setText("FTP: "+QString::number(m_repository.ftp())+" W");});
    header->addWidget(ftpButton);layout->addLayout(header);
    auto *actions=new QHBoxLayout();
    auto *importButton=new QPushButton("Import ZWO…",library);connect(importButton,&QPushButton::clicked,this,&MainWindow::importZwo);actions->addWidget(importButton);
    auto *runButton=new QPushButton("Open selected workout",library);connect(runButton,&QPushButton::clicked,this,&MainWindow::openSelectedWorkout);actions->addWidget(runButton);
    auto *refreshButton=new QPushButton("Refresh",library);connect(refreshButton,&QPushButton::clicked,this,&MainWindow::refreshWorkouts);actions->addWidget(refreshButton);actions->addStretch();
    auto *scanButton=new QPushButton("Scan Bluetooth",library);connect(scanButton,&QPushButton::clicked,&m_sensors,&SensorManager::startDiscovery);actions->addWidget(scanButton);
    m_sensorDevices=new QComboBox(library);m_sensorDevices->setMinimumWidth(220);actions->addWidget(m_sensorDevices);
    auto *connectButton=new QPushButton("Connect",library);connect(connectButton,&QPushButton::clicked,this,[this]{if(!m_sensors.connectDevice(m_sensorDevices->currentIndex()))QMessageBox::information(this,"Bluetooth","Select a discovered BLE device first.");});actions->addWidget(connectButton);
    auto *disconnectButton=new QPushButton("Disconnect",library);connect(disconnectButton,&QPushButton::clicked,&m_sensors,&SensorManager::disconnectAll);actions->addWidget(disconnectButton);
    layout->addLayout(actions);m_sensorStatus=new QLabel(m_sensors.statusText(),library);layout->addWidget(m_sensorStatus);
    m_workoutTable=new QTableWidget(0,3,library);m_workoutTable->setHorizontalHeaderLabels({"Workout","Duration","Intervals"});
    m_workoutTable->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);m_workoutTable->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);m_workoutTable->horizontalHeader()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
    m_workoutTable->setSelectionBehavior(QAbstractItemView::SelectRows);m_workoutTable->setSelectionMode(QAbstractItemView::SingleSelection);m_workoutTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(m_workoutTable,&QTableWidget::cellDoubleClicked,this,[this](int,int){openSelectedWorkout();});layout->addWidget(m_workoutTable);
    m_statusLabel=new QLabel(library);layout->addWidget(m_statusLabel);m_pages->addWidget(library);

    // Workout detail follows the reference's strong interval rail + wide profile canvas.
    auto *execution=new QWidget(m_pages);execution->setStyleSheet("background:#f5f6fb;");
    auto *root=new QHBoxLayout(execution);root->setContentsMargins(0,0,0,0);root->setSpacing(0);
    auto *sidebar=new QWidget(execution);sidebar->setFixedWidth(330);sidebar->setStyleSheet("background:#3456c7;color:white;");
    auto *side=new QVBoxLayout(sidebar);side->setContentsMargins(22,22,22,22);side->setSpacing(12);
    auto *back=new QPushButton("‹  WORKOUT LIBRARY",sidebar);back->setStyleSheet("background:#2948ad;color:white;text-align:left;");connect(back,&QPushButton::clicked,this,&MainWindow::showLibrary);side->addWidget(back);
    auto *sideTitle=new QLabel("INTERVALS",sidebar);sideTitle->setStyleSheet("color:#fff;font-size:18px;font-weight:800;font-style:italic;");side->addWidget(sideTitle);
    m_intervalTable=new QTableWidget(0,2,sidebar);m_intervalTable->setHorizontalHeaderLabels({"Step","Time"});m_intervalTable->horizontalHeader()->hide();m_intervalTable->verticalHeader()->hide();
    m_intervalTable->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);m_intervalTable->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
    m_intervalTable->setShowGrid(false);m_intervalTable->setFocusPolicy(Qt::NoFocus);m_intervalTable->setSelectionMode(QAbstractItemView::NoSelection);m_intervalTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_intervalTable->setStyleSheet("QTableWidget{background:transparent;color:#202b40;border:0;} QTableWidget::item{border:0;padding:5px 9px;font-size:14px;font-weight:800;}");side->addWidget(m_intervalTable,1);
    auto *ftpLabel=new QLabel("FTP  "+QString::number(m_repository.ftp())+" W",sidebar);ftpLabel->setStyleSheet("font-size:17px;font-weight:700;color:white;");side->addWidget(ftpLabel);
    root->addWidget(sidebar);

    auto *main=new QWidget(execution);auto *body=new QVBoxLayout(main);body->setContentsMargins(28,24,28,22);body->setSpacing(14);
    auto *top=new QHBoxLayout();auto *titleBox=new QVBoxLayout();
    m_intervalName=new QLabel("Workout",main);m_intervalName->setStyleSheet("font-size:30px;font-weight:900;color:#273653;");titleBox->addWidget(m_intervalName);
    m_totalCountdown=new QLabel("IF —     TSS —     Duration —",main);m_totalCountdown->setStyleSheet("font-size:16px;color:#778196;");titleBox->addWidget(m_totalCountdown);top->addLayout(titleBox);top->addStretch();
    auto *sensorBadge=new QLabel("● Bluetooth sensors",main);sensorBadge->setStyleSheet("background:#fff;border-radius:15px;padding:10px 14px;color:#526078;font-weight:700;");top->addWidget(sensorBadge);body->addLayout(top);
    m_workoutChart=new WorkoutProfileWidget(main);body->addWidget(m_workoutChart,1);
    auto *metrics=new QHBoxLayout();
    auto addMetric=[&](const QString &name,QLabel **value){auto *box=new QVBoxLayout();auto *label=new QLabel(name,main);label->setStyleSheet("font-size:11px;font-weight:800;color:#7a8497;");*value=new QLabel("—",main);(*value)->setStyleSheet("font-size:26px;font-weight:900;color:#293752;");box->addWidget(label);box->addWidget(*value);metrics->addLayout(box);};
    addMetric("INTERVAL LEFT",&m_intervalCountdown);addMetric("TARGET POWER",&m_targetPower);addMetric("POWER",&m_currentPower);addMetric("CADENCE",&m_cadence);addMetric("HEART RATE",&m_heartRate);body->addLayout(metrics);
    auto *controls=new QHBoxLayout();m_startPauseButton=new QPushButton("▶  Start workout",main);m_startPauseButton->setStyleSheet("background:#3456c7;color:white;font-size:16px;padding:14px 26px;border-radius:22px;");
    connect(m_startPauseButton,&QPushButton::clicked,this,[this]{const auto s=m_engine.snapshot();if(s.state==WorkoutSnapshot::State::Running){m_engine.pause();m_startPauseButton->setText("▶  Resume");}else if(s.state==WorkoutSnapshot::State::Paused){m_engine.resume();m_startPauseButton->setText("Ⅱ  Pause");}else{m_engine.start();m_startPauseButton->setText("Ⅱ  Pause");}});
    controls->addWidget(m_startPauseButton);
    auto *stop=new QPushButton("Stop",main);connect(stop,&QPushButton::clicked,this,[this]{m_engine.stop();m_startPauseButton->setText("▶  Start workout");m_startPauseButton->setEnabled(true);});controls->addWidget(stop);
    controls->addStretch();auto *status=new QLabel("Target power is based on your configured FTP.",main);status->setStyleSheet("color:#788399;");controls->addWidget(status);body->addLayout(controls);
    root->addWidget(main,1);m_pages->addWidget(execution);setCentralWidget(m_pages);statusBar()->showMessage("Database: "+m_repository.databasePath());
}
void MainWindow::refreshWorkouts()
{
    m_workoutTable->setRowCount(0);QString error;const auto items=m_repository.workouts(&error);
    if(!error.isEmpty()){QMessageBox::critical(this,"Database error",error);return;}
    for(const auto &w:items){const int row=m_workoutTable->rowCount();m_workoutTable->insertRow(row);auto *name=new QTableWidgetItem(w.name);name->setData(Qt::UserRole,w.id);m_workoutTable->setItem(row,0,name);m_workoutTable->setItem(row,1,new QTableWidgetItem(clockText(w.durationSeconds)));m_workoutTable->setItem(row,2,new QTableWidgetItem(QString::number(w.intervals.size())));}
    m_statusLabel->setText(QString("%1 workout(s) in your library").arg(items.size()));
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
    QString error;if(!m_repository.setFtp(value,&error))QMessageBox::critical(this,"Could not save FTP",error);
}
void MainWindow::openSelectedWorkout()
{
    const int row=m_workoutTable->currentRow();if(row<0){QMessageBox::information(this,"Select workout","Select a workout first.");return;}
    const qint64 id=m_workoutTable->item(row,0)->data(Qt::UserRole).toLongLong();Workout workout;QString error;
    if(!m_repository.workoutById(id,&workout,&error)){QMessageBox::critical(this,"Workout error",error);return;}
    if(workout.intervals.isEmpty()){QMessageBox::warning(this,"No intervals","This workout has no executable interval data.");return;}
    m_displayWorkout=workout;m_engine.loadWorkout(workout,m_repository.ftp());
    static_cast<WorkoutProfileWidget*>(m_workoutChart)->setWorkout(workout,m_repository.ftp());
    m_intervalTable->setRowCount(0);const QColor colors[]={QColor("#b9c5d2"),QColor("#18afd7"),QColor("#35bd87"),QColor("#f4b51b"),QColor("#f16b45"),QColor("#3b66d8")};
    for(int i=0;i<workout.intervals.size();++i){const auto &v=workout.intervals.at(i);m_intervalTable->insertRow(i);
        auto *name=new QTableWidgetItem(v.name.isEmpty()?QString("%1 W").arg(qRound(v.endPowerFraction*m_repository.ftp())):v.name);
        auto *duration=new QTableWidgetItem(clockText(v.durationSeconds));name->setBackground(colors[i%6]);duration->setBackground(colors[i%6]);name->setForeground(QColor("#1f2c42"));duration->setForeground(QColor("#1f2c42"));m_intervalTable->setItem(i,0,name);m_intervalTable->setItem(i,1,duration);m_intervalTable->setRowHeight(i,36);
    }
    m_startPauseButton->setText("▶  Start workout");m_startPauseButton->setEnabled(true);m_pages->setCurrentIndex(1);updateExecution(m_engine.snapshot());
}
void MainWindow::showLibrary(){m_engine.stop();m_pages->setCurrentIndex(0);}
void MainWindow::updateExecution(const WorkoutSnapshot &s)
{
    if(s.intervalIndex>=0){m_intervalName->setText(m_displayWorkout.name);m_intervalCountdown->setText(clockText(s.intervalRemainingSeconds));
        m_totalCountdown->setText(QString("IF —     TSS —     %1 / %2").arg(clockText(s.elapsedSeconds),clockText(m_displayWorkout.durationSeconds)));
        m_targetPower->setText(QString::number(qRound(s.targetPowerWatts))+" W");
        for(int r=0;r<m_intervalTable->rowCount();++r){const QColor base=QColor(r%6==0?"#b9c5d2":r%6==1?"#18afd7":r%6==2?"#35bd87":r%6==3?"#f4b51b":r%6==4?"#f16b45":"#3b66d8");m_intervalTable->item(r,0)->setBackground(r==s.intervalIndex?base.darker(112):base);m_intervalTable->item(r,1)->setBackground(r==s.intervalIndex?base.darker(112):base);}
    }
    m_currentPower->setText(s.telemetry.powerAvailable?QString::number(qRound(s.telemetry.powerWatts))+" W":"—");
    m_cadence->setText(s.telemetry.cadenceAvailable?QString::number(s.telemetry.cadenceRpm)+" rpm":"—");
    m_heartRate->setText(s.telemetry.heartRateAvailable?QString::number(s.telemetry.heartRateBpm)+" bpm":"—");
}
