#include "debugconsole.h"

#include <QApplication>
#include <QEasingCurve>
#include <QFontDatabase>
#include <QFile>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPropertyAnimation>
#include <QScreen>
#include <QScrollBar>
#include <QTimer>
#include <QStringList>
#include <QTextCursor>
#include <QVBoxLayout>

namespace {
constexpr int kSlideMs = 160;

bool isTextInputWidget(const QWidget *widget)
{
    return qobject_cast<const QLineEdit *>(widget) ||
           qobject_cast<const QPlainTextEdit *>(widget) ||
           (widget && (widget->inherits("QTextEdit") || widget->inherits("QAbstractSpinBox")));
}
} // namespace

DebugConsole::DebugConsole(QWidget *host) : QWidget(host), m_home(host)
{
    setObjectName(QStringLiteral("debugConsole"));
    setAttribute(Qt::WA_NoSystemBackground, true);
    // Keyboard/remote navigation stays inside the console while it is open
    // (see tvnavigation.cpp) and starts on the command input.
    setProperty("tvModal", true);

    const int screenH = screen() ? screen()->geometry().height() : 1080;
    const int fontPx = qMax(13, qRound(screenH * 0.018));
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPixelSize(fontPx);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(6);

    m_output = new QPlainTextEdit(this);
    m_output->setReadOnly(true);
    m_output->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_output->setFont(mono);
    m_output->setFrameShape(QFrame::NoFrame);
    m_output->setAccessibleName(QStringLiteral("Debug console output"));
    m_output->setStyleSheet(QStringLiteral(
        "QPlainTextEdit{background:transparent;color:#d8e2ee;border:0;}"
        "QScrollBar:vertical{width:8px;background:rgba(255,255,255,15);border-radius:4px;}"
        "QScrollBar::handle:vertical{background:rgba(255,255,255,75);border-radius:4px;min-height:28px;}"
        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}"));
    layout->addWidget(m_output, 1);

    m_input = new QLineEdit(this);
    m_input->setFont(mono);
    m_input->setPlaceholderText(QStringLiteral("Type a command (/gps, /devices, /finish, /forward, /log, /version, /help) and press Enter"));
    m_input->setAccessibleName(QStringLiteral("Debug console command"));
    m_input->setProperty("tvFocusableControl", true);
    m_input->setProperty("tvDirectionalControl", true);
    m_input->setStyleSheet(QStringLiteral(
        "QLineEdit{background:rgba(255,255,255,18);color:#ffffff;border:1px solid rgba(255,255,255,48);"
        "border-radius:6px;padding:4px 8px;}"));
    m_input->installEventFilter(this);
    layout->addWidget(m_input);
    setProperty("tvInitialFocus", QVariant::fromValue<QObject *>(m_input));
    setFocusProxy(m_input);
    connect(m_input, &QLineEdit::returnPressed, this, [this] { execute(); });

    m_logPrintTimer = new QTimer(this);
    m_logPrintTimer->setInterval(750);
    connect(m_logPrintTimer, &QTimer::timeout, this, [this] { refreshLogTail(); });

    m_animation = new QPropertyAnimation(this, "pos", this);
    m_animation->setDuration(kSlideMs);
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_animation, &QPropertyAnimation::finished, this, [this] {
        if (m_hiding) {
            m_hiding = false;
            hide();
            returnHome();
        }
    });

    appendLine(QStringLiteral("Kinetiqo debug console. Type /help for commands; press ` to close."));
    hide();
}

bool DebugConsole::isToggleKey(const QKeyEvent *event)
{
    if (!event || event->isAutoRepeat()) return false;
    if (event->key() == Qt::Key_QuoteLeft || event->text() == QStringLiteral("`"))
        return true;
#ifdef Q_OS_WIN
    // On non-US layouts the key left of "1" (scan code 0x29) produces another
    // character; accept it while the user is not typing into a text field.
    if (event->nativeScanCode() == 0x29 && event->modifiers() == Qt::NoModifier) {
        QWidget *focus = QApplication::focusWidget();
        const bool consoleInput = focus && focus->objectName() == QStringLiteral("debugConsoleInput");
        return consoleInput || !isTextInputWidget(focus);
    }
#endif
    return false;
}

void DebugConsole::toggle(QWidget *hostWindow)
{
    if (isOpen()) hideConsole();
    else showOn(hostWindow);
}

void DebugConsole::showOn(QWidget *hostWindow)
{
    if (!hostWindow) return;
    m_input->setObjectName(QStringLiteral("debugConsoleInput"));
    if (m_host != hostWindow) {
        if (m_host) m_host->removeEventFilter(this);
        if (parentWidget() != hostWindow) setParent(hostWindow);
        m_host = hostWindow;
        m_host->installEventFilter(this);
    }
    m_hiding = false;
    m_animation->stop();
    syncGeometry();
    move(0, -height());
    show();
    raise();
    m_animation->setStartValue(QPoint(0, -height()));
    m_animation->setEndValue(QPoint(0, 0));
    m_animation->start();
    m_input->setFocus(Qt::ShortcutFocusReason);
}

void DebugConsole::hideConsole()
{
    if (!isVisible() || m_hiding) return;
    m_hiding = true;
    m_animation->stop();
    m_animation->setStartValue(pos());
    m_animation->setEndValue(QPoint(0, -height()));
    m_animation->start();
}

void DebugConsole::syncGeometry()
{
    if (!m_host) return;
    const int h = qMax(160, qRound(m_host->height() * 0.25));
    resize(m_host->width(), h);
    if (!m_animation || m_animation->state() != QAbstractAnimation::Running)
        move(0, isOpen() ? 0 : -h);
}

// Move back under the main window so a closing fullscreen page or dialog
// does not delete the console together with its children.
void DebugConsole::returnHome()
{
    if (!m_home || m_host == m_home) return;
    if (m_host) m_host->removeEventFilter(this);
    m_animation->stop();
    m_hiding = false;
    hide();
    setParent(m_home);
    hide();
    m_host = nullptr;
}

void DebugConsole::setHistory(const QStringList &history)
{
    m_history = history;
    m_historyIndex = -1;
    m_historyDraft.clear();
}

void DebugConsole::navigateHistory(int delta)
{
    if (m_history.isEmpty()) return;
    if (delta < 0) {
        if (m_historyIndex == -1) {
            m_historyDraft = m_input->text();
            m_historyIndex = m_history.size() - 1;
        } else if (m_historyIndex > 0) {
            --m_historyIndex;
        }
        m_input->setText(m_history.at(m_historyIndex));
        m_input->setCursorPosition(m_input->text().length());
    } else if (delta > 0) {
        if (m_historyIndex == -1) return;
        if (m_historyIndex + 1 < m_history.size()) {
            ++m_historyIndex;
            m_input->setText(m_history.at(m_historyIndex));
        } else {
            m_historyIndex = -1;
            m_input->setText(m_historyDraft);
        }
        m_input->setCursorPosition(m_input->text().length());
    }
}

bool DebugConsole::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_input &&
        (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride)) {
        auto *key = static_cast<QKeyEvent *>(event);
        const int k = key->key();
        if (k == Qt::Key_Up || k == Qt::Key_Down ||
            k == Qt::Key_Return || k == Qt::Key_Enter) {
            if (event->type() == QEvent::ShortcutOverride) {
                event->accept();
                return true;
            }
            if (k == Qt::Key_Up) {
                navigateHistory(-1);
                return true;
            }
            if (k == Qt::Key_Down) {
                navigateHistory(1);
                return true;
            }
            // Consume Return/Enter so parent QDialogs never activate their
            // autoDefault Back/Close button when running a console command.
            execute();
            return true;
        }
    }
    if (watched == m_host) {
        if (event->type() == QEvent::Resize)
            syncGeometry();
        else if (event->type() == QEvent::Hide && m_host != m_home)
            returnHome();
    }
    return QWidget::eventFilter(watched, event);
}

void DebugConsole::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(0, 0, 0, 205));
    p.setPen(QColor(101, 216, 255, 150));
    p.drawLine(0, height() - 1, width(), height() - 1);
}

void DebugConsole::appendHtml(const QString &html)
{
    m_output->appendHtml(html);
    if (QScrollBar *bar = m_output->verticalScrollBar())
        bar->setValue(bar->maximum());
}

void DebugConsole::appendLine(const QString &text)
{
    appendHtml(QStringLiteral("<span style=\"color:#d8e2ee;white-space:pre-wrap;\">%1</span>")
                   .arg(text.toHtmlEscaped()));
}

void DebugConsole::appendError(const QString &text)
{
    appendHtml(QStringLiteral("<span style=\"color:#ff647c;white-space:pre-wrap;\">%1</span>")
                   .arg(text.toHtmlEscaped()));
}

void DebugConsole::startLogPrint(const QString &path)
{
    if (path.trimmed().isEmpty()) {
        appendError(QStringLiteral("Application log file is not available."));
        return;
    }
    m_logPath = path;
    m_logPrintActive = true;
    refreshLogTail();
    m_logPrintTimer->start();
    appendLine(QStringLiteral("Live log output started. Use /log print stop to stop."));
}

void DebugConsole::stopLogPrint()
{
    if (!m_logPrintActive) {
        appendLine(QStringLiteral("Live log output is not running."));
        return;
    }
    m_logPrintActive = false;
    if (m_logPrintTimer) m_logPrintTimer->stop();
    appendLine(QStringLiteral("Live log output stopped."));
}

bool DebugConsole::isLogPrintActive() const
{
    return m_logPrintActive;
}

void DebugConsole::setConsoleLogLevel(LogLevel level)
{
    m_consoleLogLevel = level;
    if (m_logPrintActive) refreshLogTail();
}

void DebugConsole::refreshLogTail()
{
    if (!m_logPrintActive || m_logPath.isEmpty()) return;
    if (m_consoleLogLevel == LogLevel::Off) {
        m_output->setPlainText(QStringLiteral("Console log output level is OFF."));
        return;
    }
    QFile file(m_logPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_output->setPlainText(QStringLiteral("Unable to read log: %1").arg(file.errorString()));
        return;
    }
    constexpr qint64 MaximumReadBytes = 512 * 1024;
    const qint64 size = file.size();
    if (size > MaximumReadBytes) file.seek(size - MaximumReadBytes);
    QByteArray bytes = file.readAll();
    if (size > MaximumReadBytes) {
        const qsizetype firstNewline = bytes.indexOf('\n');
        if (firstNewline >= 0) bytes.remove(0, firstNewline + 1);
    }
    const QStringList rawLines = QString::fromUtf8(bytes).split(QLatin1Char('\n'));
    const int minRank = static_cast<int>(m_consoleLogLevel);
    QStringList lines;
    lines.reserve(rawLines.size());
    bool keepContinuation = (minRank <= static_cast<int>(LogLevel::Info));
    for (const QString &line : rawLines) {
        int rank = 0;
        if (parseLogLineLevelRank(line, &rank)) {
            keepContinuation = (rank >= minRank);
            if (keepContinuation) lines.append(line);
        } else if (keepContinuation && !line.isEmpty()) {
            lines.append(line);
        }
    }
    const int lineHeight = qMax(1, m_output->fontMetrics().lineSpacing());
    const int visibleLines = qMax(1, m_output->viewport()->height() / lineHeight);
    if (lines.size() > visibleLines) lines = lines.mid(lines.size() - visibleLines);
    m_output->setPlainText(lines.join(QLatin1Char('\n')));
    QTextCursor cursor = m_output->textCursor();
    cursor.movePosition(QTextCursor::End);
    m_output->setTextCursor(cursor);
}

void DebugConsole::execute()
{
    const QString command = m_input->text().trimmed();
    m_input->clear();
    m_historyIndex = -1;
    m_historyDraft.clear();
    if (command.isEmpty()) return;
    if (m_history.isEmpty() || m_history.constLast() != command) {
        m_history.append(command);
        constexpr int MaxMemoryHistory = 200;
        if (m_history.size() > MaxMemoryHistory)
            m_history.remove(0, m_history.size() - MaxMemoryHistory);
        if (m_historyWriter) m_historyWriter(command);
    }
    appendHtml(QStringLiteral("<span style=\"color:#65d8ff;\">&gt; %1</span>").arg(command.toHtmlEscaped()));
    if (m_handler) m_handler(command);
}

namespace {
class DebugConsoleToggleFilter final : public QObject {
public:
    DebugConsoleToggleFilter(DebugConsole *console, QWidget *fallbackHost)
        : QObject(fallbackHost), m_console(console), m_fallbackHost(fallbackHost) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride)
            return QObject::eventFilter(watched, event);
        auto *key = static_cast<QKeyEvent *>(event);
        if (!m_console || !DebugConsole::isToggleKey(key))
            return QObject::eventFilter(watched, event);
        // Key events are re-sent to parents when ignored; react only once,
        // on the widget that owns focus (or the window without focus).
        QWidget *focus = QApplication::focusWidget();
        auto *widget = qobject_cast<QWidget *>(watched);
        if (!widget || (focus ? widget != focus : !widget->isWindow()))
            return QObject::eventFilter(watched, event);
        if (event->type() == QEvent::ShortcutOverride) {
            // Claim the key so no shortcut fires; the KeyPress follows.
            event->accept();
            return true;
        }
        if (QApplication::activePopupWidget())
            return QObject::eventFilter(watched, event);
        QWidget *host = QApplication::activeWindow();
        if (!host || host->windowType() == Qt::Popup || host->windowType() == Qt::ToolTip)
            host = m_fallbackHost;
        m_console->toggle(host);
        return true;
    }

private:
    QPointer<DebugConsole> m_console;
    QPointer<QWidget> m_fallbackHost;
};
} // namespace

void installDebugConsoleToggle(DebugConsole *console, QWidget *fallbackHost)
{
    qApp->installEventFilter(new DebugConsoleToggleFilter(console, fallbackHost));
}
