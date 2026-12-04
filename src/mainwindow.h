#pragma once
#include "workoutrepository.h"
#include <QMainWindow>
class QTableWidget;
class QLabel;
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
private:
    void buildUi();
    void refreshWorkouts();
    void importZwo();
    void editFtp();
    WorkoutRepository m_repository;
    QTableWidget *m_workoutTable = nullptr;
    QLabel *m_statusLabel = nullptr;
};
