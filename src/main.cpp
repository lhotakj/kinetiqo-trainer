#include "mainwindow.h"
#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QLoggingCategory>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QTextStream>

namespace {
QMutex g_logMutex;
QString g_logPath;

void logMessageHandler(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    const char *level = "INFO";
    switch (type) {
    case QtDebugMsg: level = "DBG "; break;
    case QtInfoMsg: level = "INFO"; break;
    case QtWarningMsg: level = "WARN"; break;
    case QtCriticalMsg: level = "CRIT"; break;
    case QtFatalMsg: level = "FATAL"; break;
    }
    const QString line = QString("%1 [%2] %3%4\n")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")),
             QString::fromLatin1(level),
             context.category && qstrcmp(context.category, "default") != 0
                 ? QString("[%1] ").arg(QString::fromLatin1(context.category))
                 : QString(),
             msg);

    QMutexLocker locker(&g_logMutex);
    if (!g_logPath.isEmpty()) {
        QFile file(g_logPath);
        if (file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            file.write(line.toUtf8());
        }
    }
}

void initFileLogger()
{
    const QString appDirLog = QCoreApplication::applicationDirPath() + QStringLiteral("/kinetiqo-trainer.log");
    QFile probe(appDirLog);
    if (probe.open(QIODevice::WriteOnly | QIODevice::Append)) {
        probe.close();
        g_logPath = appDirLog;
    } else {
        const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        QDir().mkpath(dataDir);
        g_logPath = dataDir + QStringLiteral("/kinetiqo-trainer.log");
    }

    // Keep log bounded across sessions by rotating if it exceeds 2 MB.
    QFileInfo info(g_logPath);
    if (info.exists() && info.size() > 2 * 1024 * 1024) {
        QFile::remove(g_logPath + QStringLiteral(".old"));
        QFile::rename(g_logPath, g_logPath + QStringLiteral(".old"));
    }

    QLoggingCategory::setFilterRules(QStringLiteral("qt.bluetooth.windows.debug=true\nqt.bluetooth.debug=true"));
    qInstallMessageHandler(logMessageHandler);
    qInfo() << "Kinetiqo Trainer started; version=" << KINETIQO_TRAINER_VERSION << "log=" << g_logPath;
}
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("Kinetiqo");
    QCoreApplication::setApplicationName("Kinetiqo Trainer");
    QCoreApplication::setApplicationVersion(KINETIQO_TRAINER_VERSION);
    initFileLogger();
    app.setWindowIcon(QIcon(":/branding/kinetiqo-logo.png"));
    MainWindow window;
    window.showFullScreen();
    return app.exec();
}
