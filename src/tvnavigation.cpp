#include "tvnavigation.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QGuiApplication>
#include <QInputMethod>
#include <QKeyEvent>
#include <QList>
#include <QPoint>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QProxyStyle>
#include <QStyleOption>
#include <QRadioButton>
#include <QSlider>
#include <QScrollArea>
#include <QTabBar>
#include <QTableWidget>
#include <QTextEdit>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <limits>

namespace {

class FocusRectSuppressingStyle final : public QProxyStyle {
public:
    FocusRectSuppressingStyle()
        : QProxyStyle(nullptr) {}

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option,
                       QPainter *painter, const QWidget *widget = nullptr) const override
    {
        // Native PE_FrameFocusRect is usually a square white rectangle. All
        // interactive controls use the shared rounded cyan QSS focus border.
        if (element == PE_FrameFocusRect)
            return;
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }
};

class TvNavigationFilter final : public QObject {
public:
    explicit TvNavigationFilter(QWidget *root)
        : QObject(root), m_root(root)
    {
        prepareSubtree(root);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        auto *widget = qobject_cast<QWidget *>(watched);
        if (!widget || !belongsToRoot(widget))
            return QObject::eventFilter(watched, event);

        if (event->type() == QEvent::Show) {
            prepareSubtree(widget);
#ifdef Q_OS_ANDROID
            // Android TV/phone can launch without a focused child widget.
            // Wait until the window has been shown and layouts have settled,
            // then give the first visible interactive control keyboard focus.
            if (widget == m_root)
                scheduleInitialFocus();
#endif
            if (auto *dialog = qobject_cast<QDialog *>(widget)) {
                QPointer<QDialog> guardedDialog(dialog);
                QPointer<TvNavigationFilter> guardedFilter(this);
                QTimer::singleShot(0, dialog, [guardedFilter, guardedDialog] {
                    if (!guardedFilter || !guardedDialog || !guardedDialog->isVisible()) return;
                    QWidget *target = guardedFilter->firstDialogTarget(guardedDialog);
                    if (target) target->setFocus(Qt::OtherFocusReason);
                });
            }
#ifdef Q_OS_ANDROID
        } else if (event->type() == QEvent::WindowActivate && widget == m_root) {
            // Some Android devices activate the Qt window after its Show event.
            // Retry focus assignment at activation rather than relying on startup
            // timing or requiring the user to touch the screen first.
            scheduleInitialFocus();
#endif
        } else if (event->type() == QEvent::MouseButtonPress) {
            m_keyboardMode = false;
            if (QWidget *focused = QApplication::focusWidget())
                applyFocusStyle(focused, false);
        } else if (event->type() == QEvent::FocusIn) {
            applyFocusStyle(widget, m_keyboardMode);
            // Keep focused rows visible when a remote navigates a long device
            // list inside a scroll area.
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
        } else if (event->type() == QEvent::FocusOut) {
            applyFocusStyle(widget, false);
        } else if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Back) {
                // Android TV remotes often report their Back key separately
                // from Escape. QDialog::reject() dispatches through the shared
                // fullscreen-page Back override when one is present.
                if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeWindow())) {
                    dialog->reject();
                    key->accept();
                    return true;
                }
            }
            if (key->key() == Qt::Key_Select) {
                QWidget *focused = QApplication::focusWidget();
                m_keyboardMode = true;
                if (focused) applyFocusStyle(focused, true);
                if (auto *button = qobject_cast<QAbstractButton *>(focused)) {
                    button->click();
                    key->accept();
                    return true;
                }
                if (auto *combo = qobject_cast<QComboBox *>(focused)) {
                    if (combo->isEditable() && combo->lineEdit()) {
                        combo->lineEdit()->setFocus(Qt::OtherFocusReason);
                        if (QGuiApplication::platformName() == QStringLiteral("android")) {
                            if (QInputMethod *inputMethod = QGuiApplication::inputMethod())
                                inputMethod->show();
                        }
                    } else {
                        combo->showPopup();
                    }
                    key->accept();
                    return true;
                }
                if (auto *view = qobject_cast<QAbstractItemView *>(focused);
                    view && !qobject_cast<QTableWidget *>(view)) {
                    const QModelIndex index = view->currentIndex();
                    if (index.isValid()) {
                        view->activated(index);
                        key->accept();
                        return true;
                    }
                }
                if (qobject_cast<QLineEdit *>(focused) ||
                    qobject_cast<QTextEdit *>(focused) ||
                    qobject_cast<QPlainTextEdit *>(focused) ||
                    qobject_cast<QAbstractSpinBox *>(focused)) {
                    if (QGuiApplication::platformName() == QStringLiteral("android")) {
                        if (QInputMethod *inputMethod = QGuiApplication::inputMethod())
                            inputMethod->show();
                    }
                    key->accept();
                    return true;
                }
            }
            if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab ||
                key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter ||
                key->key() == Qt::Key_Space || key->key() == Qt::Key_Select ||
                isDirectionKey(key->key())) {
                m_keyboardMode = true;
                if (QWidget *focused = QApplication::focusWidget())
                    applyFocusStyle(focused, true);
            }

            // Library tables expose their action buttons as an explicit Tab
            // sequence. The table itself is not a giant focusable rectangle:
            // Tab enters the first row's eye action, then walks only real
            // action buttons (including provider upload buttons) row by row.
            if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) {
                QWidget *focused = QApplication::focusWidget();
                if (QTableWidget *table = tableAncestor(focused)) {
                    int row = table->currentRow();
                    int column = table->currentColumn();
                    if (focused != table)
                        tableCellForWidget(table, focused, row, column);
                    const int totalCells = table->rowCount() * table->columnCount();
                    const int currentPosition = (row >= 0 && column >= 0)
                        ? row * table->columnCount() + column
                        : (key->key() == Qt::Key_Tab ? -1 : totalCells);
                    const int firstPosition = currentPosition + (key->key() == Qt::Key_Tab ? 1 : -1);
                    const int step = key->key() == Qt::Key_Tab ? 1 : -1;
                    if (focusNextTableAction(table, firstPosition, step)) {
                        key->accept();
                        return true;
                    }
                    if (focusOutsideTable(table, key->key() == Qt::Key_Backtab)) {
                        key->accept();
                        return true;
                    }
                }
            }

            if (isDirectionKey(key->key())) {
                QWidget *current = QApplication::focusWidget();

                // A table row is a navigation mode: left/right moves across its
                // columns, up/down moves between rows, and action cells receive
                // actual button focus so OK activates the visible action.
                if (QTableWidget *table = tableAncestor(current)) {
                    int row = table->currentRow();
                    int column = table->currentColumn();
                    if (row < 0 && table->rowCount() > 0) {
                        if (key->key() == Qt::Key_Up) {
                            if (QWidget *target = directionalTarget(table, key->key(), true))
                                target->setFocus(Qt::OtherFocusReason);
                        } else {
                            table->setCurrentCell(0, 0);
                            focusTableCell(table, 0, 0);
                        }
                        key->accept();
                        return true;
                    }
                    int nextRow = row;
                    int nextColumn = column;
                    switch (key->key()) {
                    case Qt::Key_Left:  --nextColumn; break;
                    case Qt::Key_Right: ++nextColumn; break;
                    case Qt::Key_Up:    --nextRow; break;
                    case Qt::Key_Down:  ++nextRow; break;
                    default: break;
                    }
                    const bool outsideRows = nextRow < 0 || nextRow >= table->rowCount();
                    const bool outsideColumns = nextColumn < 0 || nextColumn >= table->columnCount();
                    if (outsideRows || outsideColumns || table->rowCount() == 0) {
                        if (QWidget *target = directionalTarget(table, key->key(), true))
                            target->setFocus(Qt::OtherFocusReason);
                        else
                            table->setFocus(Qt::OtherFocusReason);
                        key->accept();
                        return true;
                    }
                    table->setCurrentCell(nextRow, nextColumn);
                    focusTableCell(table, nextRow, nextColumn);
                    key->accept();
                    return true;
                }

                // Other item views retain Qt's native arrow behavior, while
                // Up/Down at their ends can continue to nearby page controls.
                if (auto *view = qobject_cast<QAbstractItemView *>(current)) {
                    const int row = view->currentIndex().row();
                    const int count = view->model() ? view->model()->rowCount() : 0;
                    const bool atVerticalEdge =
                        (key->key() == Qt::Key_Up && row <= 0) ||
                        (key->key() == Qt::Key_Down && count > 0 && row >= count - 1);
                    if (atVerticalEdge) {
                        if (QWidget *target = directionalTarget(view, key->key(), true)) {
                            target->setFocus(Qt::OtherFocusReason);
                            key->accept();
                            return true;
                        }
                    }
                    return QObject::eventFilter(watched, event);
                }

                // Editable controls and the color-picker's custom palette widgets
                // own their arrow keys; other controls use spatial D-pad movement.
                if (current && keepsNativeArrowHandling(current))
                    return QObject::eventFilter(watched, event);

                if (QWidget *target = directionalTarget(current, key->key())) {
                    target->setFocus(Qt::OtherFocusReason);
                    key->accept();
                    return true;
                }
            }
        }

        return QObject::eventFilter(watched, event);
    }

private:
    bool belongsToRoot(QWidget *widget) const
    {
        return widget && m_root && (widget == m_root || m_root->isAncestorOf(widget));
    }

#ifdef Q_OS_ANDROID
    void scheduleInitialFocus()
    {
        QPointer<TvNavigationFilter> guardedFilter(this);
        QPointer<QWidget> guardedRoot(m_root);
        QTimer::singleShot(0, m_root, [guardedFilter, guardedRoot] {
            if (!guardedFilter || !guardedRoot || !guardedRoot->isVisible())
                return;

            QWidget *focused = QApplication::focusWidget();
            if (focused && guardedFilter->belongsToRoot(focused))
                return;

            const auto candidates = guardedFilter->focusCandidates(guardedRoot);
            if (!candidates.isEmpty()) {
                auto *target = *std::min_element(candidates.begin(), candidates.end(),
                    [](QWidget *a, QWidget *b) {
                        const QPoint pa = a->mapToGlobal(a->rect().center());
                        const QPoint pb = b->mapToGlobal(b->rect().center());
                        return pa.y() == pb.y() ? pa.x() < pb.x() : pa.y() < pb.y();
                    });
                target->setFocus(Qt::OtherFocusReason);
                guardedFilter->m_keyboardMode = true;
            } else {
                // Keep the top-level window able to receive D-pad events if a
                // page temporarily has no interactive child controls.
                guardedRoot->setFocusPolicy(Qt::StrongFocus);
                guardedRoot->setFocus(Qt::OtherFocusReason);
                guardedFilter->m_keyboardMode = true;
            }
        });
    }
#endif

    QTableWidget *tableAncestor(QWidget *widget) const
    {
        for (QWidget *parent = widget; parent && belongsToRoot(parent); parent = parent->parentWidget()) {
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

    bool focusOutsideTable(QTableWidget *table, bool backwards) const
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

    void prepareSubtree(QWidget *scope)
    {
        if (!scope) return;
        const auto controls = scope->findChildren<QWidget *>();
        for (QWidget *control : controls) {
            // Explicitly make every native interactive control reachable by
            // Tab/Shift+Tab, including controls whose page-specific styles or
            // constructors accidentally assigned NoFocus.
            if (qobject_cast<QAbstractButton *>(control) ||
                qobject_cast<QAbstractItemView *>(control) ||
                qobject_cast<QComboBox *>(control) ||
                qobject_cast<QLineEdit *>(control) ||
                qobject_cast<QAbstractSpinBox *>(control) ||
                qobject_cast<QTabBar *>(control) ||
                qobject_cast<QSlider *>(control) ||
                qobject_cast<QTextEdit *>(control) ||
                qobject_cast<QPlainTextEdit *>(control) ||
                control->property("tvDirectionalControl").toBool() ||
                control->property("tvFocusableControl").toBool()) {
                if (control->focusPolicy() == Qt::NoFocus)
                    control->setFocusPolicy(Qt::StrongFocus);
            }
            // Preserve Qt's native input-method path for text entry, including
            // Android's on-screen keyboard when the platform supplies one.
            if (qobject_cast<QLineEdit *>(control) ||
                qobject_cast<QTextEdit *>(control) ||
                qobject_cast<QPlainTextEdit *>(control)) {
                control->setAttribute(Qt::WA_InputMethodEnabled, true);
            }
        }
    }

    static bool isDirectionKey(int key)
    {
        return key == Qt::Key_Left || key == Qt::Key_Right ||
               key == Qt::Key_Up || key == Qt::Key_Down;
    }

    static bool keepsNativeArrowHandling(QWidget *widget)
    {
        return widget->property("tvDirectionalControl").toBool() ||
               qobject_cast<QLineEdit *>(widget) ||
               qobject_cast<QComboBox *>(widget) ||
               qobject_cast<QAbstractSpinBox *>(widget) ||
               qobject_cast<QAbstractItemView *>(widget) ||
               qobject_cast<QTabBar *>(widget) ||
               qobject_cast<QSlider *>(widget) ||
               qobject_cast<QTextEdit *>(widget) ||
               qobject_cast<QPlainTextEdit *>(widget);
    }

    QList<QWidget *> focusCandidates(QWidget *scope) const
    {
        QList<QWidget *> candidates;
        if (!scope) return candidates;
        const auto widgets = scope->findChildren<QWidget *>();
        QWidget *active = QApplication::activeWindow();
        for (QWidget *candidate : widgets) {
            if (!candidate->isVisible() || !candidate->isEnabled() ||
                candidate->focusPolicy() == Qt::NoFocus)
                continue;
            if (active && candidate->window() != active) continue;
            const bool supported =
                qobject_cast<QAbstractButton *>(candidate) ||
                qobject_cast<QLineEdit *>(candidate) ||
                qobject_cast<QComboBox *>(candidate) ||
                qobject_cast<QAbstractSpinBox *>(candidate) ||
                qobject_cast<QAbstractItemView *>(candidate) ||
                qobject_cast<QTabBar *>(candidate) ||
                qobject_cast<QSlider *>(candidate) ||
                qobject_cast<QTextEdit *>(candidate) ||
                qobject_cast<QPlainTextEdit *>(candidate) ||
                candidate->property("tvDirectionalControl").toBool() ||
                candidate->property("tvFocusableControl").toBool();
            if (supported) candidates.append(candidate);
        }
        return candidates;
    }

    QWidget *firstDialogTarget(QDialog *dialog) const
    {
        auto candidates = focusCandidates(dialog);
        if (candidates.isEmpty()) return nullptr;

        // Start on a safe dismissal action where available; otherwise use the
        // upper-left interactive control in visual reading order.
        for (QWidget *candidate : candidates) {
            auto *button = qobject_cast<QAbstractButton *>(candidate);
            if (!button) continue;
            const QString label = (button->text() + QLatin1Char(' ') +
                                   button->toolTip()).toLower();
            if (label.contains(QStringLiteral("cancel")) ||
                label.contains(QStringLiteral("back")) ||
                label == QStringLiteral("no") ||
                label.startsWith(QStringLiteral("no ")))
                return candidate;
        }

        return *std::min_element(candidates.begin(), candidates.end(),
            [](QWidget *a, QWidget *b) {
                const QPoint pa = a->mapToGlobal(a->rect().center());
                const QPoint pb = b->mapToGlobal(b->rect().center());
                return pa.y() == pb.y() ? pa.x() < pb.x() : pa.y() < pb.y();
            });
    }

    QWidget *directionalTarget(QWidget *current, int key, bool leaveItemView = false) const
    {
        QWidget *scope = m_root;
        if (QWidget *active = QApplication::activeWindow();
            active && belongsToRoot(active))
            scope = active;
        auto candidates = focusCandidates(scope);
        if (candidates.isEmpty()) return nullptr;

        if (!current || !belongsToRoot(current) || !current->isVisible()) {
            return *std::min_element(candidates.begin(), candidates.end(),
                [](QWidget *a, QWidget *b) {
                    const QPoint pa = a->mapToGlobal(a->rect().center());
                    const QPoint pb = b->mapToGlobal(b->rect().center());
                    return pa.y() == pb.y() ? pa.x() < pb.x() : pa.y() < pb.y();
                });
        }

        const QPoint origin = current->mapToGlobal(current->rect().center());
        QWidget *best = nullptr;
        qreal bestScore = std::numeric_limits<qreal>::max();
        for (QWidget *candidate : candidates) {
            if (candidate == current) continue;
            if (leaveItemView && current->isAncestorOf(candidate)) continue;
            const QPoint point = candidate->mapToGlobal(candidate->rect().center());
            const int dx = point.x() - origin.x();
            const int dy = point.y() - origin.y();
            int primary = 0;
            int cross = 0;
            switch (key) {
            case Qt::Key_Left:  primary = -dx; cross = qAbs(dy); break;
            case Qt::Key_Right: primary = dx;  cross = qAbs(dy); break;
            case Qt::Key_Up:    primary = -dy; cross = qAbs(dx); break;
            case Qt::Key_Down:  primary = dy;  cross = qAbs(dx); break;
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

    static void applyFocusStyle(QWidget *widget, bool focused)
    {
        if (!widget || widget->property("tvSuppressFocusStyle").toBool()) return;
        if (!widget->property("tvBaseStyleSaved").toBool()) {
            widget->setProperty("tvBaseStyle", widget->styleSheet());
            widget->setProperty("tvBaseStyleSaved", true);
        }
        const QString base = widget->property("tvBaseStyle").toString();
        if (!focused) {
            widget->setStyleSheet(base);
            return;
        }

        QString selector;
        if (qobject_cast<QAbstractButton *>(widget)) {
            // Use concrete selectors so page-specific QPushButton rules cannot
            // override the shared TV focus color. Keep the existing corner
            // radius while replacing white/yellow focus borders with cyan.
            selector = QStringLiteral("QPushButton:focus,QToolButton:focus,QCheckBox:focus,QRadioButton:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QLineEdit *>(widget)) {
            selector = QStringLiteral("QLineEdit:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QComboBox *>(widget)) {
            selector = QStringLiteral("QComboBox:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QAbstractSpinBox *>(widget)) {
            selector = QStringLiteral("QAbstractSpinBox:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QAbstractItemView *>(widget)) {
            selector = QStringLiteral("QAbstractItemView:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QTextEdit *>(widget)) {
            selector = QStringLiteral("QTextEdit:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QPlainTextEdit *>(widget)) {
            selector = QStringLiteral("QPlainTextEdit:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QTabBar *>(widget)) {
            selector = QStringLiteral("QTabBar:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QSlider *>(widget)) {
            selector = QStringLiteral("QSlider:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QCheckBox *>(widget) || qobject_cast<QRadioButton *>(widget)) {
            selector = QStringLiteral("QCheckBox:focus,QRadioButton:focus{outline:2px solid #65d8ff;}");
        } else if (widget->property("tvDirectionalControl").toBool() ||
                   widget->property("tvFocusableControl").toBool()) {
            selector = QStringLiteral("QWidget:focus{border:2px solid #65d8ff;}");
        } else {
            return;
        }
        widget->setStyleSheet(base + QLatin1Char('\n') + selector);
    }

    QWidget *m_root = nullptr;
    bool m_keyboardMode = false;
};

} // namespace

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
