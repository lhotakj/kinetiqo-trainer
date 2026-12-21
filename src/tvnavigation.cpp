#include "tvnavigation.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QHash>
#include <QInputMethod>
#include <QKeyEvent>
#include <QLineEdit>
#include <QList>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPointer>
#include <QProxyStyle>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QStyleFactory>
#include <QStyleOption>
#include <QTabBar>
#include <QTableWidget>
#include <QTabWidget>
#include <QTextCursor>
#include <QTextEdit>
#include <QTimer>
#include <QWidget>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#endif

#include <algorithm>
#include <limits>

namespace {

const QColor kFocusRingColor(0x65, 0xd8, 0xff);

#ifdef Q_OS_ANDROID
QJniObject androidContext()
{
    return QNativeInterface::QAndroidApplication::context();
}

bool androidHasSystemFeature(const char *feature)
{
    QJniObject context = androidContext();
    if (!context.isValid()) return false;
    QJniObject packageManager = context.callObjectMethod(
        "getPackageManager", "()Landroid/content/pm/PackageManager;");
    if (!packageManager.isValid()) return false;
    return packageManager.callMethod<jboolean>(
        "hasSystemFeature", "(Ljava/lang/String;)Z",
        QJniObject::fromString(QString::fromLatin1(feature)).object<jstring>());
}
#endif

bool startsInKeyboardMode()
{
#ifdef Q_OS_ANDROID
    // TV remotes and devices without a touchscreen navigate exclusively with
    // keys, so the focus ring is visible from the first frame. Touch devices
    // show it only after a key press.
    return isAndroidTelevision() || !androidHasSystemFeature("android.hardware.touchscreen");
#else
    return false;
#endif
}

class FocusRectSuppressingStyle final : public QProxyStyle {
public:
    FocusRectSuppressingStyle()
#ifdef Q_OS_ANDROID
        // The native Android widget style depends on extracted platform theme
        // assets; Fusion renders identically on phone, tablet and TV.
        : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))) {}
#else
        : QProxyStyle(nullptr) {}
#endif

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option,
                       QPainter *painter, const QWidget *widget = nullptr) const override
    {
        // Native PE_FrameFocusRect is usually a square white rectangle. Focus
        // is indicated by the shared rounded cyan focus ring overlay instead.
        if (element == PE_FrameFocusRect)
            return;
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

    int styleHint(StyleHint hint, const QStyleOption *option = nullptr,
                  const QWidget *widget = nullptr, QStyleHintReturn *returnData = nullptr) const override
    {
        if (hint == SH_ToolTip_WakeUpDelay)
            return 120; // Snappy tooltip wakeup instead of Qt's 700 ms default
        if (hint == SH_ToolTip_FallAsleepDelay)
            return 450;
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }
};

// Transparent overlay that draws the shared rounded cyan focus ring above the
// focused control. Drawing the ring as an overlay keeps it independent of
// page-specific style sheets and works for custom-painted controls.
class FocusRing final : public QWidget {
public:
    explicit FocusRing(QWidget *parent)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("tvFocusRing"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        setStyleSheet(QStringLiteral("background:transparent;border:0;"));
        hide();
    }

    // full: whole target rectangle in parent coordinates; clip: visible part.
    void setRing(const QRect &full, const QRect &clip, qreal radius)
    {
        m_full = full;
        m_radius = radius;
        setGeometry(clip);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(-pos());
        QPen pen(kFocusRingColor);
        // 3 px at 1080p, proportionally thicker on native 4K surfaces.
        const qreal penWidth = qMax<qreal>(3.0, window()->height() / 360.0);
        pen.setWidthF(penWidth);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        const qreal inset = penWidth / 2.0;
        const QRectF rect = QRectF(m_full).adjusted(inset, inset, -inset, -inset);
        const qreal radius = qBound<qreal>(0.0, m_radius - inset + 0.5,
                                           qMin(rect.width(), rect.height()) / 2.0);
        painter.drawRoundedRect(rect, radius, radius);
    }

private:
    QRect m_full;
    qreal m_radius = 8.0;
};

bool isDirectionKey(int key)
{
    return key == Qt::Key_Left || key == Qt::Key_Right ||
           key == Qt::Key_Up || key == Qt::Key_Down;
}

bool isTextInput(const QWidget *widget)
{
    return qobject_cast<const QLineEdit *>(widget) ||
           qobject_cast<const QTextEdit *>(widget) ||
           qobject_cast<const QPlainTextEdit *>(widget) ||
           qobject_cast<const QAbstractSpinBox *>(widget);
}

// Plain scroll containers (QScrollArea and friends), excluding item views and
// text editors which are interactive controls in their own right.
bool isPlainScrollArea(const QWidget *widget)
{
    return qobject_cast<const QAbstractScrollArea *>(widget) &&
           !qobject_cast<const QAbstractItemView *>(widget) &&
           !qobject_cast<const QTextEdit *>(widget) &&
           !qobject_cast<const QPlainTextEdit *>(widget);
}

bool isInteractiveType(const QWidget *widget)
{
    return qobject_cast<const QAbstractButton *>(widget) ||
           qobject_cast<const QAbstractItemView *>(widget) ||
           qobject_cast<const QComboBox *>(widget) ||
           qobject_cast<const QLineEdit *>(widget) ||
           qobject_cast<const QAbstractSpinBox *>(widget) ||
           qobject_cast<const QTabBar *>(widget) ||
           qobject_cast<const QSlider *>(widget) ||
           qobject_cast<const QTextEdit *>(widget) ||
           qobject_cast<const QPlainTextEdit *>(widget) ||
           widget->property("tvDirectionalControl").toBool() ||
           widget->property("tvFocusableControl").toBool();
}

// Inner line edits of combo/spin boxes are part of their owning control.
QWidget *controlOwner(QWidget *widget)
{
    if (!widget) return nullptr;
    if (qobject_cast<QLineEdit *>(widget)) {
        QWidget *parent = widget->parentWidget();
        if (qobject_cast<QComboBox *>(parent) || qobject_cast<QAbstractSpinBox *>(parent))
            return parent;
    }
    return widget;
}

bool isVisibleOnScreen(const QWidget *widget)
{
    return widget->isVisible() && widget->width() > 0 && widget->height() > 0;
}

bool isBasicCandidate(const QWidget *widget)
{
    if (!widget || widget->isWindow() || !isVisibleOnScreen(widget) || !widget->isEnabled() ||
        widget->focusPolicy() == Qt::NoFocus)
        return false;
    if (controlOwner(const_cast<QWidget *>(widget)) != widget)
        return false;
    return isInteractiveType(widget);
}

bool hasCandidateDescendant(const QWidget *scope)
{
    const auto widgets = scope->findChildren<QWidget *>();
    for (QWidget *widget : widgets) {
        if (isBasicCandidate(widget)) return true;
    }
    return false;
}

bool scrollAreaHasRange(const QAbstractScrollArea *area)
{
    return (area->verticalScrollBar() && area->verticalScrollBar()->maximum() > 0) ||
           (area->horizontalScrollBar() && area->horizontalScrollBar()->maximum() > 0);
}

bool isCandidate(const QWidget *widget)
{
    if (isBasicCandidate(widget)) return true;
    // A scroll container with only static content (for example a help text
    // page) is itself focusable so the remote can scroll it. Containers that
    // hold interactive controls hand focus to those controls instead.
    if (widget && !widget->isWindow() && isPlainScrollArea(widget) &&
        isVisibleOnScreen(widget) && widget->isEnabled() &&
        widget->focusPolicy() != Qt::NoFocus) {
        auto *area = static_cast<const QAbstractScrollArea *>(widget);
        return scrollAreaHasRange(area) && !hasCandidateDescendant(area);
    }
    return false;
}

// The part of a control that owns keyboard focus, in its own coordinates. A
// tab bar is focused on its current tab rather than as one large block.
QRect focusRect(const QWidget *widget)
{
    if (auto *tabBar = qobject_cast<const QTabBar *>(widget)) {
        const QRect tab = tabBar->tabRect(tabBar->currentIndex());
        if (tab.isValid()) return tab & tabBar->rect();
    }
    return widget->rect();
}

QRect globalFocusRect(const QWidget *widget)
{
    const QRect local = focusRect(widget);
    return QRect(widget->mapToGlobal(local.topLeft()), local.size());
}

qreal ringRadius(const QWidget *widget)
{
    const QVariant explicitRadius = widget->property("tvFocusRadius");
    if (explicitRadius.isValid())
        return explicitRadius.toReal();
    static const QRegularExpression radiusRe(
        QStringLiteral("border-radius\\s*:\\s*(\\d+(?:\\.\\d+)?)\\s*(px|%)?"));
    const QRegularExpressionMatch match = radiusRe.match(widget->styleSheet());
    const qreal shortSide = qMin(widget->width(), widget->height());
    if (match.hasMatch()) {
        const qreal value = match.captured(1).toDouble();
        if (match.captured(2) == QLatin1String("%"))
            return shortSide * value / 100.0;
        return value;
    }
    if (qAbs(widget->width() - widget->height()) <= 4)
        return shortSide / 2.0;
    return 8.0;
}

QWidget *readingOrderFirst(const QList<QWidget *> &candidates, QWidget *window)
{
    if (candidates.isEmpty()) return nullptr;
    const int bucket = qMax(24, (window ? window->height() : 720) / 30);
    return *std::min_element(candidates.begin(), candidates.end(),
        [bucket](QWidget *a, QWidget *b) {
            const QPoint pa = a->mapToGlobal(QPoint(0, 0));
            const QPoint pb = b->mapToGlobal(QPoint(0, 0));
            const int rowA = pa.y() / bucket;
            const int rowB = pb.y() / bucket;
            return rowA == rowB ? pa.x() < pb.x() : rowA < rowB;
        });
}

class TvNavigationFilter final : public QObject {
public:
    explicit TvNavigationFilter(QWidget *root)
        : QObject(root), m_root(root), m_keyboardMode(startsInKeyboardMode())
    {
        const auto widgets = root->findChildren<QWidget *>();
        for (QWidget *widget : widgets)
            prepareWidget(widget);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const QEvent::Type type = event->type();

        if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick ||
            type == QEvent::TouchBegin) {
            // Pointer interaction hides the keyboard focus ring until the
            // next Tab, arrow or remote key press.
            if (m_keyboardMode) {
                m_keyboardMode = false;
                updateRing();
            }
            return QObject::eventFilter(watched, event);
        }

        if (type != QEvent::KeyPress && type != QEvent::FocusIn && type != QEvent::FocusOut &&
            type != QEvent::Show && type != QEvent::Hide && type != QEvent::Move &&
            type != QEvent::Resize && type != QEvent::WindowActivate)
            return QObject::eventFilter(watched, event);

        auto *widget = qobject_cast<QWidget *>(watched);
        if (!widget || widget == m_ring || !belongsToRoot(widget))
            return QObject::eventFilter(watched, event);

        switch (type) {
        case QEvent::Show:
            prepareWidget(widget);
            if (widget->isWindow() && isNavigableWindow(widget))
                scheduleInitialFocus(widget, true);
            else if (widget->windowType() == Qt::Popup) {
                if (auto *list = widget->findChild<QAbstractItemView *>())
                    list->setFocus(Qt::PopupFocusReason);
            } else if (isModalOverlay(widget))
                handleModalShown(widget);
            trackRingGeometry(widget);
            break;
        case QEvent::WindowActivate:
            if (widget->isWindow() && isNavigableWindow(widget)) {
                scheduleInitialFocus(widget, false);
                updateRingLater();
            }
            break;
        case QEvent::Hide:
            if (isModalOverlay(widget))
                handleModalHidden(widget);
            if (widget->windowType() == Qt::Popup) {
                if (auto *combo = qobject_cast<QComboBox *>(widget->parentWidget())) {
                    QPointer<QComboBox> guardedCombo(combo);
                    QPointer<TvNavigationFilter> guardedFilter(this);
                    QTimer::singleShot(0, combo, [guardedCombo, guardedFilter] {
                        if (!guardedCombo || !guardedFilter) return;
                        if (!guardedCombo->isVisible() || !guardedCombo->isEnabled() ||
                            QApplication::activePopupWidget())
                            return;
                        QWidget *win = guardedCombo->window();
                        if (win && !win->isActiveWindow())
                            win->activateWindow();
                        if (!guardedCombo->hasFocus())
                            guardedCombo->setFocus(Qt::OtherFocusReason);
                        guardedFilter->m_comboJustClosed = true;
                        guardedFilter->updateRingLater();
                    });
                    // Android window reactivation after closing a Qt::Popup can
                    // complete asynchronously after the zero-delay timer.
                    QTimer::singleShot(60, combo, [guardedCombo, guardedFilter] {
                        if (!guardedCombo || !guardedFilter) return;
                        if (!guardedCombo->isVisible() || !guardedCombo->isEnabled() ||
                            QApplication::activePopupWidget())
                            return; // Skip focus restore on this iteration, but ring was already scheduled at 0ms
                        QWidget *win = guardedCombo->window();
                        if (win && !win->isActiveWindow())
                            win->activateWindow();
                        if (!guardedFilter->hasValidFocus(win))
                            guardedCombo->setFocus(Qt::OtherFocusReason);
                        // Ensure the ring is visible even if keyboard mode hasn't been activated yet
                        // by marking that we just closed a combo, forcing the next key to show the ring
                        if (guardedCombo->hasFocus())
                            guardedFilter->m_comboJustClosed = true;
                        guardedFilter->updateRingLater();
                    });
                }
            }
            trackRingGeometry(widget);
            break;
        case QEvent::Move:
        case QEvent::Resize:
            trackRingGeometry(widget);
            break;
        case QEvent::FocusIn:
            handleFocusIn(widget, static_cast<QFocusEvent *>(event));
            break;
        case QEvent::FocusOut:
            updateRingLater();
            break;
        case QEvent::KeyPress: {
            // Key events propagate to parents when ignored; act only once, on
            // the widget that owns focus.
            QWidget *focus = QApplication::focusWidget();
            if (focus ? widget != focus : !widget->isWindow())
                break;
            if (handleKey(focus ? focus : widget, static_cast<QKeyEvent *>(event))) {
                event->accept();
                return true;
            }
            break;
        }
        default:
            break;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    // Fullscreen pages and dialogs are separate top-level windows whose
    // parent chain leads back to the root window.
    bool belongsToRoot(const QWidget *widget) const
    {
        for (const QWidget *w = widget; w; w = w->parentWidget()) {
            if (w == m_root) return true;
        }
        return false;
    }

    static bool isNavigableWindow(const QWidget *window)
    {
        const Qt::WindowType windowType = window->windowType();
        return windowType != Qt::Popup && windowType != Qt::ToolTip &&
               windowType != Qt::SplashScreen;
    }

    void prepareWidget(QWidget *widget)
    {
        if (!widget || widget->isWindow()) return;
        if (auto *combo = qobject_cast<QComboBox *>(widget)) {
            if (combo->maxVisibleItems() > 6)
                combo->setMaxVisibleItems(6);
        }
        if (isInteractiveType(widget) && controlOwner(widget) == widget &&
            widget->focusPolicy() == Qt::NoFocus) {
            // Make every interactive control reachable by Tab/Shift+Tab, even
            // when page code accidentally assigned NoFocus.
            widget->setFocusPolicy(Qt::StrongFocus);
        }
        if (qobject_cast<QLineEdit *>(widget) || qobject_cast<QTextEdit *>(widget) ||
            qobject_cast<QPlainTextEdit *>(widget)) {
            widget->setAttribute(Qt::WA_InputMethodEnabled, true);
        }
        // Children are shown before their parent, so the controls inside a
        // scroll container are visible when it is shown. A container with
        // interactive content must not steal focus (and arrow keys) from it.
        if (isPlainScrollArea(widget) && widget->focusPolicy() != Qt::NoFocus &&
            hasCandidateDescendant(widget)) {
            widget->setFocusPolicy(Qt::NoFocus);
        }
    }

    QList<QWidget *> focusCandidates(QWidget *scope) const
    {
        QList<QWidget *> candidates;
        if (!scope) return candidates;
        QWidget *window = scope->window();
        const auto widgets = scope->findChildren<QWidget *>();
        for (QWidget *candidate : widgets) {
            if (candidate->window() != window) continue;
            if (isCandidate(candidate)) candidates.append(candidate);
        }
        return candidates;
    }

    static bool isModalOverlay(const QWidget *widget)
    {
        return widget && !widget->isWindow() && widget->property("tvModal").toBool();
    }

    // In-window overlays (confirmation prompts, countdown/FINISH banners)
    // mark themselves with tvModal=true. While one is visible, keyboard and
    // remote navigation is confined to its controls.
    static QWidget *activeModal(QWidget *window)
    {
        if (!window) return nullptr;
        QWidget *found = nullptr;
        const auto widgets = window->findChildren<QWidget *>();
        for (QWidget *widget : widgets) {
            if (widget->window() != window || !isModalOverlay(widget) || !widget->isVisible())
                continue;
            // Prefer nested modals, then the later (stacked on top) sibling.
            if (!found || !widget->isAncestorOf(found)) found = widget;
        }
        return found;
    }

    static QWidget *safeDismissButton(const QList<QWidget *> &candidates)
    {
        for (QWidget *candidate : candidates) {
            auto *button = qobject_cast<QAbstractButton *>(candidate);
            if (!button) continue;
            const QString label = (button->text() + QLatin1Char(' ') +
                                   button->toolTip()).toLower().trimmed();
            if (label.contains(QStringLiteral("cancel")) ||
                label.contains(QStringLiteral("back")) ||
                label == QStringLiteral("no") ||
                label.startsWith(QStringLiteral("no ")))
                return candidate;
        }
        return nullptr;
    }

    QWidget *initialTarget(QWidget *window) const
    {
        if (!window) return nullptr;
        if (QWidget *modal = activeModal(window)) {
            const auto candidates = focusCandidates(modal);
            if (candidates.isEmpty()) return nullptr;
            if (auto *explicitTarget = qobject_cast<QWidget *>(
                    modal->property("tvInitialFocus").value<QObject *>());
                explicitTarget && candidates.contains(explicitTarget))
                return explicitTarget;
            if (QWidget *dismiss = safeDismissButton(candidates)) return dismiss;
            return readingOrderFirst(candidates, window);
        }
        if (auto *explicitTarget = qobject_cast<QWidget *>(
                window->property("tvInitialFocus").value<QObject *>());
            explicitTarget && isCandidate(explicitTarget) && explicitTarget->window() == window) {
            return explicitTarget;
        }

        const auto candidates = focusCandidates(window);
        if (candidates.isEmpty()) return nullptr;

        if (window->property("tvPage").toBool()) {
            // Fullscreen pages start on the first control of their content
            // instead of the shared Back button in the header.
            for (const char *zoneName : {"tvContentZone", "tvBottomZone"}) {
                auto *zone = qobject_cast<QWidget *>(window->property(zoneName).value<QObject *>());
                if (!zone) continue;
                QList<QWidget *> inZone;
                for (QWidget *candidate : candidates) {
                    if (zone->isAncestorOf(candidate)) inZone.append(candidate);
                }
                if (!inZone.isEmpty()) return readingOrderFirst(inZone, window);
            }
            return readingOrderFirst(candidates, window);
        }

        if (qobject_cast<QDialog *>(window)) {
            // Confirmation dialogs start on a safe dismissal action.
            if (QWidget *dismiss = safeDismissButton(candidates)) return dismiss;
        }
        return readingOrderFirst(candidates, window);
    }

    bool hasValidFocus(QWidget *window) const
    {
        QWidget *focus = window ? window->focusWidget() : nullptr;
        if (!focus || focus->window() != window || !isCandidate(controlOwner(focus)))
            return false;
        QWidget *modal = activeModal(window);
        return !modal || modal->isAncestorOf(focus);
    }

    void focusInitialTarget(QWidget *window)
    {
        if (QWidget *target = initialTarget(window)) {
            target->setFocus(Qt::OtherFocusReason);
        } else if (window && !activeModal(window)) {
            // Keep the window able to receive keys while it has no controls.
            // A control-less modal (countdown banner) keeps the current focus
            // so page shortcuts such as Back still work.
            if (window->focusPolicy() == Qt::NoFocus)
                window->setFocusPolicy(Qt::StrongFocus);
            window->setFocus(Qt::OtherFocusReason);
        }
        updateRingLater();
    }

    void handleModalShown(QWidget *modal)
    {
        QWidget *focus = QApplication::focusWidget();
        if (focus && !modal->isAncestorOf(focus))
            m_modalReturnFocus.insert(modal, focus);
        scheduleInitialFocus(modal->window(), false);
    }

    void handleModalHidden(QWidget *modal)
    {
        // Restore focus to the control that opened the prompt (for example
        // the delete button) once the confirm/cancel callback has run.
        QPointer<QWidget> previous = m_modalReturnFocus.take(modal);
        QPointer<QWidget> window = modal->window();
        QPointer<TvNavigationFilter> guardedFilter(this);
        QTimer::singleShot(0, this, [guardedFilter, previous, window] {
            if (!guardedFilter || !window || !window->isVisible()) return;
            if (activeModal(window)) {
                if (!guardedFilter->hasValidFocus(window))
                    guardedFilter->focusInitialTarget(window);
                return;
            }
            if (previous && previous->window() == window && isCandidate(controlOwner(previous))) {
                previous->setFocus(Qt::OtherFocusReason);
                guardedFilter->updateRingLater();
            } else if (!guardedFilter->hasValidFocus(window)) {
                guardedFilter->focusInitialTarget(window);
            }
        });
    }

    bool handleModalTab(QWidget *modal, QWidget *focus, bool backwards)
    {
        QList<QWidget *> candidates = focusCandidates(modal);
        if (candidates.isEmpty()) return true;
        const int bucket = qMax(24, modal->window()->height() / 30);
        std::sort(candidates.begin(), candidates.end(), [bucket](QWidget *a, QWidget *b) {
            const QPoint pa = a->mapToGlobal(QPoint(0, 0));
            const QPoint pb = b->mapToGlobal(QPoint(0, 0));
            const int rowA = pa.y() / bucket;
            const int rowB = pb.y() / bucket;
            return rowA == rowB ? pa.x() < pb.x() : rowA < rowB;
        });
        const int index = candidates.indexOf(controlOwner(focus));
        const int count = static_cast<int>(candidates.size());
        const int next = index < 0 ? (backwards ? count - 1 : 0)
                                   : (index + (backwards ? count - 1 : 1)) % count;
        candidates.at(next)->setFocus(backwards ? Qt::BacktabFocusReason : Qt::TabFocusReason);
        updateRingLater();
        return true;
    }

    void scheduleInitialFocus(QWidget *window, bool force)
    {
        if (!window || !window->isWindow()) return;
        QPointer<TvNavigationFilter> guardedFilter(this);
        QPointer<QWidget> guardedWindow(window);
        auto apply = [guardedFilter, guardedWindow](bool forceFocus) {
            if (!guardedFilter || !guardedWindow || !guardedWindow->isVisible()) return;
            if (forceFocus || !guardedFilter->hasValidFocus(guardedWindow))
                guardedFilter->focusInitialTarget(guardedWindow);
        };
        // The first pass runs once layouts settle after show; the second pass
        // covers pages whose content is populated right after they appear.
        QTimer::singleShot(0, window, [apply, force] { apply(force); });
        QTimer::singleShot(250, window, [apply] { apply(false); });
    }

    void handleFocusIn(QWidget *widget, QFocusEvent *event)
    {
        if (isPlainScrollArea(widget) && hasCandidateDescendant(widget)) {
            // A scroll container that received focus through the native Tab
            // chain forwards it to its first interactive control.
            widget->setFocusPolicy(Qt::NoFocus);
            QPointer<QWidget> guarded(widget);
            QPointer<TvNavigationFilter> guardedFilter(this);
            QTimer::singleShot(0, widget, [guarded, guardedFilter] {
                if (!guarded || !guardedFilter || !guarded->hasFocus()) return;
                const auto inside = guardedFilter->focusCandidates(guarded);
                if (QWidget *target = readingOrderFirst(inside, guarded->window()))
                    target->setFocus(Qt::TabFocusReason);
            });
            return;
        }

        // Keep the focused control visible inside scrolling pages.
        for (QWidget *parent = widget->parentWidget(); parent; parent = parent->parentWidget()) {
            if (auto *scroll = qobject_cast<QScrollArea *>(parent)) {
                scroll->ensureWidgetVisible(widget, 24, 24);
                break;
            }
        }

        // Entering a table with the remote selects its first view action so
        // OK works immediately, even before the first Up/Down press.
        if (m_keyboardMode) {
            if (auto *table = qobject_cast<QTableWidget *>(widget);
                table && table->rowCount() > 0 && table->currentRow() < 0) {
                table->setCurrentCell(0, 0);
                focusTableCell(table, 0, 0);
            }
        }

#ifdef Q_OS_ANDROID
        // Moving onto a text field with the remote must not open the on-screen
        // keyboard; Select/OK opens it explicitly. Touch keeps native behavior.
        if (isTextInput(widget) && event->reason() != Qt::MouseFocusReason &&
            event->reason() != Qt::ActiveWindowFocusReason) {
            QTimer::singleShot(0, this, [] {
                if (QInputMethod *inputMethod = QGuiApplication::inputMethod())
                    inputMethod->hide();
            });
        }
#else
        Q_UNUSED(event);
#endif
        updateRingLater();
    }

    static void showSoftwareKeyboard()
    {
#ifdef Q_OS_ANDROID
        // Queue after any pending focus-in handling, which hides the keyboard.
        QTimer::singleShot(0, qApp, [] {
            if (QInputMethod *inputMethod = QGuiApplication::inputMethod())
                inputMethod->show();
        });
#endif
    }

    bool handleKey(QWidget *focus, QKeyEvent *key)
    {
        const int k = key->key();

        if (QWidget *popup = QApplication::activePopupWidget()) {
            // Combo drop-downs and menus keep native arrows; the remote's
            // Select/OK key confirms the highlighted entry and Back closes it.
            if (k == Qt::Key_Select) {
                QWidget *target = (focus && qobject_cast<QAbstractItemView *>(focus))
                    ? focus : popup->findChild<QAbstractItemView *>();
                if (!target) target = focus ? focus : popup;
                QKeyEvent pressReturn(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                QCoreApplication::sendEvent(target, &pressReturn);
                QKeyEvent releaseReturn(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
                QCoreApplication::sendEvent(target, &releaseReturn);
                return true;
            }
            if (k == Qt::Key_Back) {
                QKeyEvent escKey(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                QCoreApplication::sendEvent(focus ? focus : popup, &escKey);
                if (QApplication::activePopupWidget() == popup)
                    popup->close();
                return true;
            }
            return false;
        }

        if (k == Qt::Key_Back) {
            // Route through the focused widget and its ancestors (matching Qt's
            // key propagation) so Escape-based handlers and dialogs respond to
            // the Android TV remote Back button.
            QPointer<QWidget> target = focus ? focus : QApplication::activeWindow();
            while (target) {
                QKeyEvent press(QEvent::KeyPress, Qt::Key_Escape, key->modifiers(),
                                QString(), key->isAutoRepeat(), key->count());
                QCoreApplication::sendEvent(target, &press);
                const bool accepted = press.isAccepted();
                if (target) {
                    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Escape, key->modifiers());
                    QCoreApplication::sendEvent(target, &release);
                }
                if (accepted || !target || target->isWindow())
                    break;
                target = target->parentWidget();
            }
            return true;
        }

        const bool tabKey = k == Qt::Key_Tab || k == Qt::Key_Backtab;
        const bool activateKey = k == Qt::Key_Return || k == Qt::Key_Enter ||
                                 k == Qt::Key_Space || k == Qt::Key_Select;
        if (!tabKey && !activateKey && !isDirectionKey(k))
            return false;

        QWidget *window = focus ? focus->window() : QApplication::activeWindow();
        QWidget *modal = activeModal(window);
        if (modal && !(focus && modal->isAncestorOf(focus))) {
            // Keys never reach controls behind a visible in-window modal.
            m_keyboardMode = true;
            focusInitialTarget(window);
            return true;
        }
        const bool focusUsable = focus && !focus->isWindow() && isCandidate(controlOwner(focus));

        if (!m_keyboardMode) {
            const bool fromClosedCombo = m_comboJustClosed &&
                qobject_cast<QComboBox *>(controlOwner(focus)) != nullptr;
            m_comboJustClosed = false;
            m_keyboardMode = true;
            if ((tabKey || isDirectionKey(k)) && !focusUsable) {
                focusInitialTarget(window);
                return true;
            }
            updateRingLater();
            // The first navigation key after pointer use only reveals where
            // focus is. Arrow keys inside text keep moving the caret, and
            // arrows right after closing a combo popup move immediately.
            if (!fromClosedCombo &&
                (tabKey || (isDirectionKey(k) && !isTextInput(controlOwner(focus)))))
                return true;
        }
        m_comboJustClosed = false;

        if ((tabKey || isDirectionKey(k)) && !focusUsable && !tableAncestor(focus)) {
            focusInitialTarget(window);
            return true;
        }

        if (activateKey)
            return handleActivate(focus, k);
        if (tabKey && modal)
            return handleModalTab(modal, focus, k == Qt::Key_Backtab);
        if (tabKey)
            return handleTab(focus, k == Qt::Key_Backtab);
        return handleDirection(focus, k);
    }

    bool handleActivate(QWidget *focus, int k)
    {
        QWidget *owner = controlOwner(focus);
        if (auto *button = qobject_cast<QAbstractButton *>(owner)) {
            if (k == Qt::Key_Space) return false; // native press/release animation
            button->click();
            return true;
        }
        if (auto *combo = qobject_cast<QComboBox *>(owner)) {
            if (combo->isEditable() && combo->lineEdit()) {
                if (k != Qt::Key_Select) return false;
                combo->lineEdit()->setFocus(Qt::OtherFocusReason);
                showSoftwareKeyboard();
            } else {
                if (k == Qt::Key_Space) return false;
                combo->showPopup();
            }
            return true;
        }
        // Handle text inputs first, before the global Key_Select check.
        // Text fields handle both Key_Select (open keyboard) and Key_Return/Key_Enter (commit).
        if (isTextInput(owner)) {
            if (auto *spin = qobject_cast<QAbstractSpinBox *>(owner); spin && spin->isReadOnly())
                return true;
            if (k == Qt::Key_Select) {
                // OK/Select opens the on-screen keyboard for editing
                showSoftwareKeyboard();
                return true;
            }
            if (k == Qt::Key_Return || k == Qt::Key_Enter) {
                // Return/Enter is handled natively by the text field (commits via returnPressed signal).
                // Consume the key so it doesn't propagate to parent handlers/default buttons.
                return true;
            }
            return false;
        }
        if (k != Qt::Key_Select) return false;
        if (auto *view = qobject_cast<QAbstractItemView *>(owner);
            view && !qobject_cast<QTableWidget *>(view)) {
            const QModelIndex index = view->currentIndex();
            if (index.isValid()) {
                emit view->activated(index);
                return true;
            }
        }
        return false;
    }

    bool handleTab(QWidget *focus, bool backwards)
    {
        // Library tables expose their action buttons as an explicit Tab
        // sequence. The table itself is not a giant focusable rectangle:
        // Tab enters the first row's eye action, then walks only real
        // action buttons (including provider upload buttons) row by row.
        QTableWidget *table = tableAncestor(focus);
        if (!table) return false;
        int row = table->currentRow();
        int column = table->currentColumn();
        if (focus != table)
            tableCellForWidget(table, focus, row, column);
        const int totalCells = table->rowCount() * table->columnCount();
        const int currentPosition = (row >= 0 && column >= 0)
            ? row * table->columnCount() + column
            : (backwards ? totalCells : -1);
        const int step = backwards ? -1 : 1;
        if (focusNextTableAction(table, currentPosition + step, step))
            return true;
        return focusOutsideTable(table, backwards);
    }

    bool moveSpatially(QWidget *from, int key, bool leaveItemView = false)
    {
        QWidget *target = directionalTarget(from, key, leaveItemView);
        // Leaving a tab page upwards returns to its tab bar instead of jumping
        // to an unrelated control beside the tab widget.
        if (key == Qt::Key_Up) {
            if (QTabWidget *tabs = tabPageAncestor(from)) {
                QWidget *page = tabs->currentWidget();
                QTabBar *bar = tabs->tabBar();
                if ((!target || !page->isAncestorOf(target)) && isCandidate(bar) &&
                    tabs->tabPosition() == QTabWidget::North)
                    target = bar;
            }
        }
        if (QWidget *modal = target ? activeModal(target->window()) : nullptr;
            modal && !modal->isAncestorOf(target))
            target = nullptr;
        if (target) {
            target->setFocus(Qt::OtherFocusReason);
            return true;
        }
        return false;
    }

    static QTabWidget *tabPageAncestor(QWidget *widget)
    {
        for (QWidget *child = widget; child && !child->isWindow(); child = child->parentWidget()) {
            QWidget *parent = child->parentWidget();
            // QTabWidget pages live in an internal QStackedWidget.
            QWidget *grand = parent ? parent->parentWidget() : nullptr;
            if (auto *tabs = qobject_cast<QTabWidget *>(grand); tabs && tabs->currentWidget() == child)
                return tabs;
        }
        return nullptr;
    }

    bool handleTabBarKey(QTabBar *bar, int key)
    {
        if (key == Qt::Key_Left || key == Qt::Key_Right) {
            const int step = key == Qt::Key_Left ? -1 : 1;
            for (int i = bar->currentIndex() + step; i >= 0 && i < bar->count(); i += step) {
                if (bar->isTabEnabled(i) && bar->isTabVisible(i)) {
                    bar->setCurrentIndex(i);
                    updateRingLater();
                    return true;
                }
            }
            moveSpatially(bar, key);
            return true;
        }
        if (key == Qt::Key_Down) {
            // Enter the selected tab's page at its first control.
            if (auto *tabs = qobject_cast<QTabWidget *>(bar->parentWidget());
                tabs && tabs->tabPosition() == QTabWidget::North && tabs->currentWidget()) {
                if (QWidget *target = readingOrderFirst(focusCandidates(tabs->currentWidget()),
                                                        bar->window())) {
                    target->setFocus(Qt::OtherFocusReason);
                    return true;
                }
            }
        }
        moveSpatially(bar, key);
        return true;
    }

    static bool lineEditAtEdge(const QLineEdit *edit, int key)
    {
        if (edit->hasSelectedText()) return false;
        if (key == Qt::Key_Left) return edit->cursorPosition() == 0;
        if (key == Qt::Key_Right) return edit->cursorPosition() == edit->text().length();
        return true;
    }

    // Plain scroll containers and read-only text: Up/Down scroll natively
    // until the content edge, then move focus; Left/Right move focus.
    bool handleScrollAreaKey(QAbstractScrollArea *area, int key)
    {
        if (key == Qt::Key_Up || key == Qt::Key_Down) {
            QScrollBar *bar = area->verticalScrollBar();
            const bool atEdge = !bar || (key == Qt::Key_Up ? bar->value() <= bar->minimum()
                                                           : bar->value() >= bar->maximum());
            if (!atEdge) {
                bar->triggerAction(key == Qt::Key_Up ? QAbstractSlider::SliderSingleStepSub
                                                     : QAbstractSlider::SliderSingleStepAdd);
                return true;
            }
        }
        moveSpatially(area, key);
        return true;
    }

    bool handleEditableText(QWidget *editor, QTextCursor cursor, int key)
    {
        bool atEdge = false;
        switch (key) {
        case Qt::Key_Left:  atEdge = !cursor.hasSelection() && cursor.atStart(); break;
        case Qt::Key_Right: atEdge = !cursor.hasSelection() && cursor.atEnd(); break;
        case Qt::Key_Up:    atEdge = !cursor.movePosition(QTextCursor::Up); break;
        case Qt::Key_Down:  atEdge = !cursor.movePosition(QTextCursor::Down); break;
        default: break;
        }
        if (!atEdge) return false;
        moveSpatially(editor, key);
        return true;
    }

    bool handleDirection(QWidget *current, int k)
    {
        // A table row is a navigation mode: left/right moves across its
        // columns, up/down moves between rows, and action cells receive
        // actual button focus so OK activates the visible action.
        if (QTableWidget *table = tableAncestor(current)) {
            int row = table->currentRow();
            int column = table->currentColumn();
            if (row < 0 && table->rowCount() > 0) {
                if (k == Qt::Key_Up) {
                    moveSpatially(table, k, true);
                } else {
                    table->setCurrentCell(0, 0);
                    focusTableCell(table, 0, 0);
                }
                return true;
            }
            int nextRow = row;
            int nextColumn = column;
            switch (k) {
            case Qt::Key_Left:  --nextColumn; break;
            case Qt::Key_Right: ++nextColumn; break;
            case Qt::Key_Up:    --nextRow; break;
            case Qt::Key_Down:  ++nextRow; break;
            default: break;
            }
            const bool outsideRows = nextRow < 0 || nextRow >= table->rowCount();
            const bool outsideColumns = nextColumn < 0 || nextColumn >= table->columnCount();
            if (outsideRows || outsideColumns || table->rowCount() == 0) {
                if (!moveSpatially(table, k, true))
                    table->setFocus(Qt::OtherFocusReason);
                return true;
            }
            table->setCurrentCell(nextRow, nextColumn);
            focusTableCell(table, nextRow, nextColumn);
            return true;
        }

        QWidget *owner = controlOwner(current);
        const bool vertical = k == Qt::Key_Up || k == Qt::Key_Down;

        // Other item views retain Qt's native arrow behavior, while
        // Up/Down at their ends can continue to nearby page controls.
        if (auto *view = qobject_cast<QAbstractItemView *>(owner)) {
            const int row = view->currentIndex().row();
            const int count = view->model() ? view->model()->rowCount() : 0;
            const bool atVerticalEdge =
                (k == Qt::Key_Up && row <= 0) ||
                (k == Qt::Key_Down && count > 0 && row >= count - 1);
            if (atVerticalEdge || !vertical)
                return moveSpatially(view, k, true);
            return false;
        }

        // Custom palette widgets (color picker) own every arrow key.
        if (owner->property("tvDirectionalControl").toBool())
            return false;

        if (auto *combo = qobject_cast<QComboBox *>(owner)) {
            // Closed combo boxes never change value while navigating; Select,
            // Enter or Space opens the list where arrows choose an entry.
            if (!vertical && combo->isEditable() && combo->lineEdit() &&
                !lineEditAtEdge(combo->lineEdit(), k))
                return false;
            moveSpatially(combo, k);
            return true;
        }

        if (auto *spin = qobject_cast<QAbstractSpinBox *>(owner)) {
            // Up/Down leave the field; Left/Right decrease/increase the value.
            if (vertical)
                return moveSpatially(spin, k);
            if (!spin->isReadOnly())
                spin->stepBy(k == Qt::Key_Left ? -1 : 1);
            return true;
        }

        if (auto *edit = qobject_cast<QLineEdit *>(owner)) {
            // Up/Down always leave a single-line field; Left/Right move the
            // caret and leave the field only from its first/last position.
            if (vertical) {
                moveSpatially(edit, k);
                return true;
            }
            if (lineEditAtEdge(edit, k))
                return moveSpatially(edit, k);
            return false;
        }

        if (auto *text = qobject_cast<QTextEdit *>(owner)) {
            if (text->isReadOnly()) return handleScrollAreaKey(text, k);
            return handleEditableText(text, text->textCursor(), k);
        }
        if (auto *text = qobject_cast<QPlainTextEdit *>(owner)) {
            if (text->isReadOnly()) return handleScrollAreaKey(text, k);
            return handleEditableText(text, text->textCursor(), k);
        }

        if (auto *slider = qobject_cast<QSlider *>(owner)) {
            const bool along = (slider->orientation() == Qt::Horizontal) != vertical;
            if (along) return false;
            moveSpatially(slider, k);
            return true;
        }

        if (auto *bar = qobject_cast<QTabBar *>(owner))
            return handleTabBarKey(bar, k);

        if (isPlainScrollArea(owner))
            return handleScrollAreaKey(static_cast<QAbstractScrollArea *>(owner), k);

        // Buttons, switches and other controls: spatial D-pad movement. The
        // key is consumed even at the page edge so it never scrolls a parent.
        moveSpatially(owner, k);
        return true;
    }

    QWidget *directionalTarget(QWidget *current, int key, bool leaveItemView = false) const
    {
        QWidget *window = current ? current->window() : QApplication::activeWindow();
        if (!window) return nullptr;
        QWidget *modal = activeModal(window);
        const auto candidates = focusCandidates(modal ? modal : window);
        if (candidates.isEmpty()) return nullptr;

        if (!current || current->isWindow() || !current->isVisible())
            return readingOrderFirst(candidates, window);

        const QRect from = globalFocusRect(current);
        const QPoint origin = from.center();
        QWidget *best = nullptr;
        qreal bestScore = std::numeric_limits<qreal>::max();
        for (QWidget *candidate : candidates) {
            if (candidate == current) continue;
            if (current->isAncestorOf(candidate) &&
                (leaveItemView || !isPlainScrollArea(current)))
                continue;
            if (candidate->isAncestorOf(current)) continue;
            const QRect to = globalFocusRect(candidate);
            const QPoint point = to.center();
            const int dx = point.x() - origin.x();
            const int dy = point.y() - origin.y();
            // Cross distance is the gap between the two rectangles' extents
            // (zero when they overlap), plus a small centre offset as a
            // tie-breaker. Small controls such as switches beside a label stay
            // reachable even when a wider control lines up better by centre.
            auto gap = [](int a1, int a2, int b1, int b2) {
                return qMax(0, qMax(b1 - a2, a1 - b2));
            };
            const int gapX = gap(from.left(), from.right(), to.left(), to.right());
            const int gapY = gap(from.top(), from.bottom(), to.top(), to.bottom());
            int primary = 0;
            int cross = 0;
            switch (key) {
            case Qt::Key_Left:  primary = -dx; cross = gapY + qAbs(dy) / 4; break;
            case Qt::Key_Right: primary = dx;  cross = gapY + qAbs(dy) / 4; break;
            case Qt::Key_Up:    primary = -dy; cross = gapX + qAbs(dx) / 4; break;
            case Qt::Key_Down:  primary = dy;  cross = gapX + qAbs(dx) / 4; break;
            default: continue;
            }
            if (primary <= 0) continue;
            const qreal score = primary + cross * 2.4 +
                                (cross * cross) / qreal(primary + 1) * 0.15;
            if (score < bestScore) {
                bestScore = score;
                best = candidate;
            }
        }
        return best;
    }

    QTableWidget *tableAncestor(QWidget *widget) const
    {
        for (QWidget *parent = widget; parent && !parent->isWindow(); parent = parent->parentWidget()) {
            if (auto *table = qobject_cast<QTableWidget *>(parent))
                return table;
        }
        return nullptr;
    }

    static void focusTableCell(QTableWidget *table, int row, int column)
    {
        if (!table) return;
        if (QWidget *cell = table->cellWidget(row, column)) {
            if (auto *button = cell->findChild<QPushButton *>(); button && button->isEnabled()) {
                table->setCurrentCell(row, column);
                button->setFocus(Qt::OtherFocusReason);
                return;
            }
        }
        table->setCurrentCell(row, column);
        table->setFocus(Qt::OtherFocusReason);
    }

    static bool tableCellForWidget(QTableWidget *table, QWidget *widget, int &row, int &column)
    {
        if (!table || !widget) return false;
        for (int r = 0; r < table->rowCount(); ++r) {
            for (int c = 0; c < table->columnCount(); ++c) {
                QWidget *cell = table->cellWidget(r, c);
                if (cell && (cell == widget || cell->isAncestorOf(widget))) {
                    row = r;
                    column = c;
                    return true;
                }
            }
        }
        return false;
    }

    static bool focusNextTableAction(QTableWidget *table, int position, int step)
    {
        if (!table || step == 0) return false;
        const int total = table->rowCount() * table->columnCount();
        for (int pos = position; pos >= 0 && pos < total; pos += step) {
            const int row = pos / table->columnCount();
            const int column = pos % table->columnCount();
            QWidget *cell = table->cellWidget(row, column);
            if (!cell) continue;
            const auto buttons = cell->findChildren<QAbstractButton *>();
            for (QAbstractButton *button : buttons) {
                if (!button || !button->isVisible() || !button->isEnabled() ||
                    button->focusPolicy() == Qt::NoFocus)
                    continue;
                table->setCurrentCell(row, column);
                button->setFocus(Qt::TabFocusReason);
                return true;
            }
        }
        return false;
    }

    static bool focusOutsideTable(QTableWidget *table, bool backwards)
    {
        if (!table) return false;
        QWidget *candidate = backwards ? table->previousInFocusChain() : table->nextInFocusChain();
        QWidget *start = candidate;
        while (candidate) {
            if (candidate != table && !table->isAncestorOf(candidate) &&
                !candidate->isAncestorOf(table) && candidate->isVisible() &&
                candidate->isEnabled() && candidate->focusPolicy() != Qt::NoFocus) {
                candidate->setFocus(backwards ? Qt::BacktabFocusReason : Qt::TabFocusReason);
                return true;
            }
            candidate = backwards ? candidate->previousInFocusChain() : candidate->nextInFocusChain();
            if (candidate == start) break;
        }
        return false;
    }

    void trackRingGeometry(QWidget *widget)
    {
        if (!m_ring || !m_ring->isVisible() || !m_ringTarget) return;
        if (widget == m_ringTarget || widget->isAncestorOf(m_ringTarget))
            updateRingLater();
    }

    void updateRingLater()
    {
        if (m_ringUpdatePending) return;
        m_ringUpdatePending = true;
        QTimer::singleShot(0, this, [this] {
            m_ringUpdatePending = false;
            updateRing();
        });
    }

    void updateRing()
    {
        QWidget *target = controlOwner(QApplication::focusWidget());
        const bool inPopup = target && target->window()->windowType() == Qt::Popup;
        const bool show = m_keyboardMode && target && !target->isWindow() &&
                          !inPopup && !QApplication::activePopupWidget() &&
                          target->isVisible() && belongsToRoot(target) &&
                          !target->property("tvSuppressFocusStyle").toBool();
        if (!show) {
            m_ringTarget = nullptr;
            if (m_ring) m_ring->hide();
            return;
        }

        QWidget *window = target->window();
        if (!m_ring) {
            m_ring = new FocusRing(window);
        } else if (m_ring->parentWidget() != window) {
            m_ring->setParent(window);
        }

        const QRect local = focusRect(target);
        const QRect full(target->mapTo(window, local.topLeft()), local.size());
        QRect clip = full;
        for (QWidget *ancestor = target->parentWidget(); ancestor && ancestor != window;
             ancestor = ancestor->parentWidget()) {
            clip &= QRect(ancestor->mapTo(window, QPoint(0, 0)), ancestor->size());
        }
        clip &= window->rect();
        if (clip.isEmpty()) {
            m_ringTarget = nullptr;
            m_ring->hide();
            return;
        }

        m_ringTarget = target;
        m_ring->setRing(full, clip, ringRadius(target));
        m_ring->show();
        m_ring->raise();
    }

    QWidget *m_root = nullptr;
    QPointer<FocusRing> m_ring;
    QPointer<QWidget> m_ringTarget;
    bool m_keyboardMode = false;
    bool m_comboJustClosed = false;
    bool m_ringUpdatePending = false;
    QHash<QWidget *, QPointer<QWidget>> m_modalReturnFocus;
};

} // namespace

bool isAndroidTelevision()
{
#ifdef Q_OS_ANDROID
    static const bool television = [] {
        QJniObject context = androidContext();
        if (!context.isValid()) return false;
        QJniObject resources = context.callObjectMethod(
            "getResources", "()Landroid/content/res/Resources;");
        if (resources.isValid()) {
            QJniObject configuration = resources.callObjectMethod(
                "getConfiguration", "()Landroid/content/res/Configuration;");
            // Configuration.UI_MODE_TYPE_MASK = 0x0f, UI_MODE_TYPE_TELEVISION = 4
            if (configuration.isValid() &&
                (configuration.getField<jint>("uiMode") & 0x0f) == 4)
                return true;
        }
        return androidHasSystemFeature("android.software.leanback");
    }();
    return television;
#else
    return false;
#endif
}

void installTvNavigation(QWidget *root)
{
    if (!root || !qApp) return;
    static bool focusRectStyleInstalled = false;
    if (!focusRectStyleInstalled) {
        qApp->setStyle(new FocusRectSuppressingStyle());
        focusRectStyleInstalled = true;
    }
    auto *filter = new TvNavigationFilter(root);
    qApp->installEventFilter(filter);
}
