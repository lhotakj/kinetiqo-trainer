#include "mainwindow.h"
#include "zwoimporter.h"
#include <QAbstractItemView>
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
MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    buildUi();
    refreshWorkouts();
    resize(920, 600);
}
void MainWindow::buildUi()
{
    setWindowTitle("Kinetiqo Trainer");
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    auto *header = new QHBoxLayout();
    auto *title = new QLabel("<h1>Kinetiqo Trainer</h1><p>Indoor cycling workout library</p>", central);
    header->addWidget(title);
    header->addStretch();
    auto *ftpButton = new QPushButton("FTP: " + QString::number(m_repository.ftp()) + " W", central);
    connect(ftpButton, &QPushButton::clicked, this, [this, ftpButton] {
        editFtp();
        ftpButton->setText("FTP: " + QString::number(m_repository.ftp()) + " W");
    });
    header->addWidget(ftpButton);
    layout->addLayout(header);
    auto *actions = new QHBoxLayout();
    auto *importButton = new QPushButton("Import ZWO…", central);
    connect(importButton, &QPushButton::clicked, this, &MainWindow::importZwo);
    actions->addWidget(importButton);
    auto *refreshButton = new QPushButton("Refresh", central);
    connect(refreshButton, &QPushButton::clicked, this, &MainWindow::refreshWorkouts);
    actions->addWidget(refreshButton);
    actions->addStretch();
    layout->addLayout(actions);
    m_workoutTable = new QTableWidget(0, 3, central);
    m_workoutTable->setHorizontalHeaderLabels({"Workout", "Duration", "Source"});
    m_workoutTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_workoutTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_workoutTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_workoutTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_workoutTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_workoutTable);
    m_statusLabel = new QLabel(central);
    layout->addWidget(m_statusLabel);
    setCentralWidget(central);
    statusBar()->showMessage("Database: " + m_repository.databasePath());
}
void MainWindow::refreshWorkouts()
{
    m_workoutTable->setRowCount(0);
    QString error;
    const auto items = m_repository.workouts(&error);
    if (!error.isEmpty()) {
        QMessageBox::critical(this, "Database error", error);
        return;
    }
    for (const Workout &workout : items) {
        const int row = m_workoutTable->rowCount();
        m_workoutTable->insertRow(row);
        m_workoutTable->setItem(row, 0, new QTableWidgetItem(workout.name));
        const int minutes = workout.durationSeconds / 60;
        m_workoutTable->setItem(row, 1, new QTableWidgetItem(QString("%1:%2").arg(minutes).arg(workout.durationSeconds % 60, 2, 10, QChar('0'))));
        m_workoutTable->setItem(row, 2, new QTableWidgetItem(workout.sourcePath));
    }
    m_statusLabel->setText(QString("%1 workout(s) in your library").arg(items.size()));
}
void MainWindow::importZwo()
{
    const QString path = QFileDialog::getOpenFileName(this, "Import workout", {}, "Zwift workouts (*.zwo)");
    if (path.isEmpty()) return;
    Workout workout;
    QString error;
    if (!ZwoImporter::readFile(path, &workout, &error)) {
        QMessageBox::warning(this, "Import failed", error);
        return;
    }
    if (!m_repository.addWorkout(workout, &error)) {
        QMessageBox::critical(this, "Database error", error);
        return;
    }
    refreshWorkouts();
}
void MainWindow::editFtp()
{
    bool accepted = false;
    const int value = QInputDialog::getInt(this, "Functional Threshold Power",
        "FTP in watts:", m_repository.ftp(), 50, 1000, 1, &accepted);
    if (!accepted) return;
    QString error;
    if (!m_repository.setFtp(value, &error))
        QMessageBox::critical(this, "Could not save FTP", error);
}
