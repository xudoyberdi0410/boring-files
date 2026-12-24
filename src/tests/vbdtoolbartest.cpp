/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Toolbar buttons: all actions are available, changes show and are saved at once, undo and reset bring the former ones back.
// Run: boring/dev/test.sh vbdtoolbartest
#include "dolphinmainwindow.h"
#include "settings/vbdsettingsrows.h"
#include "settings/vbdtoolbardialog.h"

#include <KActionCollection>
#include <KToolBar>
#include <KXMLGUIFactory>

#include <QDomDocument>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>

class VbdToolBarTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    std::unique_ptr<DolphinMainWindow> m_window;
    VbdToolBarDialog *m_dialog = nullptr;

    QAction *action(const char *name) const
    {
        return m_window->actionCollection()->action(QLatin1String(name));
    }

    QStringList shown() const
    {
        QStringList names;
        const auto actions = m_window->toolBar()->actions();
        for (const QAction *action : actions) {
            names << (action->isSeparator() ? QStringLiteral("|") : action->objectName());
        }
        return names;
    }

    QStringList listed() const
    {
        QStringList names;
        for (int i = 0; i < m_dialog->m_list->count(); ++i) {
            names << m_dialog->m_list->item(i)->text();
        }
        return names;
    }

    QAbstractButton *button(const QString &text) const
    {
        for (const auto &section : std::as_const(m_dialog->m_sections)) {
            for (QAbstractButton *button : section.buttons) {
                if (button->text() == text) {
                    return button;
                }
            }
        }
        return nullptr;
    }

    void press(Qt::Key key, Qt::KeyboardModifiers modifiers = {})
    {
        // KWin may give the focus to the main window for a moment, its shortcuts would come first
        QTRY_COMPARE(QApplication::activeWindow(), m_dialog);
        m_dialog->m_list->setFocus();
        QTest::keyClick(m_dialog->m_list, key, modifiers);
    }

    void open()
    {
        m_window = std::make_unique<DolphinMainWindow>();
        m_window->openDirectories({QUrl::fromLocalFile(m_dir.path())}, false);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get())); // else it may take the keys from the dialog later
        action("options_configure_toolbars")->trigger();
        QTRY_VERIFY(m_dialog = m_window->findChild<VbdToolBarDialog *>());
        QVERIFY(QTest::qWaitForWindowActive(m_dialog)); // or the keys go to the main window
    }

    /** Changes the file behind the back of the dialog, as a window in another process does. */
    void changeOnDisk(const std::function<void(QDomDocument &)> &change)
    {
        QDomDocument document = m_dialog->read();
        change(document);
        QVERIFY(KXMLGUIFactory::saveConfigFile(document, m_window->xmlFile(), m_window->componentName()));
    }

    /** Writes a shortcut into the file, as the window with the shortcuts in another process does. */
    void setKeysOnDisk(const QString &name, const QString &keys)
    {
        changeOnDisk([&](QDomDocument &document) {
            QDomElement properties = KXMLGUIFactory::actionPropertiesElement(document);
            KXMLGUIFactory::findActionByName(properties, name, true).setAttribute(QStringLiteral("shortcut"), keys);
        });
    }

    /** The attribute \a key of an action in the file. */
    QString onDisk(const QString &name, const QString &key) const
    {
        QDomDocument document = m_dialog->read();
        QDomElement properties = KXMLGUIFactory::actionPropertiesElement(document);
        return KXMLGUIFactory::findActionByName(properties, name, false).attribute(key);
    }

    static const inline QStringList Usual{QStringLiteral("go_back"),
                                          QStringLiteral("go_forward"),
                                          QStringLiteral("go_up"),
                                          QStringLiteral("url_navigators"),
                                          QStringLiteral("toggle_search"),
                                          QStringLiteral("view_settings"),
                                          QStringLiteral("hamburger_menu")};

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setApplicationName(QStringLiteral("boringfiles"));
    }

    void init()
    {
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/kxmlgui5/boringfiles")).removeRecursively();
        open();
    }

    void cleanup()
    {
        m_window.reset();
    }

    void everythingCanBeAdded()
    {
        QHash<QString, int> titles;
        QSet<const QAction *> offered;
        for (const auto &section : std::as_const(m_dialog->m_sections)) {
            for (const QAbstractButton *button : section.buttons) {
                ++titles[button->text()];
                QVERIFY(!button->text().isEmpty());
            }
        }
        for (auto it = titles.cbegin(); it != titles.cend(); ++it) {
            QVERIFY2(it.value() == 1, qPrintable(QStringLiteral("twice: ") + it.key()));
        }
        int visible = 0;
        const auto actions = m_window->actionCollection()->actions();
        for (const QAction *action : actions) {
            visible += action->isVisible() && !action->objectName().isEmpty();
        }
        QCOMPARE(titles.size(), visible + 2); // and a line and a space
    }

    void addMoveRemove()
    {
        QCOMPARE(shown(), Usual);
        QCOMPARE(listed().size(), Usual.size());
        QVERIFY(!m_dialog->m_undoButton->isEnabled());
        QVERIFY(!m_dialog->m_resetButton->isEnabled());
        const auto style = m_window->toolBar()->toolButtonStyle();

        // before the main menu, which stays in the corner
        button(QStringLiteral("New folder"))->click();
        QStringList expected = Usual;
        expected.insert(6, QStringLiteral("create_dir"));
        QCOMPARE(shown(), expected);
        QVERIFY(button(QStringLiteral("New folder"))->isChecked());
        QCOMPARE(m_window->toolBar()->toolButtonStyle(), style);

        // after the chosen one
        m_dialog->m_list->setCurrentRow(2);
        button(QStringLiteral("Home"))->click();
        expected.insert(3, QStringLiteral("go_home"));
        QCOMPARE(shown(), expected);
        QCOMPARE(m_dialog->m_list->currentRow(), 3);

        press(Qt::Key_Up, Qt::AltModifier);
        expected.move(3, 2);
        QCOMPARE(shown(), expected);
        press(Qt::Key_Down, Qt::AltModifier);
        press(Qt::Key_Down, Qt::AltModifier);
        expected.move(2, 4);
        QCOMPARE(shown(), expected);

        button(QStringLiteral("Line"))->click();
        button(QStringLiteral("Line"))->click(); // there may be many
        QCOMPARE(shown().count(QStringLiteral("|")), 2);

        // a second click takes it away
        button(QStringLiteral("Home"))->click();
        QVERIFY(!shown().contains(QStringLiteral("go_home")));
        QVERIFY(!button(QStringLiteral("Home"))->isChecked());
        press(Qt::Key_Delete);

        const QStringList before = shown();
        open(); // a new window reads the same from the file
        QCOMPARE(shown(), before);

        QVERIFY(m_dialog->m_resetButton->isEnabled());
        m_dialog->m_resetButton->click();
        QCOMPARE(shown(), Usual);
        QVERIFY(!m_dialog->m_resetButton->isEnabled());
        m_dialog->m_undoButton->click();
        QCOMPARE(shown(), before);
    }

    void undoGoesBackToTheStart()
    {
        button(QStringLiteral("Home"))->click();
        button(QStringLiteral("Previews"))->click();
        press(Qt::Key_Delete);
        for (int i = 0; i < 3; ++i) {
            QVERIFY(m_dialog->m_undoButton->isEnabled());
            press(Qt::Key_Z, Qt::ControlModifier);
        }
        QVERIFY(!m_dialog->m_undoButton->isEnabled());
        QCOMPARE(shown(), Usual);
    }

    void undoLeavesTheRestOfTheFile()
    {
        const QString keys = QStringLiteral("shortcut"), text = action("toggle_search")->iconText();
        const QString icon = action("toggle_search")->icon().name();

        // undo a new button
        button(QStringLiteral("Home"))->click();
        setKeysOnDisk(QStringLiteral("go_home"), QStringLiteral("Ctrl+Alt+J"));
        m_dialog->m_undoButton->click();
        QCOMPARE(shown(), Usual);
        QCOMPARE(onDisk(QStringLiteral("go_home"), keys), QStringLiteral("Ctrl+Alt+J"));
        QCOMPARE(action("go_home")->shortcut(), QKeySequence(QStringLiteral("Ctrl+Alt+J")));

        // undo a new name: it is in the same entry of the file as the shortcut
        m_dialog->m_list->item(4)->setText(QStringLiteral("Look up"));
        QTRY_VERIFY(m_dialog->m_undoButton->isEnabled()); // the list is read again a little later
        setKeysOnDisk(QStringLiteral("toggle_search"), QStringLiteral("Ctrl+Alt+K"));
        m_dialog->m_undoButton->click();
        QCOMPARE(action("toggle_search")->iconText(), text);
        QCOMPARE(onDisk(QStringLiteral("toggle_search"), QStringLiteral("iconText")), QString());
        QCOMPARE(onDisk(QStringLiteral("toggle_search"), keys), QStringLiteral("Ctrl+Alt+K"));

        // reset everything, then undo the reset
        m_dialog->setProperty(QStringLiteral("toggle_search"), QStringLiteral("icon"), QStringLiteral("go-home"));
        m_dialog->setProperty(QStringLiteral("go_up"), QStringLiteral("priority"), QString::number(QAction::NormalPriority));
        button(QStringLiteral("Home"))->click();
        const QStringList before = shown();
        setKeysOnDisk(QStringLiteral("go_up"), QStringLiteral("Ctrl+Alt+L"));
        m_dialog->m_resetButton->click();
        QCOMPARE(shown(), Usual);
        QCOMPARE(action("toggle_search")->icon().name(), icon);
        QCOMPARE(action("go_up")->priority(), QAction::LowPriority);
        QCOMPARE(onDisk(QStringLiteral("go_up"), keys), QStringLiteral("Ctrl+Alt+L"));
        setKeysOnDisk(QStringLiteral("go_up"), QStringLiteral("Ctrl+Alt+M"));
        m_dialog->m_undoButton->click();
        QCOMPARE(shown(), before);
        QCOMPARE(action("toggle_search")->icon().name(), QStringLiteral("go-home"));
        QCOMPARE(action("go_up")->priority(), QAction::NormalPriority);
        QCOMPARE(onDisk(QStringLiteral("go_up"), keys), QStringLiteral("Ctrl+Alt+M"));
        for (const char *name : {"go_home", "toggle_search"}) {
            QVERIFY(!onDisk(QLatin1String(name), keys).isEmpty());
        }
    }

    void undoOfANameLeavesTheButtons()
    {
        m_dialog->m_list->item(4)->setText(QStringLiteral("Look up"));
        QTRY_VERIFY(m_dialog->m_undoButton->isEnabled()); // the list is read again a little later
        changeOnDisk([](QDomDocument &document) {
            QDomElement home = document.createElement(QStringLiteral("Action"));
            home.setAttribute(QStringLiteral("name"), QStringLiteral("go_home"));
            VbdToolBarDialog::bar(document).appendChild(home);
        });
        m_dialog->m_undoButton->click();
        QCOMPARE(shown(), Usual + QStringList{QStringLiteral("go_home")});
        QVERIFY(listed().at(4) != QStringLiteral("Look up"));
    }

    void nameIconAndText()
    {
        const QString text = action("toggle_search")->iconText();
        const QString icon = action("toggle_search")->icon().name();
        const auto priority = action("toggle_search")->priority();
        m_dialog->m_list->item(4)->setText(QStringLiteral("Look up"));
        QCOMPARE(action("toggle_search")->iconText(), QStringLiteral("Look up"));
        QTRY_COMPARE(listed().at(4), QStringLiteral("Look up"));
        m_dialog->setProperty(QStringLiteral("toggle_search"), QStringLiteral("icon"), QStringLiteral("go-home"));
        m_dialog->setProperty(QStringLiteral("toggle_search"), QStringLiteral("priority"), QStringLiteral("0"));
        QCOMPARE(action("toggle_search")->icon().name(), QStringLiteral("go-home"));
        QCOMPARE(action("toggle_search")->priority(), QAction::LowPriority);
        button(QStringLiteral("Home"))->click(); // the toolbar is built again
        QCOMPARE(action("toggle_search")->iconText(), QStringLiteral("Look up"));

        open();
        QCOMPARE(action("toggle_search")->iconText(), QStringLiteral("Look up"));
        QCOMPARE(action("toggle_search")->icon().name(), QStringLiteral("go-home"));
        m_dialog->m_resetButton->click();
        QCOMPARE(action("toggle_search")->iconText(), text);
        QCOMPARE(action("toggle_search")->icon().name(), icon);
        QCOMPARE(action("toggle_search")->priority(), priority);
        QCOMPARE(shown(), Usual);
    }

    void searchFinds()
    {
        m_dialog->m_search->setText(QStringLiteral("previous tab"));
        QStringList found;
        for (const auto &section : std::as_const(m_dialog->m_sections)) {
            for (const QAbstractButton *button : section.buttons) {
                if (button->isVisible()) {
                    found << button->text();
                }
            }
        }
        QCOMPARE(found, QStringList{QStringLiteral("Previous tab")}); // it is in "More buttons"
        QTest::keyClick(m_dialog->m_search, Qt::Key_Return);
        QVERIFY(shown().contains(QStringLiteral("activate_prev_tab")));
        m_dialog->m_search->setText(QStringLiteral("toggle filter")); // the name it has in KDE
        QVERIFY(button(QStringLiteral("Filter"))->isVisible());
        m_dialog->m_search->setText(QStringLiteral("qqq"));
        QVERIFY(m_dialog->m_nothing->isVisible());
        QTest::keyClick(m_dialog->m_search, Qt::Key_Escape);
        QVERIFY(m_dialog->isVisible());
        QVERIFY(button(QStringLiteral("Home"))->isVisible());
        QVERIFY(!button(QStringLiteral("Previous tab"))->isVisible());
    }

    void windowKeepsWorking()
    {
        // without the address bar, the menu and at last without any button
        for (int i = 0; i < Usual.size(); ++i) {
            m_dialog->m_list->setCurrentRow(0);
            press(Qt::Key_Delete);
        }
        QCOMPARE(m_dialog->m_list->count(), 0);
        QVERIFY(m_window->toolBar()->isVisible());
        m_dialog->m_undoButton->click();
        m_dialog->m_resetButton->click();
        QCOMPARE(shown(), Usual);
        QVERIFY(!m_window->menuBar()->actions().isEmpty());

        // a middle click on the new toolbar still opens a tab
        auto *tabs = m_window->findChild<QTabWidget *>();
        QVERIFY(tabs);
        const int count = tabs->count();
        KToolBar *bar = m_window->toolBar();
        QTest::mouseClick(bar, Qt::MiddleButton, {}, bar->actionGeometry(action("go_up")).center());
        QTRY_COMPARE(tabs->count(), count + 1);
    }

    void speed()
    {
        QElapsedTimer timer;
        timer.start();
        button(QStringLiteral("Home"))->click();
        qInfo() << "one change:" << timer.elapsed() << "ms";
        QVERIFY(timer.elapsed() < 500);
    }
};

QTEST_MAIN(VbdToolBarTest)
#include "vbdtoolbartest.moc"
