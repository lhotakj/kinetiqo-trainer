#include "mainwindow.h"
#include <QApplication>
#include <QCoreApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("Kinetiqo");
    QCoreApplication::setApplicationName("Kinetiqo Trainer");
    QCoreApplication::setApplicationVersion(KINETIQO_TRAINER_VERSION);
    app.setWindowIcon(QIcon(":/branding/kinetiqo-logo.png"));
    MainWindow window;
    window.showFullScreen();
    return app.exec();
}
