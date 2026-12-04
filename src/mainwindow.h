#pragma once
#include "sensormanager.h"
#include "workoutengine.h"
#include "workoutrepository.h"
#include <QMainWindow>
class QTableWidget;
class QLabel;
class QPushButton;
class QStackedWidget;
class QComboBox;
class QWidget;
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
private:
    void buildUi();
    void refreshWorkouts();
    void importZwo();
    void editFtp();
    void openSelectedWorkout();
    void showLibrary();
    void updateExecution(const WorkoutSnapshot &snapshot);
    void updateSensorReadouts(const WorkoutTelemetry &telemetry);
    void openProfile();
    void openDeviceSetup();
    void confirmQuit();
    Workout m_displayWorkout;
    QWidget *m_workoutChart = nullptr;
    WorkoutRepository m_repository;
    WorkoutEngine m_engine;
    SensorManager m_sensors;
    QStackedWidget *m_pages = nullptr;
    QTableWidget *m_workoutTable = nullptr;
    QTableWidget *m_intervalTable = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_intervalName = nullptr;
    QLabel *m_intervalCountdown = nullptr;
    QLabel *m_totalCountdown = nullptr;
    QLabel *m_targetPower = nullptr;
    QLabel *m_currentPower = nullptr;
    QLabel *m_cadence = nullptr;
    QLabel *m_heartRate = nullptr;
    QLabel *m_sensorStatus = nullptr;
    QLabel *m_libraryHeartRate = nullptr;
    QLabel *m_libraryPower = nullptr;
    QLabel *m_libraryCadence = nullptr;
    QLabel *m_executionFtpLabel = nullptr;
    QComboBox *m_sensorDevices = nullptr;
    QComboBox *m_antPlusDevices = nullptr;
    QPushButton *m_startPauseButton = nullptr;
};
