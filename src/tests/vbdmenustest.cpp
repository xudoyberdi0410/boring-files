/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// The view menu and the main menu: tiles, slider and switches work without closing the panel, and no function is lost.
// Run: boring/dev/test.sh vbdmenustest
#include "vbdmenus.h"
#include "dolphinmainwindow.h"
#include "dolphinviewcontainer.h"
#include "views/dolphinview.h"

#include <KActionCollection>
#include <KHamburgerMenu>
#include <KToolBar>

#include <QContextMenuEvent>
#include <QMenuBar>
#include <QPointer>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

class VbdMenusTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    std::unique_ptr<DolphinMainWindow> m_window;

    QAction *action(const char *name) const
    {
        return m_window->actionCollection()->action(QLatin1String(name));
    }

    DolphinView *view() const
    {
        return m_window->findChild<DolphinViewContainer *>()->view();
    }

    static QAbstractButton *button(const QMenu *menu, const char *text)
    {
        const auto buttons = menu->findChildren<QAbstractButton *>();
        for (auto *button : buttons) {
            if (button->text() == QString::fromUtf8(text)) {
                return button;
            }
        }
        return nullptr;
    }

    static void collect(const QMenu *menu, QSet<const QAction *> &found)
    {
        const auto actions = menu->actions();
        for (QAction *action : actions) {
            found << action;
            if (action->menu()) {
                Q_EMIT action->menu()->aboutToShow();
                collect(action->menu(), found);
                Q_EMIT action->menu()->aboutToHide();
            }
        }
    }

    QMenu *openView()
    {
        QMenu *menu = action("view_settings")->menu();
        menu->popup(m_window->mapToGlobal(QPoint(300, 50)));
        return menu;
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (QGuiApplication::platformName() != QLatin1String("wayland")) {
            QSKIP("needs Wayland");
        }
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(QDir().mkpath(m_dir.path() + QStringLiteral("/one")));
    }

    void init()
    {
        m_window = std::make_unique<DolphinMainWindow>();
        m_window->openDirectories({QUrl::fromLocalFile(m_dir.path())}, false);
        m_window->show();
        m_window->QWidget::activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    }

    void cleanup()
    {
        m_window.reset();
    }

    void viewPanelStaysOpen()
    {
        QMenu *menu = openView();
        QTRY_VERIFY(menu->isVisible());

        QVERIFY(button(menu, "Icons"));
        QTest::mouseClick(button(menu, "Icons"), Qt::LeftButton);
        QTRY_COMPARE(view()->viewMode(), DolphinView::IconsView);
        QVERIFY(button(menu, "Icons")->isChecked());
        const auto shown = [&](const QString &row) {
            const auto actions = menu->actions();
            return std::any_of(actions.cbegin(), actions.cend(), [&](const QAction *action) {
                return KLocalizedString::removeAcceleratorMarker(action->text()) == row;
            });
        };
        const auto fields = view()->visibleRoles().size() - 1;
        QVERIFY(shown(QStringLiteral("File info\t") + (fields > 0 ? QStringLiteral("%1 shown").arg(fields) : QStringLiteral("None"))));
        QTest::mouseClick(button(menu, "Icons"), Qt::LeftButton); // the current mode stays chosen
        QVERIFY(button(menu, "Icons")->isChecked());
        QTest::mouseClick(button(menu, "Details"), Qt::LeftButton);
        QTRY_COMPARE(view()->viewMode(), DolphinView::DetailsView);
        QVERIFY(!button(menu, "Icons")->isChecked());

        const bool hidden = view()->hiddenFilesShown();
        QTest::mouseClick(button(menu, "Hidden files"), Qt::LeftButton);
        QCOMPARE(view()->hiddenFilesShown(), !hidden);
        QCOMPARE(button(menu, "Hidden files")->isChecked(), !hidden);
        QTest::mouseClick(button(menu, "Hidden files"), Qt::LeftButton);
        QCOMPARE(view()->hiddenFilesShown(), hidden);

        auto *slider = menu->findChild<QSlider *>();
        slider->setValue(6);
        QCOMPARE(view()->zoomLevel(), 6);
        QTest::mouseDClick(slider, Qt::LeftButton);
        QVERIFY(view()->zoomLevel() != 6);
        QCOMPARE(slider->value(), view()->zoomLevel());
        QVERIFY(menu->isVisible());
        menu->close();
    }

    void rowsShowValues()
    {
        QMenu *menu = openView();
        action("sort_by_size")->trigger();
        action("group_by_same_as_sort")->trigger();
        menu->close();
        menu = openView();
        QStringList titles;
        const auto actions = menu->actions();
        for (const QAction *action : actions) {
            titles << KLocalizedString::removeAcceleratorMarker(action->text());
        }
        QVERIFY2(titles.contains(QStringLiteral("Sort by\tSize")), qPrintable(titles.join(QLatin1Char('|'))));
        QVERIFY2(titles.contains(QStringLiteral("Group by\tSame as Sort")), qPrintable(titles.join(QLatin1Char('|'))));
        menu->close();
        action("group_by_none")->trigger();
        action("sort_by_text")->trigger();
    }

    void viewPanelHasEveryField()
    {
        QMenu *menu = openView();
        QSet<const QAction *> found;
        collect(menu, found);
        for (const char *name : {"sort", "group_by", "additional_info"}) {
            const auto top = action(name)->menu()->actions();
            for (const QAction *entry : top) {
                const auto fields = entry->menu() ? entry->menu()->actions() : QList<QAction *>{const_cast<QAction *>(entry)};
                for (const QAction *field : fields) {
                    if (!field->isSeparator() && field->isEnabled()) {
                        QVERIFY2(found.contains(field) || found.contains(entry), qPrintable(QLatin1String(name) + QLatin1Char('/') + field->text()));
                    }
                }
            }
        }
        menu->close();
    }

    QMenu *openToolBarMenu(const QPoint &pos)
    {
        KToolBar *bar = m_window->toolBar();
        QContextMenuEvent event(QContextMenuEvent::Mouse, pos, bar->mapToGlobal(pos));
        QCoreApplication::sendEvent(bar, &event);
        const auto menus = m_window->findChildren<QMenu *>(QStringLiteral("vbdToolBarMenu"));
        return menus.isEmpty() ? nullptr : menus.last();
    }

    void toolBarMenu()
    {
        KToolBar *bar = m_window->toolBar();
        const auto search = [&] {
            return bar->widgetForAction(action("toggle_search"))->geometry().center();
        };
        QVERIFY(bar->widgetForAction(action("toggle_search")));
        bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
        QMenu *menu = openToolBarMenu(search());
        QVERIFY(menu);
        QTRY_VERIFY(menu->isVisible());
        QVERIFY(button(menu, "Icons only")->isChecked());
        QVERIFY(!button(menu, "Text on “Search”")); // has a meaning only next to the icons

        QTest::mouseClick(button(menu, "Text below"), Qt::LeftButton);
        QCOMPARE(bar->toolButtonStyle(), Qt::ToolButtonTextUnderIcon);
        QTest::mouseClick(button(menu, "Text beside"), Qt::LeftButton);
        QCOMPARE(bar->toolButtonStyle(), Qt::ToolButtonTextBesideIcon);
        QVERIFY(!button(menu, "Text below")->isChecked());

        auto *slider = menu->findChild<QSlider *>();
        slider->setValue(2);
        QCOMPARE(bar->iconSize().width(), 32);
        QTest::mouseDClick(slider, Qt::LeftButton);
        QCOMPARE(bar->iconSize().width(), bar->iconSizeDefault());
        QVERIFY(menu->isVisible());

        QMenu *position = menu->findChild<QMenu *>();
        QVERIFY(position);
        QVERIFY(position->title().endsWith(QStringLiteral("\tTop")));
        QStringList rows;
        const auto actions = position->actions();
        for (QAction *row : actions) {
            rows << row->text();
            if (row->text() == QLatin1String("Bottom")) {
                row->trigger();
                QCOMPARE(m_window->toolBarArea(bar), Qt::BottomToolBarArea);
            }
        }
        QVERIFY(rows.contains(QStringLiteral("Bottom")));
        actions.first()->trigger();
        QCOMPARE(m_window->toolBarArea(bar), Qt::TopToolBarArea);
        const bool locked = KToolBar::toolBarsLocked();
        actions.last()->trigger();
        QCOMPARE(KToolBar::toolBarsLocked(), !locked);
        actions.last()->trigger();
        QCOMPARE(KToolBar::toolBarsLocked(), locked);

        disconnect(action("options_configure_toolbars"), &QAction::triggered, nullptr, nullptr); // without the dialog
        QSignalSpy asked(action("options_configure_toolbars"), &QAction::triggered);
        menu->actions().last()->trigger();
        QCOMPARE(asked.count(), 1);

        QPointer<QMenu> guard(menu);
        menu->close();
        QTRY_VERIFY(!guard);

        // the text of one button
        menu = openToolBarMenu(search());
        QTRY_VERIFY(menu->isVisible());
        auto *text = button(menu, "Text on “Search”");
        QVERIFY(text);
        const bool shown = action("toggle_search")->priority() >= QAction::NormalPriority;
        QCOMPARE(text->isChecked(), shown);
        QTest::mouseClick(text, Qt::LeftButton);
        QCOMPARE(action("toggle_search")->priority() >= QAction::NormalPriority, !shown);
        QTest::mouseClick(text, Qt::LeftButton);
        menu->close();
        bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    }

    void moreMenu()
    {
        auto *hamburger = static_cast<KHamburgerMenu *>(action("hamburger_menu"));
        QToolButton *toolButton = nullptr;
        const auto buttons = m_window->findChildren<QToolButton *>();
        for (QToolButton *candidate : buttons) {
            if (candidate->defaultAction() == hamburger) {
                toolButton = candidate;
            }
        }
        QVERIFY(toolButton);
        m_window->menuBar()->hide(); // the button is shown only without the menu bar
        QTRY_VERIFY(toolButton->isVisible());
        int opened = 0;
        const auto withMenu = [&](const std::function<void()> &check) {
            // Any key makes KHamburgerMenu prepare its menu. KWin closes a menu that a made up click has opened
            QTest::keyClick(toolButton, Qt::Key_Shift);
            toolButton->menu()->popup(m_window->mapToGlobal(QPoint(300, 50)));
            if (QTest::qWaitFor([&] {
                    return toolButton->menu()->isVisible();
                })) {
                ++opened;
                check();
                toolButton->menu()->close();
            }
        };
        withMenu([&] {
            QSet<const QAction *> found;
            collect(toolButton->menu(), found);
            // what was in the old menu and has no row of its own now is in "More"
            for (const char *name : {"edit_cut",
                                     "edit_copy",
                                     "edit_paste",
                                     "renamefile",
                                     "movetotrash",
                                     "properties",
                                     "window_color_sheme",
                                     "options_configure_keybinding",
                                     "options_configure_toolbars",
                                     "show_places_panel"}) {
                QVERIFY2(action(name), name);
                // KHamburgerMenu copies an entry that has a submenu
                QVERIFY2(std::any_of(found.cbegin(),
                                     found.cend(),
                                     [&](const QAction *entry) {
                                         return entry == action(name)
                                             || (action(name)->menu() && entry->menu() && VbdMenu::plainText(entry) == VbdMenu::plainText(action(name)));
                                     }),
                         name);
            }
            for (const char *name : {"create_dir", "file_new", "new_tab", "open_terminal"}) {
                QVERIFY2(!found.contains(action(name)), name); // only as a tile
            }
        });
        QSignalSpy spy(action("new_tab"), &QAction::triggered);
        withMenu([&] {
            QTest::mouseClick(button(toolButton->menu(), "New tab"), Qt::LeftButton);
            QVERIFY(!toolButton->menu()->isVisible());
        });
        QTRY_COMPARE(spy.count(), 1);
        withMenu([] { }); // it can be opened again
        QCOMPARE(opened, 3);
    }
};

QTEST_MAIN(VbdMenusTest)
#include "vbdmenustest.moc"
