#pragma once

#include <QString>
#include <QtGlobal>

enum class LogLevel {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
    Off = 4
};

inline int logMsgRank(QtMsgType type)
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

inline QString logLevelCanonicalName(LogLevel level)
{
    switch (level) {
    case LogLevel::Debug: return QStringLiteral("DEBUG");
    case LogLevel::Info: return QStringLiteral("INFO");
    case LogLevel::Warn: return QStringLiteral("WARN");
    case LogLevel::Error: return QStringLiteral("ERROR");
    case LogLevel::Off: return QStringLiteral("OFF");
    }
    return QStringLiteral("INFO");
}

inline QString logLevelOptionsText()
{
    return QStringLiteral("DEBUG|INFO|WARN|ERROR|OFF");
}

inline bool parseLogLevel(const QString &raw, LogLevel *outLevel, QString *canonicalName = nullptr)
{
    const QString normalized = raw.trimmed().toUpper();
    LogLevel parsed = LogLevel::Info;
    if (normalized == QStringLiteral("DEBUG") || normalized == QStringLiteral("DBG")) {
        parsed = LogLevel::Debug;
    } else if (normalized == QStringLiteral("INFO")) {
        parsed = LogLevel::Info;
    } else if (normalized == QStringLiteral("WARN") || normalized == QStringLiteral("WARNING")) {
        parsed = LogLevel::Warn;
    } else if (normalized == QStringLiteral("ERROR") || normalized == QStringLiteral("ERR") ||
               normalized == QStringLiteral("CRITICAL") || normalized == QStringLiteral("CRIT")) {
        parsed = LogLevel::Error;
    } else if (normalized == QStringLiteral("OFF") || normalized == QStringLiteral("NONE")) {
        parsed = LogLevel::Off;
    } else {
        return false;
    }
    if (outLevel) *outLevel = parsed;
    if (canonicalName) *canonicalName = logLevelCanonicalName(parsed);
    return true;
}

inline bool parseLogLineLevelRank(const QString &line, int *rankOut)
{
    if (!rankOut) return false;
    const qsizetype open = line.indexOf(QLatin1Char('['));
    if (open < 0) return false;
    const qsizetype close = line.indexOf(QLatin1Char(']'), open + 1);
    if (close < 0 || close - open > 8) return false;
    const QString tag = line.mid(open + 1, close - open - 1).trimmed().toUpper();
    if (tag == QStringLiteral("DBG") || tag == QStringLiteral("DEBUG")) {
        *rankOut = static_cast<int>(LogLevel::Debug);
        return true;
    }
    if (tag == QStringLiteral("INFO")) {
        *rankOut = static_cast<int>(LogLevel::Info);
        return true;
    }
    if (tag == QStringLiteral("WARN") || tag == QStringLiteral("WARNING")) {
        *rankOut = static_cast<int>(LogLevel::Warn);
        return true;
    }
    if (tag == QStringLiteral("ERROR") || tag == QStringLiteral("ERR")) {
        *rankOut = static_cast<int>(LogLevel::Error);
        return true;
    }
    if (tag == QStringLiteral("FATAL")) {
        *rankOut = static_cast<int>(LogLevel::Off);
        return true;
    }
    return false;
}
