#include "mainwindow.h"
#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QIcon>
#include <QLoggingCategory>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QSplashScreen>
#include <QPainter>
#include <QElapsedTimer>
#include <QPropertyAnimation>
#include <QThread>
#include <QTextStream>
#include <cstdio>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
enum class LogLevel {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
    Off = 4
};

QMutex g_logMutex;
QString g_logPath;
LogLevel g_minLogLevel = LogLevel::Debug;

int msgRank(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg: return static_cast<int>(LogLevel::Debug);
    case QtInfoMsg: return static_cast<int>(LogLevel::Info);
    case QtWarningMsg: return static_cast<int>(LogLevel::Warn);
    case QtCriticalMsg: return static_cast<int>(LogLevel::Error);
    case QtFatalMsg: return static_cast<int>(LogLevel::Off);
    }
    return static_cast<int>(LogLevel::Info);
}

bool parseLogLevel(const QString &raw, LogLevel *outLevel, QString *canonicalName)
{
    const QString normalized = raw.trimmed().toUpper();
    if (normalized == QStringLiteral("DEBUG") || normalized == QStringLiteral("DBG")) {
        *outLevel = LogLevel::Debug;
        *canonicalName = QStringLiteral("DEBUG");
        return true;
    }
    if (normalized == QStringLiteral("INFO")) {
        *outLevel = LogLevel::Info;
        *canonicalName = QStringLiteral("INFO");
        return true;
    }
    if (normalized == QStringLiteral("WARN") || normalized == QStringLiteral("WARNING")) {
        *outLevel = LogLevel::Warn;
        *canonicalName = QStringLiteral("WARN");
        return true;
    }
    if (normalized == QStringLiteral("ERROR") || normalized == QStringLiteral("ERR") ||
        normalized == QStringLiteral("CRITICAL") || normalized == QStringLiteral("CRIT")) {
        *outLevel = LogLevel::Error;
        *canonicalName = QStringLiteral("ERROR");
        return true;
    }
    if (normalized == QStringLiteral("OFF") || normalized == QStringLiteral("NONE")) {
        *outLevel = LogLevel::Off;
        *canonicalName = QStringLiteral("OFF");
        return true;
    }
    return false;
}

void logMessageHandler(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    if (type != QtFatalMsg && msgRank(type) < static_cast<int>(g_minLogLevel)) {
        return;
    }

    const char *level = "INFO";
    switch (type) {
    case QtDebugMsg: level = "DBG "; break;
    case QtInfoMsg: level = "INFO"; break;
    case QtWarningMsg: level = "WARN"; break;
    case QtCriticalMsg: level = "ERROR"; break;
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

QString resolveLogPath(bool createDir = true)
{
    QString logDir;
#ifdef Q_OS_WIN
    logDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/logs");
#elif defined(Q_OS_MACOS)
    logDir = QDir::homePath() + QStringLiteral("/Library/Logs/Kinetiqo Trainer");
#else
    const QString systemLogDir = QStringLiteral("/var/log/kinetiqo-trainer");
    const QFileInfo sysInfo(systemLogDir);
    if (sysInfo.exists() && sysInfo.isDir() && sysInfo.isWritable()) {
        logDir = systemLogDir;
    } else {
        QString stateHome = qEnvironmentVariable("XDG_STATE_HOME");
        if (stateHome.isEmpty()) {
            stateHome = QDir::homePath() + QStringLiteral("/.local/state");
        }
        logDir = stateHome + QStringLiteral("/kinetiqo-trainer");
    }
#endif
    if (createDir) {
        QDir().mkpath(logDir);
    }
    return logDir + QStringLiteral("/kinetiqo-trainer.log");
}

QString resolveDatabasePath()
{
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return dataDir + QStringLiteral("/kinetiqo-trainer.sqlite");
}

void initFileLogger(const QString &requestedLevel)
{
    LogLevel parsedLevel = LogLevel::Debug;
    QString canonicalLevel = QStringLiteral("DEBUG");
    const bool validLevel = requestedLevel.isEmpty()
        ? true
        : parseLogLevel(requestedLevel, &parsedLevel, &canonicalLevel);
    g_minLogLevel = parsedLevel;
    qputenv("KINETIQO_LOG_LEVEL", canonicalLevel.toUtf8());

    if (parsedLevel == LogLevel::Off) {
        g_logPath.clear();
    } else {
        g_logPath = resolveLogPath(true);

        // Keep log bounded across sessions by rotating if it exceeds 2 MB.
        QFileInfo info(g_logPath);
        if (info.exists() && info.size() > 2 * 1024 * 1024) {
            QFile::remove(g_logPath + QStringLiteral(".old"));
            QFile::rename(g_logPath, g_logPath + QStringLiteral(".old"));
        }
    }

    if (parsedLevel == LogLevel::Debug) {
        QLoggingCategory::setFilterRules(QStringLiteral(
            "qt.bluetooth.debug=true\n"
            "qt.bluetooth.windows.debug=true\n"
            "qt.bluetooth.bluez.debug=true"));
    } else {
        QLoggingCategory::setFilterRules(QStringLiteral(
            "qt.bluetooth.debug=false\n"
            "qt.bluetooth.windows.debug=false\n"
            "qt.bluetooth.bluez.debug=false"));
    }

    qInstallMessageHandler(logMessageHandler);
    if (!validLevel) {
        qWarning() << "Unrecognized log level" << requestedLevel << "- falling back to DEBUG";
    }
    qInfo() << "Kinetiqo Trainer started; version=" << KINETIQO_TRAINER_VERSION
            << "logLevel=" << canonicalLevel << "log=" << g_logPath
            << "db=" << resolveDatabasePath();
}

class StartupSplash final : public QSplashScreen
{
public:
    StartupSplash() : QSplashScreen(createPixmap())
    {
        setWindowFlag(Qt::WindowStaysOnTopHint);
        setWindowFlag(Qt::FramelessWindowHint);
    }

    void setProgress(const QStringList &completed, const QString &active)
    {
        QStringList lines;
        for (const QString &item : completed)
            lines << QStringLiteral("✓  %1").arg(item);
        if (!active.isEmpty())
            lines << QStringLiteral("◌  %1").arg(active);
        showMessage(lines.join(QLatin1Char('\n')), Qt::AlignHCenter | Qt::AlignBottom,
                    QColor(QStringLiteral("#dce5f2")));
        qApp->processEvents(QEventLoop::AllEvents, 25);
    }

private:
    static QPixmap createPixmap()
    {
        QPixmap pixmap(720, 520);
        pixmap.fill(QColor(QStringLiteral("#101318")));
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        QRadialGradient glow(QPointF(360, 205), 310);
        glow.setColorAt(0.0, QColor(55, 91, 150, 65));
        glow.setColorAt(1.0, QColor(16, 19, 24, 0));
        painter.fillRect(pixmap.rect(), glow);
        const QPixmap logo(QStringLiteral(":/branding/kinetiqo-logo.png"));
        if (!logo.isNull()) {
            const QPixmap scaled = logo.scaled(250, 250, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            painter.drawPixmap((720-scaled.width())/2, 95+(250-scaled.height())/2, scaled);
        }
        painter.setPen(QColor(QStringLiteral("#e6eaf0")));
        QFont brand(QStringLiteral("Inter"));
        brand.setPixelSize(25);
        brand.setWeight(QFont::DemiBold);
        painter.setFont(brand);
        painter.drawText(QRect(40, 365, 640, 42), Qt::AlignCenter, QStringLiteral("KINETIQO TRAINER"));
        painter.setPen(QColor(QStringLiteral("#8794a7")));
        QFont subtitle(QStringLiteral("Inter"));
        subtitle.setPixelSize(13);
        painter.setFont(subtitle);
        painter.drawText(QRect(40, 405, 640, 28), Qt::AlignCenter,
                         QStringLiteral("PREPARING YOUR TRAINING SPACE"));
        return pixmap;
    }
};

void writeCliOutput(FILE *stream, const QString &text)
{
#ifdef Q_OS_WIN
    const DWORD stdId = (stream == stderr) ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE;
    HANDLE h = GetStdHandle(stdId);
    if (h == nullptr || h == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            FILE *dummy = nullptr;
            freopen_s(&dummy, "CONOUT$", "w", stdout);
            freopen_s(&dummy, "CONOUT$", "w", stderr);
        }
    }
#endif
    const QByteArray bytes = text.toLocal8Bit();
    std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stream);
    std::fflush(stream);
}

struct CliOptions {
    QCommandLineOption help;
    QCommandLineOption version;
    QCommandLineOption info;
    QCommandLineOption logLevel;

    CliOptions()
        : help(QStringLiteral("help"))
        , version(QStringLiteral("version"))
        , info(QStringLiteral("info"),
               QStringLiteral("Show database and log file locations without starting the GUI."))
        , logLevel(QStringList{QStringLiteral("log-level"), QStringLiteral("loglevel")},
                   QStringLiteral("Set log verbosity (DEBUG, INFO, WARN, ERROR, OFF). Default: DEBUG."),
                   QStringLiteral("level"))
    {}
};

void configureCliParser(QCommandLineParser &parser, CliOptions &opts)
{
    parser.setApplicationDescription(QStringLiteral("Kinetiqo Trainer — structured indoor cycling companion"));
    opts.help = parser.addHelpOption();
    opts.version = parser.addVersionOption();
    parser.addOption(opts.info);
    parser.addOption(opts.logLevel);
}
}

int main(int argc, char *argv[])
{
    QCoreApplication::setOrganizationName("Kinetiqo");
    QCoreApplication::setApplicationName("Kinetiqo Trainer");
    QCoreApplication::setApplicationVersion(KINETIQO_TRAINER_VERSION);

    QStringList rawArgs;
    rawArgs.reserve(argc);
    for (int i = 0; i < argc; ++i) {
        rawArgs.append(QString::fromLocal8Bit(argv[i]));
    }

    {
        QCommandLineParser preParser;
        CliOptions preOpts;
        configureCliParser(preParser, preOpts);

        const bool parseOk = preParser.parse(rawArgs);
        if (!parseOk || preParser.isSet(preOpts.help) ||
            preParser.isSet(preOpts.version) || preParser.isSet(preOpts.info)) {
            QCoreApplication cliApp(argc, argv);
            QCommandLineParser parser;
            CliOptions opts;
            configureCliParser(parser, opts);
            if (!parser.parse(cliApp.arguments())) {
                writeCliOutput(stderr, parser.errorText() + QLatin1Char('\n') + parser.helpText());
                return 1;
            }
            if (parser.isSet(opts.help)) {
                writeCliOutput(stdout, parser.helpText());
                return 0;
            }
            if (parser.isSet(opts.version)) {
                writeCliOutput(stdout, QString("%1 %2\n")
                    .arg(QCoreApplication::applicationName(), QCoreApplication::applicationVersion()));
                return 0;
            }
            if (parser.isSet(opts.info)) {
                const QString dbPath = QDir::toNativeSeparators(resolveDatabasePath());
                const QString logPath = QDir::toNativeSeparators(resolveLogPath(false));
                const QString out = QString("Kinetiqo Trainer %1\nDatabase: %2\nLog file: %3\n")
                    .arg(QCoreApplication::applicationVersion(), dbPath, logPath);
                writeCliOutput(stdout, out);
                return 0;
            }
        }
    }

    QApplication app(argc, argv);
    QCommandLineParser parser;
    CliOptions opts;
    configureCliParser(parser, opts);
    parser.parse(app.arguments());

    QString requestedLevel = parser.isSet(opts.logLevel)
        ? parser.value(opts.logLevel)
        : qEnvironmentVariable("KINETIQO_LOG_LEVEL", QStringLiteral("DEBUG"));

    initFileLogger(requestedLevel);
    for (const QString &fontRes : {
             QStringLiteral(":/fonts/Inter-Regular.ttf"),
             QStringLiteral(":/fonts/Inter-Medium.ttf"),
             QStringLiteral(":/fonts/Inter-SemiBold.ttf"),
             QStringLiteral(":/fonts/Inter-Bold.ttf"),
             QStringLiteral(":/fonts/Inter-ExtraBold.ttf")}) {
        QFontDatabase::addApplicationFont(fontRes);
    }
    app.setFont(QFont(QStringLiteral("Inter")));
    app.setWindowIcon(QIcon(":/branding/kinetiqo-logo.png"));
    StartupSplash splash;
    splash.setWindowOpacity(0.0);
    splash.show();
    auto *splashFade = new QPropertyAnimation(&splash, "windowOpacity", &splash);
    splashFade->setDuration(320);
    splashFade->setStartValue(0.0);
    splashFade->setEndValue(1.0);
    splashFade->start(QAbstractAnimation::DeleteWhenStopped);
    splash.setProgress({}, QStringLiteral("Starting Kinetiqo Trainer…"));
    QElapsedTimer startupTimer;
    startupTimer.start();
    splash.setProgress({}, QStringLiteral("Opening activity database and checking integrity…"));
    MainWindow window(&splash);
    splash.setProgress({QStringLiteral("Activity database ready"), QStringLiteral("Activity library loaded"),
                        QStringLiteral("Workout library loaded"), QStringLiteral("Preparing sensors and integrations")},
                       QStringLiteral("Finishing startup…"));
    window.showFullScreen();
    const int minimumSplashMs = 1100;
    if (startupTimer.elapsed() < minimumSplashMs)
        QThread::msleep(static_cast<unsigned long>(minimumSplashMs - startupTimer.elapsed()));
    splash.finish(&window);
    const int exitCode = app.exec();
    qInfo() << "Kinetiqo Trainer exiting; exitCode=" << exitCode;
    return exitCode;
}
