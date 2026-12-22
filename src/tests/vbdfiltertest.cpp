/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Filter bar: all former modes are there. An unused shortcut does not end up in the search by first letters.
// Run: boring/dev/test.sh vbdfiltertest
#include "dolphinmainwindow.h"
#include "dolphinviewcontainer.h"
#include "filterbar/filterbar.h"
#include "kitemviews/kitemlistcontainer.h"
#include "statusbar/dolphinstatusbar.h"
#include "views/dolphinview.h"

#include <KSqueezedTextLabel>

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

class VbdFilterTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    static QAction *option(const FilterBar &bar, const QString &text)
    {
        const auto actions = bar.findChild<QMenu *>()->actions();
        for (QAction *action : actions) {
            if (action->text() == text) {
                return action;
            }
        }
        return nullptr;
    }

public:
    static void initMain()
    {
        // before the first look at them: the test never writes to the real folders
        static QTemporaryDir home;
        for (const char *name : {"XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_CACHE_HOME"}) {
            QVERIFY(QDir(home.path()).mkdir(QLatin1String(name)));
            qputenv(name, home.filePath(QLatin1String(name)).toUtf8());
        }
    }

private Q_SLOTS:
    void initTestCase()
    {
        for (const auto &name : {"/apple", "/sand"}) {
            QVERIFY(QDir().mkpath(m_dir.path() + QLatin1String(name)));
        }
    }

    void options()
    {
        FilterBar bar;
        auto *field = bar.findChild<QLineEdit *>();
        QToolButton *button = nullptr;
        const auto buttons = bar.findChildren<QToolButton *>();
        for (QToolButton *one : buttons) {
            button = one->menu() ? one : button;
        }
        QVERIFY(button);
        QCOMPARE(bar.filterMode(), KFileItemModelFilter::Glob);
        QVERIFY(button->text().isEmpty()); // nothing unusual is on

        QSignalSpy modes(&bar, &FilterBar::filterModeChanged), cases(&bar, &FilterBar::caseSensitiveChanged);
        option(bar, QStringLiteral("Regular expression"))->trigger();
        QCOMPARE(bar.filterMode(), KFileItemModelFilter::Regex);
        QCOMPARE(button->text(), QStringLiteral("Regular expression"));
        field->setText(QStringLiteral("(")); // a mistake is shown
        QVERIFY(field->actions().last()->isVisible());
        option(bar, QStringLiteral("Plain text"))->trigger();
        QCOMPARE(bar.filterMode(), KFileItemModelFilter::PlainText);
        QVERIFY(!field->actions().last()->isVisible());
        QCOMPARE(modes.count(), 2);

        option(bar, QStringLiteral("Match upper and lower case"))->trigger();
        QVERIFY(bar.isCaseSensitive());
        QCOMPARE(cases.count(), 1);

        bar.clearIfUnlocked();
        QVERIFY(field->text().isEmpty());
        field->setText(QStringLiteral("a"));
        option(bar, QStringLiteral("Keep when changing folders"))->trigger();
        bar.clearIfUnlocked();
        QCOMPARE(field->text(), QStringLiteral("a"));
        bar.closeFilterBar();
        QVERIFY(field->text().isEmpty());
        QVERIFY(!option(bar, QStringLiteral("Keep when changing folders"))->isChecked());
    }

    void optionsAreSaved()
    {
        FilterBar bar; // after the one above
        QCOMPARE(bar.filterMode(), KFileItemModelFilter::PlainText);
        QVERIFY(bar.isCaseSensitive());
    }

    void shortcutIsNotAName()
    {
        DolphinMainWindow window;
        window.openDirectories({QUrl::fromLocalFile(m_dir.path())}, false);
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        auto *view = window.activeViewContainer()->view();
        QTRY_COMPARE(view->itemsCount(), 2);
        auto *label = window.findChild<DolphinStatusBar *>()->findChild<KSqueezedTextLabel *>();
        QTRY_COMPARE(label->fullText(), QStringLiteral("2 folders"));
        auto *list = view->findChild<KItemListContainer *>();
        list->setFocus();
        QSignalSpy feedback(view, &DolphinView::showTypeAheadFeedback);
        QKeyEvent shortcut(QEvent::KeyPress, Qt::Key_S, Qt::ControlModifier, QStringLiteral("\x13")); // as Wayland sends it, QTest does not
        QApplication::sendEvent(list, &shortcut);
        QCOMPARE(feedback.count(), 0);
        QCOMPARE(label->fullText(), QStringLiteral("2 folders"));
        QTest::keyClick(list, Qt::Key_S); // and is not a part of the search now
        QCOMPARE(feedback.count(), 1);
        QVERIFY(label->fullText().startsWith(QLatin1Char('s')));
        QTest::keyClick(list, Qt::Key_Z);
        QCOMPARE(label->fullText(), QStringLiteral("No name starts with “sz”"));

        window.activeViewContainer()->setUrl(QUrl::fromLocalFile(m_dir.filePath(QStringLiteral("nope"))));
        QTRY_COMPARE(label->fullText(), QString()); // and not the text of the previous folder
    }
};

QTEST_MAIN(VbdFilterTest)
#include "vbdfiltertest.moc"
