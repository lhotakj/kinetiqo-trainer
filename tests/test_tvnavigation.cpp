#include "../src/tvnavigation.h"
#include "../src/uimetrics.h"
#include "../src/homelibrarycard.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QElapsedTimer>
#include <QGridLayout>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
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

    check(fullscreenActionIconSize(320) == 34, "small screens use the library minimum screen height");
    check(fullscreenActionIconSize(720) == 50, "720p action icons match the library");
    check(fullscreenActionIconSize(1080) == 76, "1080p action icons match the library");
    check(fullscreenActionIconSize(2160) == 151, "4K action icons match the library");

    // Circular fullscreen actions retain a circular focus overlay over a state glow.
    {
        Page page = makePage(&root);
        auto *action = new QPushButton(page.content);
        const int box = fullscreenActionIconSize(720) + 12;
        action->setFixedSize(box, box);
        action->setStyleSheet(QStringLiteral("QPushButton{background:transparent;border:0;border-radius:50%;}"));
        action->setProperty("tvFocusRadius", box / 2.0);
        auto *glow = new QGraphicsDropShadowEffect(action);
        glow->setOffset(0, 0);
        glow->setBlurRadius(28);
        glow->setColor(QColor(105, 255, 148, 235));
        action->setGraphicsEffect(glow);
        page.contentLayout->addWidget(action, 0, Qt::AlignCenter);
        page.dialog->show();
        page.dialog->activateWindow();
        settle();
        action->setFocus();
        pressKey(Qt::Key_Tab); // First keyboard input reveals the existing focus.
        check(QApplication::focusWidget() == action, "keyboard mode retains the circular action focus");
        check(ringMatches(page.dialog, action), "focus ring matches the glowing action's bounds");
        check(action->graphicsEffect() == glow && glow->isEnabled(), "focus does not replace the state glow");

        QWidget *ring = ringOf(page.dialog);
        QImage image(ring->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        ring->render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
        check(qAlpha(image.pixel(box / 2, 1)) > 0, "circular focus ring paints its top edge");
        check(qAlpha(image.pixel(1, 1)) == 0, "circular focus ring leaves its corner clear");

        QMouseEvent click(QEvent::MouseButtonPress, QPointF(2, 2), QPointF(2, 2), Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page.content, &click);
        settle(60);
        page.dialog->close();
        delete page.dialog;
        settle();
    }

    // Home: image cards remain single focus/activation targets with live counts.
    {
        Page page = makePage(&root);
        auto *row = new QHBoxLayout();
        auto *workouts = new HomeLibraryCard(QStringLiteral("Workouts"), QString(), 720, page.content);
        auto *activities = new HomeLibraryCard(QStringLiteral("Activities"), QString(), 720, page.content);
        row->addWidget(workouts);
        row->addWidget(activities);
        page.contentLayout->addLayout(row);
        page.dialog->setProperty("tvInitialFocus", QVariant::fromValue<QObject *>(workouts));
        QWidget::setTabOrder(page.back, workouts);
        QWidget::setTabOrder(workouts, activities);
        int openedSection = -1;
        QObject::connect(workouts, &QPushButton::clicked, [&] { openedSection = 0; });
        QObject::connect(activities, &QPushButton::clicked, [&] { openedSection = 1; });
        workouts->setCount(12);
        activities->setCount(0);
        check(workouts->accessibleDescription().contains(QStringLiteral("12 available")), "workout count is accessible");
        check(activities->accessibleDescription().contains(QStringLiteral("0 available")), "empty activity count is accessible");
        page.dialog->show();
        page.dialog->activateWindow();
        settle();
        check(QApplication::focusWidget() == workouts, "Home starts on Workouts");
        pressKey(Qt::Key_Tab);
        check(ringMatches(page.dialog, workouts), "home card uses the shared focus ring");
        check(workouts->property("tvFocusRadius").toInt() == qRound(workouts->height() * 0.20), "card ring follows rounded corners");
        pressKey(Qt::Key_Return);
        check(openedSection == 0, "Enter opens Workouts");
        pressKey(Qt::Key_Right);
        check(QApplication::focusWidget() == activities, "Right reaches Activities");
        pressKey(Qt::Key_Select);
        check(openedSection == 1, "remote Select opens Activities");
        pressKey(Qt::Key_Left);
        pressKey(Qt::Key_Space);
        check(openedSection == 0, "Space activates a home card");
        activities->setCount(37);
        check(activities->accessibleDescription().contains(QStringLiteral("37 available")), "updated count is accessible");

        // Standalone rendering also exercises the alpha artwork path on compact/4K cards.
        QPixmap artwork(320, 180);
        artwork.fill(QColor(80, 140, 180, 160));
        QTemporaryDir images;
        check(images.isValid(), "temporary artwork directory is available");
        const QString artworkPath = images.filePath(QStringLiteral("card.png"));
        check(artwork.save(artworkPath), "temporary translucent artwork is saved");
        HomeLibraryCard preview(QStringLiteral("Activities"), artworkPath, 2160);
        preview.setCount(123456);
        for (const QSize size : {QSize(260, 180), QSize(1400, 900)}) {
            preview.resize(size);
            QImage image(size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            preview.render(&image);
            const QColor artworkPixel = image.pixelColor(size.width() / 4, size.height() / 2);
            check(artworkPixel.blue() > artworkPixel.red(), "translucent artwork renders at compact and 4K sizes");
        }

        QMouseEvent click(QEvent::MouseButtonPress, QPointF(2, 2), QPointF(2, 2), Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page.content, &click);
        page.dialog->close();
        delete page.dialog;
        settle();
    }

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

    // Setup-style telemetry tabs: each tab is reachable on its own and the
    // small switch below the tabs is reachable from the tab bar and back.
    {
        Page page = makePage(&root);
        auto *columns = new QHBoxLayout();
        auto *left = new QVBoxLayout();
        auto *leftCombo = new QComboBox(page.content);
        leftCombo->addItem(QStringLiteral("Units"));
        left->addWidget(leftCombo);
        auto *leftSwitch = new QPushButton(QStringLiteral("Audio"), page.content);
        leftSwitch->setCheckable(true);
        left->addWidget(leftSwitch);
        left->addStretch(1);
        columns->addLayout(left);
        auto *tabs = new QTabWidget(page.content);
        tabs->tabBar()->setExpanding(false);
        tabs->tabBar()->setFocusPolicy(Qt::StrongFocus);
        QPushButton *switches[3]{};
        QComboBox *styles[3]{};
        const char *names[3] = {"Power", "HR", "HRV"};
        for (int i = 0; i < 3; ++i) {
            auto *tab = new QWidget(tabs);
            auto *tabLayout = new QVBoxLayout(tab);
            auto *toggleRow = new QHBoxLayout();
            toggleRow->addWidget(new QLabel(QStringLiteral("Display a long label"), tab));
            switches[i] = new QPushButton(tab);
            switches[i]->setCheckable(true);
            switches[i]->setFixedSize(60, 30);
            toggleRow->addWidget(switches[i]);
            toggleRow->addStretch(1);
            tabLayout->addLayout(toggleRow);
            for (int r = 0; r < 2; ++r) {
                auto *row = new QHBoxLayout();
                auto *label = new QLabel(QStringLiteral("Style"), tab);
                label->setMinimumWidth(60);
                row->addWidget(label);
                auto *combo = new QComboBox(tab);
                combo->addItems({QStringLiteral("Solid line"), QStringLiteral("Dashed line")});
                combo->setMinimumWidth(320);
                row->addWidget(combo);
                row->addStretch(1);
                tabLayout->addLayout(row);
                if (r == 0) styles[i] = combo;
            }
            tabLayout->addStretch(1);
            tabs->addTab(tab, QString::fromLatin1(names[i]));
        }
        columns->addWidget(tabs, 1);
        page.contentLayout->addLayout(columns);
        page.dialog->setProperty("tvInitialFocus", QVariant::fromValue<QObject *>(tabs->tabBar()));
        page.dialog->show();
        page.dialog->activateWindow();
        settle();
        QTabBar *bar = tabs->tabBar();
        check(QApplication::focusWidget() == bar, "tab bar starts focused");
        QMouseEvent resetClick(QEvent::MouseButtonPress, QPointF(1, 1), QPointF(1, 1), Qt::LeftButton,
                               Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page.content, &resetClick);
        settle(60);
        pressKey(Qt::Key_Tab);
        check(QApplication::focusWidget() == bar, "first key reveals ring on the tab bar");
        auto ringOnTab = [&](int index) {
            const QRect tab = bar->tabRect(index);
            return ringOf(page.dialog)->isVisible() &&
                   ringOf(page.dialog)->geometry() == QRect(bar->mapTo(page.dialog, tab.topLeft()), tab.size());
        };
        check(ringOnTab(0), "ring surrounds only the current tab");
        for (int i = 0; i < 3; ++i) {
            if (i > 0) {
                bar->setFocus(Qt::OtherFocusReason);
                pressKey(Qt::Key_Right);
                check(tabs->currentIndex() == i, "Right selects the next tab");
                check(QApplication::focusWidget() == bar, "tab focus stays on the tab bar");
                check(ringOnTab(i), "ring follows the selected tab");
            }
            pressKey(Qt::Key_Down);
            check(QApplication::focusWidget() == switches[i], "Down from the tabs reaches the page switch");
            pressKey(Qt::Key_Down);
            check(QApplication::focusWidget() == styles[i], "Down from the switch reaches the first combo");
            pressKey(Qt::Key_Up);
            check(QApplication::focusWidget() == switches[i], "Up from the combo returns to the switch");
            pressKey(Qt::Key_Up);
            check(QApplication::focusWidget() == bar, "Up from the switch returns to the tabs");
        }
        pressKey(Qt::Key_Left);
        check(tabs->currentIndex() == 1, "Left selects the previous tab");
        page.dialog->close();
        delete page.dialog;
        settle();
    }

    // In-window confirmation overlay: arrows and Tab stay inside it, and
    // focus returns to the opener when it closes.
    {
        Page page = makePage(&root);
        auto *row = new QHBoxLayout();
        auto *edit = new QPushButton(QStringLiteral("Edit"), page.content);
        auto *remove = new QPushButton(QStringLiteral("Delete"), page.content);
        row->addWidget(edit);
        row->addWidget(remove);
        page.contentLayout->addLayout(row);
        auto *below = new QPushButton(QStringLiteral("Below"), page.content);
        page.contentLayout->addWidget(below);

        auto *overlay = new QWidget(page.dialog);
        overlay->setProperty("tvModal", true);
        auto *overlayLayout = new QHBoxLayout(overlay);
        auto *confirm = new QPushButton(overlay);
        confirm->setToolTip(QStringLiteral("Confirm"));
        auto *cancel = new QPushButton(overlay);
        cancel->setToolTip(QStringLiteral("Cancel"));
        overlayLayout->addWidget(confirm);
        overlayLayout->addWidget(cancel);
        overlay->hide();
        QObject::connect(remove, &QPushButton::clicked, overlay, [overlay, page] {
            overlay->setGeometry(page.dialog->rect());
            overlay->show();
            overlay->raise();
        });
        QObject::connect(cancel, &QPushButton::clicked, overlay, &QWidget::hide);

        page.dialog->show();
        page.dialog->activateWindow();
        settle();
        remove->setFocus(Qt::OtherFocusReason);
        pressKey(Qt::Key_Return);
        settle();
        check(QApplication::focusWidget() == cancel, "modal starts on its safe Cancel action");
        for (int key : {Qt::Key_Up, Qt::Key_Down, Qt::Key_Right}) {
            pressKey(key);
            check(overlay->isAncestorOf(QApplication::focusWidget()), "arrows never leave the modal");
        }
        pressKey(Qt::Key_Left);
        check(QApplication::focusWidget() == confirm, "Left moves between modal buttons");
        pressKey(Qt::Key_Tab);
        check(QApplication::focusWidget() == cancel, "Tab cycles inside the modal");
        pressKey(Qt::Key_Tab);
        check(QApplication::focusWidget() == confirm, "Tab wraps inside the modal");
        pressKey(Qt::Key_Backtab);
        check(QApplication::focusWidget() == cancel, "Shift+Tab stays inside the modal");
        edit->setFocus(Qt::OtherFocusReason);
        pressKey(Qt::Key_Down);
        check(overlay->isAncestorOf(QApplication::focusWidget()), "keys from behind the modal are pulled into it");
        cancel->setFocus(Qt::OtherFocusReason);
        pressKey(Qt::Key_Return);
        settle();
        check(!overlay->isVisible(), "Cancel closes the modal");
        check(QApplication::focusWidget() == remove, "focus returns to the control that opened the modal");
        pressKey(Qt::Key_Down);
        check(QApplication::focusWidget() == below, "normal navigation resumes after the modal");
        page.dialog->close();
        delete page.dialog;
        settle();
    }

    // Remote Back follows the page's Escape action rather than rejecting the
    // dialog directly, including when a workout-style overlay is visible.
    {
        Page page = makePage(&root);
        auto *action = new QPushButton(QStringLiteral("Action"), page.content);
        page.contentLayout->addWidget(action);
        auto *overlay = new QWidget(page.dialog);
        overlay->setProperty("tvModal", true);
        auto *overlayLayout = new QHBoxLayout(overlay);
        auto *cancel = new QPushButton(QStringLiteral("Cancel"), overlay);
        overlayLayout->addWidget(cancel);
        overlay->hide();
        int backCount = 0;
        auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), page.dialog);
        escape->setContext(Qt::WidgetWithChildrenShortcut);
        QObject::connect(escape, &QShortcut::activated, page.dialog, [&] {
            ++backCount;
            if (overlay->isVisible()) overlay->hide();
            else {
                overlay->setGeometry(page.dialog->rect());
                overlay->show();
            }
        });
        page.dialog->show();
        page.dialog->activateWindow();
        settle();
        pressKey(Qt::Key_Back);
        check(backCount == 1 && overlay->isVisible(), "Back invokes the page Escape action");
        pressKey(Qt::Key_Back);
        check(backCount == 2 && !overlay->isVisible(), "Back dismisses the active overlay through its Escape action");
        check(page.dialog->isVisible(), "Back does not directly reject the page");
        page.dialog->close();
        delete page.dialog;
        settle();
    }

    // Long combo boxes cap visible popup items, hide the outer focus ring while
    // open, and close cleanly on remote Back/OK/Enter/mouse so arrows move away.
    {
        Page page = makePage(&root);
        auto *cols = new QHBoxLayout();
        auto *leftCol = new QVBoxLayout();
        auto *combo = new QComboBox(page.content);
        for (int i = 0; i < 30; ++i)
            combo->addItem(QStringLiteral("Voice %1").arg(i + 1));
        auto *after = new QPushButton(QStringLiteral("After"), page.content);
        leftCol->addWidget(combo);
        leftCol->addWidget(after);
        auto *rightBtn = new QPushButton(QStringLiteral("Right"), page.content);
        cols->addLayout(leftCol);
        cols->addWidget(rightBtn);
        page.contentLayout->addLayout(cols);
        page.dialog->show();
        page.dialog->activateWindow();
        settle();
        check(combo->maxVisibleItems() <= 6, "combo caps visible popup items");
        check(QApplication::focusWidget() == combo, "combo starts focused");
        pressKey(Qt::Key_Select);
        settle();
        check(QApplication::activePopupWidget() != nullptr, "Select opens combo popup");
        settle(60);
        check(!ringOf(page.dialog) || !ringOf(page.dialog)->isVisible(),
              "outer focus ring is hidden while combo popup is open");
        pressKey(Qt::Key_Back);
        settle();
        check(QApplication::activePopupWidget() == nullptr, "Back closes open combo popup");
        check(page.dialog->isVisible(), "Back closing popup does not close the page");
        check(QApplication::focusWidget() == combo, "focus returns to closed combo");

        // Remote Select confirms and Right moves to the right column.
        pressKey(Qt::Key_Select);
        settle();
        check(QApplication::activePopupWidget() != nullptr, "Select reopens combo popup");
        pressKey(Qt::Key_Down);
        pressKey(Qt::Key_Select);
        settle();
        check(QApplication::activePopupWidget() == nullptr, "Select inside popup confirms and closes it");
        check(combo->currentIndex() == 1, "Down + Select inside popup selects second option");
        check(QApplication::focusWidget() == combo, "focus returns to combo after Select");
        pressKey(Qt::Key_Right);
        check(QApplication::focusWidget() == rightBtn, "Right moves from combo to right column after Select");

        // Desktop Return confirms and Right moves to the right column.
        combo->setFocus(Qt::TabFocusReason);
        settle();
        pressKey(Qt::Key_Return);
        settle();
        check(QApplication::activePopupWidget() != nullptr, "Return opens combo popup");
        pressKey(Qt::Key_Down);
        pressKey(Qt::Key_Return);
        settle();
        check(QApplication::activePopupWidget() == nullptr, "Return inside popup confirms and closes it");
        check(combo->currentIndex() == 2, "Down + Return inside popup selects third option");
        check(QApplication::focusWidget() == combo, "focus returns to combo after Return");
        pressKey(Qt::Key_Right);
        check(QApplication::focusWidget() == rightBtn, "Right moves from combo to right column after Return");

        // Mouse click on popup item returns focus to combo so Right moves immediately.
        combo->setFocus(Qt::TabFocusReason);
        settle();
        combo->showPopup();
        settle();
        if (QWidget *popup = QApplication::activePopupWidget()) {
            if (auto *list = popup->findChild<QAbstractItemView *>()) {
                const QRect itemRect = list->visualRect(list->model()->index(0, 0));
                const QPointF pt(itemRect.center());
                QMouseEvent mp(QEvent::MouseButtonPress, pt, list->mapToGlobal(pt.toPoint()),
                               Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent mr(QEvent::MouseButtonRelease, pt, list->mapToGlobal(pt.toPoint()),
                               Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(list->viewport(), &mp);
                QApplication::sendEvent(list->viewport(), &mr);
                settle();
            }
        }
        check(QApplication::activePopupWidget() == nullptr, "Mouse click closes combo popup");
        check(QApplication::focusWidget() == combo, "focus returns to combo after mouse click");
        pressKey(Qt::Key_Right);
        check(QApplication::focusWidget() == rightBtn, "Right moves immediately after mouse selection");

        combo->setFocus(Qt::TabFocusReason);
        settle();
        pressKey(Qt::Key_Down);
        check(QApplication::focusWidget() == after, "Down moves past closed combo");
        pressKey(Qt::Key_Back);
        settle();
        check(!page.dialog->isVisible(), "Back on page without popup closes dialog");
        delete page.dialog;
        settle();
    }

    qInfo() << "TV navigation tests passed";
    return 0;
}
