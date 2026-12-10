#include "tvnavigation.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QKeyEvent>
#include <QList>
#include <QPoint>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QTabBar>
#include <QTextEdit>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <limits>

namespace {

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
        if (!widget || !belongsToRoot(widget)) {
            return QObject::eventFilter(watched, event);
        }

        if (event->type() == QEvent::Show) {
            prepareSubtree(widget);
            if (auto *dialog = qobject_cast<QDialog *>(widget)) {
                QPointer<QDialog> guardedDialog(dialog);
                QPointer<TvNavigationFilter> guardedFilter(this);
                QTimer::singleShot(0, dialog, [guardedFilter, guardedDialog] {
                    if (!guardedFilter || !guardedDialog || !guardedDialog->isVisible()) return;
                    QWidget *target = guardedFilter->firstDialogTarget(guardedDialog);
                    if (target) target->setFocus(Qt::OtherFocusReason);
                });
            }
        } else if (event->type() == QEvent::MouseButtonPress) {
            m_keyboardMode = false;
            if (QWidget *focused = QApplication::focusWidget()) {
                applyFocusStyle(focused, false);
            }
        } else if (event->type() == QEvent::FocusIn) {
            applyFocusStyle(widget, m_keyboardMode);
        } else if (event->type() == QEvent::FocusOut) {
            applyFocusStyle(widget, false);
        } else if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab ||
                key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter ||
                key->key() == Qt::Key_Space || isDirectionKey(key->key())) {
                m_keyboardMode = true;
                if (QWidget *focused = QApplication::focusWidget()) {
                    applyFocusStyle(focused, true);
                }
            }
            if (isDirectionKey(key->key())) {
                QWidget *current = QApplication::focusWidget();
                if (current && keepsNativeArrowHandling(current)) {
                    return QObject::eventFilter(watched, event);
                }
                QWidget *target = directionalTarget(current, key->key());
                if (target) {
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

    void prepareSubtree(QWidget *scope)
    {
        if (!scope) return;
        const auto controls = scope->findChildren<QWidget *>();
        for (QWidget *control : controls) {
            if (qobject_cast<QAbstractButton *>(control) ||
                qobject_cast<QAbstractItemView *>(control)) {
                if (control->focusPolicy() == Qt::NoFocus) {
                    control->setFocusPolicy(Qt::StrongFocus);
                }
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
        return qobject_cast<QLineEdit *>(widget) ||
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
                candidate->focusPolicy() == Qt::NoFocus) {
                continue;
            }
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
                qobject_cast<QPlainTextEdit *>(candidate);
            if (supported) candidates.append(candidate);
        }
        return candidates;
    }

    QWidget *firstDialogTarget(QDialog *dialog) const
    {
        auto candidates = focusCandidates(dialog);
        if (candidates.isEmpty()) return nullptr;

        // Prefer a safe Cancel/Back/No action when a dialog offers one.
        for (QWidget *candidate : candidates) {
            auto *button = qobject_cast<QAbstractButton *>(candidate);
            if (!button) continue;
            const QString label = (button->text() + QLatin1Char(' ') +
                                   button->toolTip()).toLower();
            if (label.contains(QStringLiteral("cancel")) ||
                label.contains(QStringLiteral("back")) ||
                label.contains(QStringLiteral("no"))) {
                return candidate;
            }
        }

        return *std::min_element(candidates.begin(), candidates.end(),
            [](QWidget *a, QWidget *b) {
                const QPoint pa = a->mapToGlobal(a->rect().center());
                const QPoint pb = b->mapToGlobal(b->rect().center());
                return pa.y() == pb.y() ? pa.x() < pb.x() : pa.y() < pb.y();
            });
    }

    QWidget *directionalTarget(QWidget *current, int key) const
    {
        QWidget *scope = m_root;
        if (QWidget *active = QApplication::activeWindow();
            active && belongsToRoot(active)) {
            scope = active;
        }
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
        if (!widget) return;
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
            selector = QStringLiteral("QAbstractButton:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QLineEdit *>(widget)) {
            selector = QStringLiteral("QLineEdit:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QComboBox *>(widget)) {
            selector = QStringLiteral("QComboBox:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QAbstractSpinBox *>(widget)) {
            selector = QStringLiteral("QAbstractSpinBox:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QAbstractItemView *>(widget)) {
            selector = QStringLiteral("QAbstractItemView:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QTabBar *>(widget)) {
            selector = QStringLiteral("QTabBar:focus{border:2px solid #65d8ff;}");
        } else if (qobject_cast<QSlider *>(widget)) {
            selector = QStringLiteral("QSlider:focus{border:2px solid #65d8ff;}");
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
    auto *filter = new TvNavigationFilter(root);
    qApp->installEventFilter(filter);
}
