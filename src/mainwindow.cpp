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
#include <QPushButton>
#include <QStatusBar>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>
#include <QStackedWidget>
#include <QProgressBar>
#include <QTimer>
#include <QVariant>

static QString clockText(int seconds)
{
    seconds=qMax(0,seconds);
    return QString("%1:%2").arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0'));
}
MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    connect(&m_engine,&WorkoutEngine::updated,this,&MainWindow::updateExecution);
    connect(&m_sensors,&SensorManager::telemetryChanged,&m_engine,&WorkoutEngine::setTelemetry);
    connect(&m_sensors,&SensorManager::devicesChanged,this,[this](const QStringList &devices){
        m_sensorDevices->clear();
        m_sensorDevices->addItems(devices);
    });
    connect(&m_sensors,&SensorManager::statusChanged,this,[this](const QString &status){
        m_sensorStatus->setText(status);
    });
    connect(&m_engine,&WorkoutEngine::finished,this,[this]{
        m_startPauseButton->setText("Finished");
        m_startPauseButton->setEnabled(false);
        QMessageBox::information(this,"Workout complete","Workout finished. Sensor recording and Garmin upload will be added with device integration.");
    });
    buildUi();
    refreshWorkouts();
    resize(1040,720);
}
void MainWindow::buildUi()
{
    setWindowTitle("Kinetiqo Trainer");
    m_pages=new QStackedWidget(this);
    auto *library=new QWidget(m_pages);
    auto *layout=new QVBoxLayout(library);
    auto *header=new QHBoxLayout();
    header->addWidget(new QLabel("<h1>Kinetiqo Trainer</h1><p>Indoor cycling workout library</p>",library));
    header->addStretch();
    auto *ftpButton=new QPushButton("FTP: "+QString::number(m_repository.ftp())+" W",library);
    connect(ftpButton,&QPushButton::clicked,this,[this,ftpButton]{editFtp();ftpButton->setText("FTP: "+QString::number(m_repository.ftp())+" W");});
    header->addWidget(ftpButton);
    layout->addLayout(header);
    auto *actions=new QHBoxLayout();
    auto *importButton=new QPushButton("Import ZWO…",library);
    connect(importButton,&QPushButton::clicked,this,&MainWindow::importZwo);
    actions->addWidget(importButton);
    auto *runButton=new QPushButton("Run selected workout",library);
    connect(runButton,&QPushButton::clicked,this,&MainWindow::openSelectedWorkout);
    actions->addWidget(runButton);
    auto *refreshButton=new QPushButton("Refresh",library);
    connect(refreshButton,&QPushButton::clicked,this,&MainWindow::refreshWorkouts);
    actions->addWidget(refreshButton);
    actions->addStretch();
    auto *scanButton=new QPushButton("Scan Bluetooth",library);
    connect(scanButton,&QPushButton::clicked,&m_sensors,&SensorManager::startDiscovery);
    actions->addWidget(scanButton);
    m_sensorDevices=new QComboBox(library);
    m_sensorDevices->setMinimumWidth(260);
    actions->addWidget(m_sensorDevices);
    auto *connectButton=new QPushButton("Connect",library);
    connect(connectButton,&QPushButton::clicked,this,[this]{
        if(!m_sensors.connectDevice(m_sensorDevices->currentIndex()))
            QMessageBox::information(this,"Bluetooth","Select a discovered BLE device first.");
    });
    actions->addWidget(connectButton);
    auto *disconnectButton=new QPushButton("Disconnect sensors",library);
    connect(disconnectButton,&QPushButton::clicked,&m_sensors,&SensorManager::disconnectAll);
    actions->addWidget(disconnectButton);
    layout->addLayout(actions);
    m_sensorStatus=new QLabel(m_sensors.statusText(),library);
    layout->addWidget(m_sensorStatus);
    m_workoutTable=new QTableWidget(0,3,library);
    m_workoutTable->setHorizontalHeaderLabels({"Workout","Duration","Intervals"});
    m_workoutTable->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    m_workoutTable->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
    m_workoutTable->horizontalHeader()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
    m_workoutTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_workoutTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_workoutTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(m_workoutTable,&QTableWidget::cellDoubleClicked,this,[this](int,int){openSelectedWorkout();});
    layout->addWidget(m_workoutTable);
    m_statusLabel=new QLabel(library);
    layout->addWidget(m_statusLabel);
    m_pages->addWidget(library);

    auto *execution=new QWidget(m_pages);
    auto *execLayout=new QVBoxLayout(execution);
    auto *nav=new QHBoxLayout();
    auto *back=new QPushButton("← Workout library",execution);
    connect(back,&QPushButton::clicked,this,&MainWindow::showLibrary);
    nav->addWidget(back);
    nav->addStretch();
    nav->addWidget(new QLabel("WORKOUT IN PROGRESS",execution));
    execLayout->addLayout(nav);
    m_intervalName=new QLabel("Ready",execution);
    m_intervalName->setStyleSheet("font-size:24px;font-weight:600;");
    execLayout->addWidget(m_intervalName);
    auto *timers=new QHBoxLayout();
    m_intervalCountdown=new QLabel("--:--",execution);
    m_intervalCountdown->setStyleSheet("font-size:52px;font-weight:700;");
    m_totalCountdown=new QLabel("Total remaining --:--",execution);
    m_totalCountdown->setStyleSheet("font-size:20px;");
    timers->addWidget(m_intervalCountdown);
    timers->addStretch();
    timers->addWidget(m_totalCountdown);
    execLayout->addLayout(timers);
    auto *metrics=new QHBoxLayout();
    auto addMetric=[&](const QString &name,QLabel **value){
        auto *box=new QVBoxLayout();
        auto *label=new QLabel(name,execution);
        *value=new QLabel("—",execution);
        (*value)->setStyleSheet("font-size:32px;font-weight:600;");
        box->addWidget(label);box->addWidget(*value);metrics->addLayout(box);
    };
    addMetric("TARGET POWER", &m_targetPower);
    addMetric("CURRENT POWER", &m_currentPower);
    addMetric("CADENCE", &m_cadence);
    addMetric("HEART RATE", &m_heartRate);
    execLayout->addLayout(metrics);
    m_intervalTable=new QTableWidget(0,4,execution);
    m_intervalTable->setHorizontalHeaderLabels({"Interval","Duration","Target","Cadence"});
    m_intervalTable->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    for(int c=1;c<4;++c)m_intervalTable->horizontalHeader()->setSectionResizeMode(c,QHeaderView::ResizeToContents);
    m_intervalTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    execLayout->addWidget(m_intervalTable);
    auto *controls=new QHBoxLayout();
    m_startPauseButton=new QPushButton("Start workout",execution);
    connect(m_startPauseButton,&QPushButton::clicked,this,[this]{
        const auto s=m_engine.snapshot();
        if(s.state==WorkoutSnapshot::State::Running){m_engine.pause();m_startPauseButton->setText("Resume");}
        else if(s.state==WorkoutSnapshot::State::Paused){m_engine.resume();m_startPauseButton->setText("Pause");}
        else {m_engine.start();m_startPauseButton->setText("Pause");}
    });
    controls->addWidget(m_startPauseButton);
    auto *stop=new QPushButton("Stop",execution);
    connect(stop,&QPushButton::clicked,this,[this]{m_engine.stop();m_startPauseButton->setText("Start workout");m_startPauseButton->setEnabled(true);});
    controls->addWidget(stop);
    controls->addStretch();
    controls->addWidget(new QLabel("Sensor discovery and live Bluetooth telemetry are managed from the workout library.",execution));
    execLayout->addLayout(controls);
    m_pages->addWidget(execution);
    setCentralWidget(m_pages);
    statusBar()->showMessage("Database: "+m_repository.databasePath());
}
void MainWindow::refreshWorkouts()
{
    m_workoutTable->setRowCount(0);
    QString error;
    const auto items=m_repository.workouts(&error);
    if(!error.isEmpty()){QMessageBox::critical(this,"Database error",error);return;}
    for(const auto &w:items){
        const int row=m_workoutTable->rowCount();m_workoutTable->insertRow(row);
        auto *name=new QTableWidgetItem(w.name);name->setData(Qt::UserRole,w.id);
        m_workoutTable->setItem(row,0,name);
        m_workoutTable->setItem(row,1,new QTableWidgetItem(clockText(w.durationSeconds)));
        m_workoutTable->setItem(row,2,new QTableWidgetItem(QString::number(w.intervals.size())));
    }
    m_statusLabel->setText(QString("%1 workout(s) in your library").arg(items.size()));
}
void MainWindow::importZwo()
{
    const QString path=QFileDialog::getOpenFileName(this,"Import workout",{},"Zwift workouts (*.zwo)");
    if(path.isEmpty())return;
    Workout workout;QString error;
    if(!ZwoImporter::readFile(path,&workout,&error)){QMessageBox::warning(this,"Import failed",error);return;}
    if(!m_repository.addWorkout(workout,&error)){QMessageBox::critical(this,"Database error",error);return;}
    refreshWorkouts();
}
void MainWindow::editFtp()
{
    bool accepted=false;
    const int value=QInputDialog::getInt(this,"Functional Threshold Power","FTP in watts:",m_repository.ftp(),50,1000,1,&accepted);
    if(!accepted)return;
    QString error;if(!m_repository.setFtp(value,&error))QMessageBox::critical(this,"Could not save FTP",error);
}
void MainWindow::openSelectedWorkout()
{
    const int row=m_workoutTable->currentRow();
    if(row<0){QMessageBox::information(this,"Select workout","Select a workout first.");return;}
    const qint64 id=m_workoutTable->item(row,0)->data(Qt::UserRole).toLongLong();
    Workout workout;QString error;
    if(!m_repository.workoutById(id,&workout,&error)){QMessageBox::critical(this,"Workout error",error);return;}
    if(workout.intervals.isEmpty()){QMessageBox::warning(this,"No intervals","This workout has no executable interval data.");return;}
    m_engine.loadWorkout(workout,m_repository.ftp());
    m_intervalTable->setRowCount(0);
    int index=0;
    for(const auto &interval:workout.intervals){
        const int r=m_intervalTable->rowCount();m_intervalTable->insertRow(r);
        m_intervalTable->setItem(r,0,new QTableWidgetItem(interval.name));
        m_intervalTable->setItem(r,1,new QTableWidgetItem(clockText(interval.durationSeconds)));
        m_intervalTable->setItem(r,2,new QTableWidgetItem(QString("%1–%2 W").arg(qRound(interval.startPowerFraction*m_repository.ftp())).arg(qRound(interval.endPowerFraction*m_repository.ftp()))));
        m_intervalTable->setItem(r,3,new QTableWidgetItem(interval.cadenceTargetRpm>0?QString::number(interval.cadenceTargetRpm)+" rpm":"—"));
        m_intervalTable->item(r,0)->setData(Qt::UserRole,index++);
    }
    m_startPauseButton->setText("Start workout");m_startPauseButton->setEnabled(true);
    m_pages->setCurrentIndex(1);
    updateExecution(m_engine.snapshot());
}
void MainWindow::showLibrary(){m_engine.stop();m_pages->setCurrentIndex(0);}
void MainWindow::updateExecution(const WorkoutSnapshot &s)
{
    if(s.intervalIndex>=0){
        m_intervalName->setText(s.interval.name+"  ·  "+QString::number(s.intervalIndex+1)+"/"+QString::number(m_intervalTable->rowCount()));
        m_intervalCountdown->setText(clockText(s.intervalRemainingSeconds));
        m_totalCountdown->setText("Total remaining "+clockText(s.remainingSeconds)+"  ·  Elapsed "+clockText(s.elapsedSeconds));
        m_targetPower->setText(QString::number(qRound(s.targetPowerWatts))+" W");
        const int active=s.intervalIndex;
        for(int r=0;r<m_intervalTable->rowCount();++r)
            m_intervalTable->item(r,0)->setBackground(r==active?QColor(55,105,150):QColor());
    }
    m_currentPower->setText(s.telemetry.powerAvailable?QString::number(qRound(s.telemetry.powerWatts))+" W":"—");
    m_cadence->setText(s.telemetry.cadenceAvailable?QString::number(s.telemetry.cadenceRpm)+" rpm":"—");
    m_heartRate->setText(s.telemetry.heartRateAvailable?QString::number(s.telemetry.heartRateBpm)+" bpm":"—");
}
