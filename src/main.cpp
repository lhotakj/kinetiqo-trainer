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
#include <QPainter>
#include <QElapsedTimer>
#include <QPropertyAnimation>
#include <QSplashScreen>
#include <QScreen>
#include <QTimer>
#include <QEventLoop>
#include <QColor>
#include <QThread>
#include <QTextStream>
#include <cstdio>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#ifdef Q_OS_ANDROID
#include "tvnavigation.h"
#include <QFutureWatcher>
#include <QJniEnvironment>
#include <QJniObject>
#include <QPointer>
#include <QVariant>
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

    if (QCoreApplication::instance())
        QCoreApplication::instance()->setProperty("kinetiqoLogPath", g_logPath);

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

namespace {
class StartupSplash final : public QSplashScreen
{
public:
    explicit StartupSplash(const QPixmap &artwork, const QSize &screenSize)
        : QSplashScreen(QPixmap(screenSize), Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint),
          m_artwork(artwork)
    {
        setAttribute(Qt::WA_TranslucentBackground, false);
        setFixedSize(screenSize);
        m_clock.start();
        m_refreshTimer.setInterval(30);
        QObject::connect(&m_refreshTimer, &QTimer::timeout, this, [this] { update(); });
        m_refreshTimer.start();
    }

    qint64 elapsed() const { return m_clock.elapsed(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.fillRect(rect(), QColor("#090d14"));

        if (!m_artwork.isNull()) {
            // Cover the complete screen without distortion. Keep the image's top edge
            // pinned to the screen top and center it horizontally; overflow is cropped.
            const QSizeF sourceSize = m_artwork.size();
            const qreal scale = qMax(width() / sourceSize.width(), height() / sourceSize.height());
            const QSizeF scaledSize(sourceSize.width() * scale, sourceSize.height() * scale);
            const qreal x = (width() - scaledSize.width()) / 2.0;
            painter.drawPixmap(QRectF(x, 0.0, scaledSize.width(), scaledSize.height()), m_artwork, m_artwork.rect());
        }

        static const QStringList messages = {
            QStringLiteral("Checking database …"),
            QStringLiteral("Loading activities …"),
            QStringLiteral("Preparing workout library …"),
            QStringLiteral("Validating activity summaries …"),
            QStringLiteral("Preparing your training space …")
        };
        const qint64 elapsed = m_clock.elapsed();
        const int messageIndex = static_cast<int>((elapsed / 1000) % messages.size());
        const qreal phase = (elapsed % 1000) / 1000.0;
        // Smooth fade in/out within each one-second message slot.
        const qreal fade = qMin(1.0, qMin(phase / 0.18, (1.0 - phase) / 0.18));
        const int alpha = qBound(0, qRound(190.0 * fade), 190);

        QFont font = painter.font();
        font.setFamily(QStringLiteral("Inter"));
        font.setPixelSize(qMax(14, qRound(height() * 0.036)));
        font.setWeight(QFont::DemiBold);
        painter.setFont(font);
        painter.setPen(QColor(255, 255, 255, alpha));
        const int baselineCenterY = qRound(height() * 0.85); // progress text sits about 15% above the bottom edge
        painter.drawText(QRect(0, baselineCenterY - font.pixelSize(), width(), font.pixelSize() * 2),
                         Qt::AlignHCenter | Qt::AlignVCenter, messages.at(messageIndex));

        QFont versionFont(QStringLiteral("Inter"));
        versionFont.setPixelSize(qMax(10, qRound(height() * 0.0126)));
        versionFont.setWeight(QFont::Normal);
        painter.setFont(versionFont);
        painter.setPen(QColor(210, 218, 230, 150));
        const QString versionText = QStringLiteral("v") + QString::fromLatin1(KINETIQO_TRAINER_VERSION);
        const int margin = qMax(18, qRound(height() * 0.018));
        painter.drawText(QRect(margin, height() - margin - versionFont.pixelSize() * 2,
                               width() - margin * 2, versionFont.pixelSize() * 2),
                         Qt::AlignRight | Qt::AlignVCenter, versionText);
    }

private:
    QPixmap m_artwork;
    QElapsedTimer m_clock;
    QTimer m_refreshTimer;
};

#ifdef Q_OS_ANDROID
// Asks Android TV to switch the panel to its highest supported resolution
// (for example 3840x2160 on a 4K TV) at a refresh rate no lower than the
// current one. Runs on the Android UI thread; returns true when a switch was
// requested.
QFuture<QVariant> requestHighestTvDisplayMode()
{
    return QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]() -> QVariant {
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid()) return false;
        QJniObject windowManager = activity.callObjectMethod(
            "getWindowManager", "()Landroid/view/WindowManager;");
        if (!windowManager.isValid()) return false;
        QJniObject display = windowManager.callObjectMethod(
            "getDefaultDisplay", "()Landroid/view/Display;");
        if (!display.isValid()) return false;
        QJniObject currentMode = display.callObjectMethod("getMode", "()Landroid/view/Display$Mode;");
        QJniObject modes = display.callObjectMethod("getSupportedModes", "()[Landroid/view/Display$Mode;");
        if (!currentMode.isValid() || !modes.isValid()) return false;

        const jint currentId = currentMode.callMethod<jint>("getModeId");
        const qint64 currentPixels = qint64(currentMode.callMethod<jint>("getPhysicalWidth")) *
                                     currentMode.callMethod<jint>("getPhysicalHeight");
        const float currentRate = currentMode.callMethod<jfloat>("getRefreshRate");

        QJniEnvironment env;
        auto modeArray = modes.object<jobjectArray>();
        const jsize count = env->GetArrayLength(modeArray);
        jint bestId = currentId;
        qint64 bestPixels = currentPixels;
        float bestRateDelta = 0.0f;
        for (jsize i = 0; i < count; ++i) {
            QJniObject mode = QJniObject::fromLocalRef(env->GetObjectArrayElement(modeArray, i));
            if (!mode.isValid()) continue;
            const float rate = mode.callMethod<jfloat>("getRefreshRate");
            if (rate < currentRate - 0.5f) continue;
            const qint64 pixels = qint64(mode.callMethod<jint>("getPhysicalWidth")) *
                                  mode.callMethod<jint>("getPhysicalHeight");
            const float rateDelta = qAbs(rate - currentRate);
            if (pixels > bestPixels || (pixels == bestPixels && bestId != currentId && rateDelta < bestRateDelta)) {
                bestId = mode.callMethod<jint>("getModeId");
                bestPixels = pixels;
                bestRateDelta = rateDelta;
            }
        }
        if (bestId == currentId) return false;

        QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        if (!window.isValid()) return false;
        QJniObject attributes = window.callObjectMethod(
            "getAttributes", "()Landroid/view/WindowManager$LayoutParams;");
        if (!attributes.isValid()) return false;
        attributes.setField<jint>("preferredDisplayModeId", bestId);
        window.callMethod<void>("setAttributes", "(Landroid/view/WindowManager$LayoutParams;)V",
                                attributes.object());
        return true;
    });
}
#endif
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

#ifdef Q_OS_ANDROID
    // Render at the device's native pixel resolution. With Qt's automatic
    // density scaling a 4K/1080p TV (density 2-4) gets a tiny logical
    // screen (for example 960x540) and every image is upscaled and blurry.
    // All layouts are proportional to the screen height, like on desktop.
    qputenv("QT_ENABLE_HIGHDPI_SCALING", "0");
    // Fusion does not depend on extracted Android theme assets, so the very
    // first launch after installation behaves exactly like later launches.
    if (qEnvironmentVariableIsEmpty("QT_STYLE_OVERRIDE"))
        qputenv("QT_STYLE_OVERRIDE", "Fusion");
#endif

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

    QScreen *screen = QGuiApplication::primaryScreen();
    const QSize screenSize = screen ? screen->geometry().size() : QSize(1920, 1080);
    const QString splashResource = QStringLiteral(":/branding/splash_4k.png");
    QPixmap splashArtwork(splashResource);
    if (splashArtwork.isNull()) {
        qCritical() << "Failed to load startup splash resource:" << splashResource;
    } else {
        qInfo() << "Loaded startup splash artwork:" << splashResource
                << splashArtwork.size() << "pixels";
    }
    StartupSplash splash(splashArtwork, screenSize);
    splash.showFullScreen();
    splash.raise();
    app.processEvents(QEventLoop::AllEvents);

#ifdef Q_OS_ANDROID
    if (isAndroidTelevision() && screen) {
        // Switch a 4K TV to its native mode before the main window computes
        // its layout from the screen size. Wait (while the splash animates)
        // for the new geometry, bounded so startup never stalls.
        QEventLoop displayModeLoop;
        QPointer<QEventLoop> guardedLoop(&displayModeLoop);
        QFutureWatcher<QVariant> displayModeWatcher;
        QObject::connect(&displayModeWatcher, &QFutureWatcher<QVariant>::finished, &displayModeLoop,
                         [&displayModeWatcher, guardedLoop] {
            const bool requested = displayModeWatcher.future().resultCount() > 0 &&
                                   displayModeWatcher.result().toBool();
            qInfo() << "Android TV display mode switch requested:" << requested;
            if (!requested && guardedLoop) guardedLoop->quit();
        });
        QObject::connect(screen, &QScreen::geometryChanged, &displayModeLoop,
                         [&splash, guardedLoop](const QRect &geometry) {
            qInfo() << "Screen geometry changed after display mode switch:" << geometry;
            splash.setFixedSize(geometry.size());
            splash.showFullScreen();
            if (guardedLoop) guardedLoop->quit();
        });
        QTimer::singleShot(2500, &displayModeLoop, &QEventLoop::quit);
        displayModeWatcher.setFuture(requestHighestTvDisplayMode());
        displayModeLoop.exec();
    }
#endif

    // Constructing MainWindow performs the real startup work: WorkoutRepository
    // opens/initializes/recovers SQLite and verifies its schema/integrity; the
    // window then builds its UI and loads workouts, activities and upload states.
    MainWindow window(&splash, nullptr);

    // Keep the intro on screen for at least five seconds, but never delay startup
    // beyond that minimum once initialization has already completed.
    const qint64 remainingMs = qMax<qint64>(0, 5000 - splash.elapsed());
    if (remainingMs > 0) {
        QEventLoop minimumSplashLoop;
        QTimer::singleShot(static_cast<int>(remainingMs), &minimumSplashLoop, &QEventLoop::quit);
        minimumSplashLoop.exec();
    }

    // Paint the destination window while the always-on-top splash remains visible.
    // Finish the splash only after the main window has a rendered frame.
    window.setAttribute(Qt::WA_ShowWithoutActivating, true);
    window.showFullScreen();
    window.repaint();
    app.processEvents(QEventLoop::AllEvents);
    splash.finish(&window);
    window.setAttribute(Qt::WA_ShowWithoutActivating, false);
    window.raise();
    window.activateWindow();

    const int exitCode = app.exec();
    qInfo() << "Kinetiqo Trainer exiting; exitCode=" << exitCode;
    return exitCode;
}
