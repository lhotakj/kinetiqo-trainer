#include "mainwindow.h"
#include <QApplication>
#include <QCoreApplication>
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("Kinetiqo");
    QCoreApplication::setApplicationName("Kinetiqo Trainer");
    QCoreApplication::setApplicationVersion(KINETIQO_TRAINER_VERSION);
    MainWindow window;
    window.show();
    return app.exec();
}
