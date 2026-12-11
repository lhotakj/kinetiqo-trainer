#include "../src/tvnavigation.h"

#include <QApplication>
#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QElapsedTimer>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

void check(bool ok, const char *message)
{
    if (!ok) {
        QWidget *focus = QApplication::focusWidget();
        qWarning() << "focus:" << focus << "active window:" << QApplication::activeWindow();
        qFatal("TV navigation test failed: %s", message);
    }
}

void settle(int ms = 350)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
}

void pressKey(int key)
{
    QWidget *target = QApplication::focusWidget();
    if (!target) target = QApplication::activeWindow();
    check(target != nullptr, "a widget receives key events");
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QApplication::sendEvent(target, &press);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
    QApplication::sendEvent(target, &release);
    settle(60);
}

QWidget *ringOf(QWidget *window)
{
    return window->findChild<QWidget *>(QStringLiteral("tvFocusRing"));
}

bool ringMatches(QWidget *window, QWidget *target)
{
    QWidget *ring = ringOf(window);
    if (!ring || !ring->isVisible()) return false;
    const QRect expected(target->mapTo(window, QPoint(0, 0)), target->size());
    return ring->geometry() == expected;
}

struct Page {
    QDialog *dialog = nullptr;
    QWidget *content = nullptr;
    QVBoxLayout *contentLayout = nullptr;
    QPushButton *back = nullptr;
};

Page makePage(QWidget *root)
{
    Page page;
    page.dialog = new QDialog(root);
    page.dialog->setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    page.dialog->resize(1280, 720);
    auto *outer = new QVBoxLayout(page.dialog);
    auto *top = new QWidget(page.dialog);
    auto *topLayout = new QHBoxLayout(top);
    topLayout->addStretch(1);
    page.back = new QPushButton(QStringLiteral("<"), top);
    page.back->setToolTip(QStringLiteral("Back"));
    topLayout->addWidget(page.back);
    outer->addWidget(top);
    page.content = new QWidget(page.dialog);
    page.contentLayout = new QVBoxLayout(page.content);
    outer->addWidget(page.content, 1);
    page.dialog->setProperty("tvPage", true);
    page.dialog->setProperty("tvContentZone", QVariant::fromValue<QObject *>(page.content));
    return page;
}

} // namespace

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);


    QWidget root;
    root.resize(1280, 720);
    auto *rootLayout = new QVBoxLayout(&root);
    auto *rootButton = new QPushButton(QStringLiteral("Workouts"), &root);
    rootLayout->addWidget(rootButton);
    installTvNavigation(&root);
    root.show();
    root.activateWindow();
    settle();
    check(QApplication::focusWidget() == rootButton, "main window focuses its first control");
    check(!ringOf(&root) || !ringOf(&root)->isVisible(), "no focus ring before keyboard use on desktop");

    // Profile-style page: text fields must not trap the D-pad.
    {
        Page page = makePage(&root);
        auto *name = new QLineEdit(QStringLiteral("Rider"), page.content);
        auto *age = new QSpinBox(page.content);
        age->setRange(10, 99);
        age->setValue(40);
        auto *email = new QLineEdit(page.content);
        page.contentLayout->addWidget(name);
        page.contentLayout->addWidget(age);
        page.contentLayout->addWidget(email);
        page.dialog->show();
        page.dialog->activateWindow();
        settle();
        check(QApplication::focusWidget() == name, "page starts on first content control, not Back");

        pressKey(Qt::Key_Tab);
        check(QApplication::focusWidget() == name, "first Tab after pointer mode only reveals focus");
        check(ringMatches(page.dialog, name), "focus ring surrounds the text field");

        pressKey(Qt::Key_Down);
        check(QApplication::focusWidget() == age, "Down leaves a text field");
        check(ringMatches(page.dialog, age), "focus ring follows focus into the spin box");
        pressKey(Qt::Key_Right);
        check(age->value() == 41, "Right increases a spin box value");
        pressKey(Qt::Key_Down);
        check(QApplication::focusWidget() == email, "Down leaves a spin box");
        pressKey(Qt::Key_Up);
        pressKey(Qt::Key_Up);
        check(QApplication::focusWidget() == name, "Up returns to the first field");
        pressKey(Qt::Key_Up);
        check(QApplication::focusWidget() == page.back, "Up from the first field reaches Back");

        QMouseEvent click(QEvent::MouseButtonPress, QPointF(2, 2), QPointF(2, 2), Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page.content, &click);
        settle(60);
        check(!ringOf(page.dialog)->isVisible(), "mouse use hides the focus ring");
        page.dialog->close();
        delete page.dialog;
        settle();
    }

    // Setup-style rows: label + combo; the ring must match the combo exactly.
    {
        Page page = makePage(&root);
        QComboBox *combos[2]{};
        for (int i = 0; i < 2; ++i) {
            auto *row = new QHBoxLayout();
            row->addWidget(new QLabel(i == 0 ? QStringLiteral("Style") : QStringLiteral("Size"), page.content));
            combos[i] = new QComboBox(page.content);
            combos[i]->addItems({QStringLiteral("Small"), QStringLiteral("Medium")});
            row->addWidget(combos[i]);
            row->addStretch(1);
            page.contentLayout->addLayout(row);
        }
        page.dialog->show();
        page.dialog->activateWindow();
        settle();
        check(QApplication::focusWidget() == combos[0], "setup page starts on first combo");
        pressKey(Qt::Key_Tab);
        pressKey(Qt::Key_Down);
        check(QApplication::focusWidget() == combos[1], "Down moves between closed combo boxes");
        check(combos[0]->currentIndex() == 0, "navigating never changes a closed combo value");
        check(ringMatches(page.dialog, combos[1]), "focus ring matches the combo geometry");
        page.dialog->close();
        delete page.dialog;
        settle();
    }

    // Device-setup-style 2x2 cards with an explicit initial focus.
    {
        Page page = makePage(&root);
        auto *grid = new QGridLayout();
        QPushButton *cards[4]{};
        for (int i = 0; i < 4; ++i) {
            cards[i] = new QPushButton(QStringLiteral("Card %1").arg(i), page.content);
            cards[i]->setMinimumHeight(160);
            grid->addWidget(cards[i], i / 2, i % 2);
        }
        page.contentLayout->addLayout(grid);
        page.dialog->setProperty("tvInitialFocus", QVariant::fromValue<QObject *>(cards[0]));
        page.dialog->show();
        page.dialog->activateWindow();
        settle();
        check(QApplication::focusWidget() == cards[0], "Heart rate card is focused first");
        check(ringMatches(page.dialog, cards[0]), "card focus ring is drawn");
        pressKey(Qt::Key_Right);
        check(QApplication::focusWidget() == cards[1], "Right moves across cards");
        pressKey(Qt::Key_Down);
        check(QApplication::focusWidget() == cards[3], "Down moves across card rows");
        page.dialog->close();
        delete page.dialog;
        settle();
    }

    // Integrations-style scroll column: buttons inside receive focus, the
    // scroll area itself never traps arrows.
    {
        Page page = makePage(&root);
        auto *scroll = new QScrollArea(page.content);
        scroll->setWidgetResizable(true);
        auto *column = new QWidget();
        auto *columnLayout = new QVBoxLayout(column);
        QPushButton *buttons[3]{};
        for (int i = 0; i < 3; ++i) {
            buttons[i] = new QPushButton(QStringLiteral("Action %1").arg(i), column);
            buttons[i]->setMinimumHeight(300);
            columnLayout->addWidget(buttons[i]);
        }
        scroll->setWidget(column);
        page.contentLayout->addWidget(scroll);
        page.dialog->show();
        page.dialog->activateWindow();
        settle();
        check(scroll->focusPolicy() == Qt::NoFocus, "scroll container with controls is not a focus stop");
        check(QApplication::focusWidget() == buttons[0], "first control inside the scroll column is focused");
        pressKey(Qt::Key_Down);
        pressKey(Qt::Key_Down);
        pressKey(Qt::Key_Down);
        check(QApplication::focusWidget() == buttons[2], "Down walks the controls inside the scroll column");
        settle(60);
        const QRect expected(buttons[2]->mapTo(page.dialog, QPoint(0, 0)), buttons[2]->size());
        check(ringOf(page.dialog)->isVisible() &&
              expected.contains(ringOf(page.dialog)->geometry()),
              "focus ring tracks a scrolled control");
        page.dialog->close();
        delete page.dialog;
        settle();
    }

    qInfo() << "TV navigation tests passed";
    return 0;
}
