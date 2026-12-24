// SPDX-FileCopyrightText: 2026 Khudoberdi
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Checks the header in one row: window buttons, double click, mark in the title and frame of dialogs.
// With --left the buttons are where macOS has them. KWin has read its settings before and does not notice.
#include <KConfig>
#include <KConfigGroup>
#include <QApplication>
#include <QDialog>
#include <QMainWindow>
#include <QTest>
#include <QToolBar>
#include <QToolButton>
#include <QWindow>
#include <cstdio>
static int bad = 0;
static void check(bool ok, const char *what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what); bad += !ok; }
int main(int argc, char **argv)
{
    const bool left = argc > 1 && !qstrcmp(argv[1], "--left");
    {
        KConfig config("kwinrc", KConfig::SimpleConfig);
        KConfigGroup group = config.group("org.kde.kdecoration2");
        group.writeEntry("ButtonsOnLeft", left ? "XIA" : "");
        group.writeEntry("ButtonsOnRight", left ? "" : "IAX");
        config.sync();
    }
    QApplication app(argc, argv);
    app.setApplicationName("boringfiles");
    QMainWindow w;
    w.setWindowTitle("Test");
    auto *bar = new QToolBar(&w);
    bar->setObjectName("mainToolBar");
    bar->addAction(QIcon::fromTheme("go-home"), "a");
    w.addToolBar(bar);
    w.setCentralWidget(new QWidget);
    w.resize(800, 500);
    w.show();
    if (!QTest::qWaitForWindowExposed(&w)) { std::puts("FAIL window not shown"); return 1; }
    QTest::qWait(300);
    QWidget *buttons = nullptr;
    for (QObject *o : bar->children())
        if (auto *c = qobject_cast<QWidget *>(o);
            c && c->isVisible() && (left ? c->x() == 0 : c->x() + c->width() == bar->width()) && c->height() == bar->height())
            buttons = c;
    check(buttons, "window buttons are in the toolbar");
    if (!buttons) return 1;
    // 0 minimizes, 1 maximizes, 2 closes
    auto place = [&](int i) {
        return QPoint((left ? 4 + (i + 1) % 3 * 38 : 14 + i * 38) + 18, buttons->height() / 2);
    };
    auto click = [&](int i) {
        QTest::mouseClick(buttons, Qt::LeftButton, {}, place(i));
        QTest::qWait(400);
    };
    auto apart = [&] {
        const auto others = bar->findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly);
        return std::any_of(others.begin(),
                           others.end(),
                           [](auto *b) {
                               return b->isVisible();
                           })
            && std::none_of(others.begin(), others.end(), [&](auto *b) {
                   return b->isVisible() && b->geometry().intersects(buttons->geometry());
               });
    };
    check(apart(), "the buttons of the toolbar are next to them");
    check(bar->height() < 60, "the toolbar is one row high");
    bar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    bar->setIconSize(QSize(64, 64));
    QTest::qWait(50);
    check(bar->height() > 60, "it grows with its buttons");
    bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    bar->setIconSize(QSize(16, 16));
    QTest::qWait(50);
    check(bar->height() < 60, "and shrinks with them");
    bar->setMovable(false);
    QTest::qWait(50);
    check(apart(), "also when the toolbars are locked");
    check(w.windowTitle().endsWith(QChar(0x2800)), "title is marked");
    w.setWindowTitle("Other");
    QTest::qWait(50);
    check(w.windowTitle() == QString("Other") + QChar(0x2800), "title is marked again after a change");
    check(w.windowHandle()->frameMargins().top() == 0 , "no top frame reported");
    click(1); check(w.isMaximized(), "maximize button maximizes");
    click(1); check(!w.isMaximized(), "maximize button restores");
    QTest::mouseDClick(bar, Qt::LeftButton, {}, QPoint(bar->width() / 2, 10)); QTest::qWait(400);
    check(w.isMaximized(), "double click on the toolbar maximizes");
    bar->clear(); bar->addAction("b"); QTest::qWait(50);
    check(buttons->isVisible() && apart(), "buttons survive a toolbar rebuild");
    QDialog d(&w); d.setWindowTitle("Dialog"); d.show(); QTest::qWait(200);
    check(d.windowTitle() == "Dialog", "dialog title is not marked");
    d.close();
    QTest::mousePress(buttons, Qt::LeftButton, {}, place(2));
    QTest::mouseRelease(buttons, Qt::LeftButton, {}, place(1));
    QTest::qWait(100);
    check(w.isVisible(), "press on close and release elsewhere does not close");
    click(2); check(!w.isVisible(), "close button closes");
    return bad;
}
