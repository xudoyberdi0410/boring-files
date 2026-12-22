// SPDX-FileCopyrightText: 2026 Khudoberdi
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Checks the header in one row: window buttons, double click, mark in the title and frame of dialogs.
#include <QApplication>
#include <QDialog>
#include <QMainWindow>
#include <QTest>
#include <QToolBar>
#include <QWindow>
#include <cstdio>
static int bad = 0;
static void check(bool ok, const char *what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what); bad += !ok; }
int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("boringfiles");
    QMainWindow w;
    w.setWindowTitle("Test");
    auto *bar = new QToolBar(&w);
    bar->setObjectName("mainToolBar");
    bar->addAction("a");
    w.addToolBar(bar);
    w.setCentralWidget(new QWidget);
    w.resize(800, 500);
    w.show();
    if (!QTest::qWaitForWindowExposed(&w)) { std::puts("FAIL window not shown"); return 1; }
    QTest::qWait(300);
    QWidget *buttons = nullptr;
    for (QObject *o : bar->children())
        if (auto *c = qobject_cast<QWidget *>(o); c && c->x() + c->width() == bar->width() && c->height() == bar->height()) buttons = c;
    check(buttons, "window buttons are in the toolbar");
    if (!buttons) return 1;
    auto click = [&](int i) { QTest::mouseClick(buttons, Qt::LeftButton, {}, QPoint(14 + i * 38 + 18, buttons->height() / 2)); QTest::qWait(400); };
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
    check(buttons->isVisible(), "buttons survive a toolbar rebuild");
    QDialog d(&w); d.setWindowTitle("Dialog"); d.show(); QTest::qWait(200);
    check(d.windowTitle() == "Dialog", "dialog title is not marked");
    d.close();
    QTest::mousePress(buttons, Qt::LeftButton, {}, QPoint(14 + 2 * 38 + 18, 20));
    QTest::mouseRelease(buttons, Qt::LeftButton, {}, QPoint(20, 20)); QTest::qWait(100);
    check(w.isVisible(), "press on close and release elsewhere does not close");
    click(2); check(!w.isVisible(), "close button closes");
    return bad;
}
