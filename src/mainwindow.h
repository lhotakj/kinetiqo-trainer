#pragma once
#include "workoutengine.h"
#include "workoutrepository.h"
#include <QMainWindow>
class QTableWidget;
class QLabel;
class QPushButton;
class QStackedWidget;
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
    WorkoutRepository m_repository;
    WorkoutEngine m_engine;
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
    QPushButton *m_startPauseButton = nullptr;
};
