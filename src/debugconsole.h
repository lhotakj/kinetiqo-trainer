#pragma once

#include "loglevel.h"

#include <QPointer>
#include <QWidget>
#include <functional>
#include <QString>
#include <QStringList>

class QKeyEvent;
class QLineEdit;
class QPlainTextEdit;
class QPropertyAnimation;
class QTimer;

// Yakuake-style drop-down debug console. It is toggled with the "`" key,
// attaches to the active top-level window, covers the top 25% of it and
// forwards entered commands to a handler.
class DebugConsole final : public QWidget {
public:
    using CommandHandler = std::function<void(const QString &command)>;
    using HistoryWriter = std::function<void(const QString &command)>;

    explicit DebugConsole(QWidget *host = nullptr);

    void setCommandHandler(const CommandHandler &handler) { m_handler = handler; }
    void setHistory(const QStringList &history);
    void setHistoryWriter(const HistoryWriter &writer) { m_historyWriter = writer; }
    void toggle(QWidget *hostWindow);
    void showOn(QWidget *hostWindow);
    void hideConsole();
    bool isOpen() const { return isVisible() && !m_hiding; }
    void appendLine(const QString &text);
    void appendError(const QString &text);
    void startLogPrint(const QString &path);
    void stopLogPrint();
    bool isLogPrintActive() const;
    void setConsoleLogLevel(LogLevel level);
    LogLevel consoleLogLevel() const { return m_consoleLogLevel; }

    // True for the key that toggles the console ("`", or the physical key
    // left of "1" on Windows when no other text field has focus).
    static bool isToggleKey(const QKeyEvent *event);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void execute();
    void navigateHistory(int delta);
    void syncGeometry();
    void returnHome();
    void appendHtml(const QString &html);
    void refreshLogTail();

    QPlainTextEdit *m_output = nullptr;
    QLineEdit *m_input = nullptr;
    QPointer<QWidget> m_home;
    QPointer<QWidget> m_host;
    QPropertyAnimation *m_animation = nullptr;
    QTimer *m_logPrintTimer = nullptr;
    QString m_logPath;
    bool m_logPrintActive = false;
    LogLevel m_consoleLogLevel = LogLevel::Debug;
    QStringList m_history;
    int m_historyIndex = -1;
    QString m_historyDraft;
    CommandHandler m_handler;
    HistoryWriter m_historyWriter;
    bool m_hiding = false;
};

// Installs an application-wide filter that toggles the console with "`".
void installDebugConsoleToggle(DebugConsole *console, QWidget *fallbackHost);
