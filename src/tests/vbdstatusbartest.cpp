/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// The status bar starts at the left edge of the window, is shared by all views and does not show the free space.
#include "dolphin_generalsettings.h"
#include "dolphinmainwindow.h"
#include "dolphintabpage.h"
#include "dolphintabwidget.h"
#include "dolphinviewcontainer.h"
#include "statusbar/dolphinstatusbar.h"
#include "statusbar/statusbarspaceinfo.h"
#include <KSqueezedTextLabel>
#include <QTemporaryDir>
#include <QTest>
class VbdStatusBarTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    static QList<DolphinStatusBar *> shown(DolphinMainWindow &w)
    {
        QList<DolphinStatusBar *> bars;
        for (auto *bar : w.findChildren<DolphinStatusBar *>()) {
            if (bar->isVisible())
                bars << bar;
        }
        return bars;
    }
    static QString text(DolphinMainWindow &w)
    {
        const auto bars = shown(w);
        return bars.size() == 1 ? bars.first()->findChild<KSqueezedTextLabel *>()->fullText() : QStringLiteral("bars: %1").arg(bars.size());
    }
private Q_SLOTS:
    void initTestCase()
    {
        for (const auto &path : {"/one/a", "/two/a", "/two/b"})
            QVERIFY(QDir().mkpath(m_dir.path() + QLatin1String(path)));
    }
    void init()
    {
        GeneralSettings::setShowStatusBar(GeneralSettings::EnumShowStatusBar::FullWidth);
    }
    void oneBarAtTheLeftEdge()
    {
        const QUrl one = QUrl::fromLocalFile(m_dir.path() + QStringLiteral("/one")), two = QUrl::fromLocalFile(m_dir.path() + QStringLiteral("/two"));
        DolphinMainWindow w;
        w.openDirectories({one, two}, true);
        w.resize(1100, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto *tab = w.findChild<DolphinTabWidget *>()->currentTabPage();
        QVERIFY(tab->splitViewEnabled());
        tab->primaryViewContainer()->view()->setActive(true);
        QTRY_COMPARE(text(w), QStringLiteral("1 folder"));
        tab->secondaryViewContainer()->view()->setActive(true);
        QTRY_COMPARE(text(w), QStringLiteral("2 folders"));
        auto *label = shown(w).first()->findChild<KSqueezedTextLabel *>();
        QVERIFY2(label->mapTo(&w, QPoint()).x() < 40, qPrintable(QString::number(label->mapTo(&w, QPoint()).x())));
        QVERIFY(!w.findChild<StatusBarSpaceInfo *>()->isVisible());
        w.openNewTabAndActivate(one);
        QTRY_COMPARE(text(w), QStringLiteral("1 folder"));
        w.findChild<DolphinTabWidget *>()->closeTab();
        QTRY_COMPARE(text(w), QStringLiteral("2 folders"));
        tab->setSplitViewEnabled(false, WithoutAnimation);
        QTRY_COMPARE(shown(w).size(), 1);
        QTest::qWait(100); // removed views
        QCOMPARE(w.findChildren<DolphinStatusBar *>().size(), 1);
    }
    void modeCanChange()
    {
        DolphinMainWindow w;
        w.openDirectories({QUrl::fromLocalFile(m_dir.path() + QStringLiteral("/two"))}, false);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto *container = w.findChild<DolphinTabWidget *>()->currentTabPage()->activeViewContainer();
        for (int i = 0; i < 2; ++i) {
            QTRY_COMPARE(text(w), QStringLiteral("2 folders"));
            QVERIFY(!container->isAncestorOf(shown(w).first()));
            GeneralSettings::setShowStatusBar(GeneralSettings::EnumShowStatusBar::Small);
            GeneralSettings::self()->save(); // the view reads the settings from the disk again
            container->readSettings();
            QTRY_COMPARE(text(w), QStringLiteral("2 folders"));
            QVERIFY(container->isAncestorOf(shown(w).first()));
            GeneralSettings::setShowStatusBar(GeneralSettings::EnumShowStatusBar::Disabled);
            GeneralSettings::self()->save(); // the view reads the settings from the disk again
            container->readSettings();
            QTRY_COMPARE(shown(w).size(), 0);
            GeneralSettings::setShowStatusBar(GeneralSettings::EnumShowStatusBar::FullWidth);
            GeneralSettings::self()->save(); // the view reads the settings from the disk again
            container->readSettings();
        }
    }
};
QTEST_MAIN(VbdStatusBarTest)
#include "vbdstatusbartest.moc"
