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
class DeviceStatusStrip;
class ActivitySessionWidget;
class ConfirmOverlay;
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
private:
    void buildUi();
    void refreshWorkouts();
    void importWorkout();
    void editFtp();
    void openSelectedWorkout();
    void openWorkoutDetail(qint64 workoutId);
    void startWorkoutById(qint64 workoutId, bool autoStartWithCountdown = false);
    void openActivityResult(qint64 activityId);
    void showLibraryConfirmOverlay(const QString &promptText, const std::function<void()> &onConfirm);
    void dismissLibraryConfirmOverlay();
    void finishCurrentActivity(bool returnToLibrary);
    void showLibrary();
    void updateExecution(const WorkoutSnapshot &snapshot);
    void updateSensorReadouts(const WorkoutTelemetry &telemetry);
    void openProfile();
    void openDeviceSetup();
    void openHelp();
    Workout m_displayWorkout;
    WorkoutRepository m_repository;
    WorkoutEngine m_engine;
    SensorManager m_sensors;
    QStackedWidget *m_pages = nullptr;
    QWidget *m_libraryContent = nullptr;
    ConfirmOverlay *m_libraryConfirmOverlay = nullptr;
    QTableWidget *m_workoutTable = nullptr;
    QLabel *m_sensorStatus = nullptr;
    DeviceStatusStrip *m_deviceStatusStrip = nullptr;
    ActivitySessionWidget *m_activityPage = nullptr;
    QComboBox *m_sensorDevices = nullptr;
    QComboBox *m_antPlusDevices = nullptr;
};
