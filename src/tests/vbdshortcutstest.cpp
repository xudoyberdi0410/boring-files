/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Keyboard shortcuts: all actions, recording, conflicts, undo, reset, sets, files; everything is saved the way KDE does it.
// Run: boring/dev/test.sh vbdshortcutstest
#include "dolphinmainwindow.h"
#include "settings/vbdactionnames.h"
#include "settings/vbdsettingsrows.h"
#include "settings/vbdshortcutsdialog.h"
#include "settings/vbdtoolbardialog.h"

#include <KActionCollection>
#include <KGlobalAccel>
#include <KKeySequenceRecorder>
#include <KXMLGUIClient>
#include <KXMLGUIFactory>

#include <QDir>
#include <QDomDocument>
#include <QLineEdit>
#include <QMenu>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using Keys = QList<QKeySequence>;

class VbdShortcutsTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    std::unique_ptr<DolphinMainWindow> m_window;
    VbdShortcutsDialog *m_dialog = nullptr;

    QAction *action(const char *name) const
    {
        return m_window->actionCollection()->action(QLatin1String(name));
    }

    // the rows are known only to the window, here they are buttons with a text
    QAbstractButton *row(const QString &text, bool terminal = false) const
    {
        for (const auto &section : std::as_const(m_dialog->m_sections)) {
            if ((section.page == VbdShortcutsDialog::Terminal) == terminal) {
                const auto rows = section.box->findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly);
                for (QAbstractButton *row : rows) {
                    if (row->text() == text) {
                        return row;
                    }
                }
            }
        }
        return nullptr;
    }

    QStringList visible() const
    {
        QStringList result;
        for (const auto &section : std::as_const(m_dialog->m_sections)) {
            const auto rows = section.box->findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly);
            for (const QAbstractButton *row : rows) {
                if (row->isVisible()) {
                    result << row->text();
                }
            }
        }
        return result;
    }

    void press(Qt::Key key, Qt::KeyboardModifiers modifiers = {})
    {
        QTRY_COMPARE(QApplication::activeWindow(), m_dialog);
        QTest::keyClick(m_dialog->windowHandle(), key, modifiers);
    }

    /** Clicks the row and presses the keys. */
    void record(const QString &text, Qt::Key key, Qt::KeyboardModifiers modifiers = {})
    {
        QAbstractButton *button = row(text);
        QVERIFY(button);
        m_dialog->m_search->setText(text);
        QTRY_VERIFY(button->isVisible() && button->width() > 100);
        m_dialog->m_area->ensureWidgetVisible(button);
        QTest::mouseClick(button, Qt::LeftButton, {}, QPoint(60, 18));
        QVERIFY(m_dialog->m_recorder->isRecording());
        press(key, modifiers);
        QTRY_VERIFY(!m_dialog->m_recorder->isRecording()); // it waits for more keys a little
    }

    QAbstractButton *answer(const QString &text) const
    {
        const auto all = m_dialog->m_content->findChildren<QAbstractButton *>();
        for (QAbstractButton *button : all) {
            if (button->text() == text && button->isVisible()) {
                return button;
            }
        }
        return nullptr;
    }

    QString question() const
    {
        const auto labels = m_dialog->m_content->findChildren<QLabel *>();
        for (const QLabel *label : labels) {
            if (label->isVisible() && label->textFormat() == Qt::PlainText) {
                return label->text();
            }
        }
        return {};
    }

    void choose(const QString &text)
    {
        QMenu menu;
        m_dialog->fillMenu(&menu);
        const auto actions = menu.actions();
        for (QAction *action : actions) {
            if (action->text() == text) {
                action->trigger();
                return;
            }
        }
        QFAIL(qPrintable(QStringLiteral("no ") + text));
    }

    void open()
    {
        m_window = std::make_unique<DolphinMainWindow>();
        m_window->openDirectories({QUrl::fromLocalFile(m_dir.path())}, false);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        show();
    }

    void show()
    {
        action("options_configure_keybinding")->trigger();
        QTRY_VERIFY(m_dialog = m_window->findChild<VbdShortcutsDialog *>());
        QVERIFY(QTest::qWaitForWindowActive(m_dialog));
    }

    static QString key(const char *text)
    {
        return QString::fromLatin1(text);
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setApplicationName(QStringLiteral("boringfiles"));
    }

    void init()
    {
        const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        for (const char *dir : {"/kxmlgui5/boringfiles", "/kxmlgui5/konsole", "/boringfiles/shortcuts", "/konsole/shortcuts"}) {
            QDir(data + QLatin1String(dir)).removeRecursively();
        }
        KSharedConfig::openConfig()->deleteGroup(QStringLiteral("Shortcut Schemes"));
        open();
    }

    void cleanup()
    {
        m_window.reset();
    }

    void everythingIsThere()
    {
        QSet<QString> shown;
        const auto rows = m_dialog->rows();
        QHash<QString, int> titles;
        for (const auto &section : std::as_const(m_dialog->m_sections)) {
            const auto all = section.box->findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly);
            for (const QAbstractButton *button : all) {
                QVERIFY(!button->text().isEmpty());
                if (section.page != VbdActions::ContextMenu) {
                    ++titles[button->text()];
                }
            }
        }
        for (auto it = titles.cbegin(); it != titles.cend(); ++it) {
            QVERIFY2(it.value() == 1, qPrintable(QStringLiteral("twice: ") + it.key()));
        }
        int expected = 0;
        const auto actions = m_window->actionCollection()->actions();
        for (QAction *action : actions) {
            const QString name = action->objectName();
            expected += KActionCollection::isShortcutsConfigurable(action) && name != QLatin1String("url_navigators") && name != QLatin1String("zoom");
        }
        QCOMPARE(rows.size(), expected);
        QVERIFY(row(QStringLiteral("New folder")));
        QVERIFY(row(QStringLiteral("Type an address"))->isVisible()); // rare, but it has keys
        QVERIFY(!m_dialog->m_undoButton->isEnabled());
        QVERIFY2(!m_dialog->m_resetButton->isEnabled(), "something counts as changed from the start");
    }

    void recordAndUndo()
    {
        QCOMPARE(action("split_stash")->shortcuts().size(), 1);
        record(QStringLiteral("Home"), Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(action("go_home")->shortcuts().first(), QKeySequence(key("Ctrl+Alt+J")));
        QVERIFY(question().isEmpty());

        const Keys kept = action("go_home")->shortcuts();
        open(); // a new window reads it from the file
        QCOMPARE(action("go_home")->shortcuts(), kept);
        QVERIFY(m_dialog->m_resetButton->isEnabled());

        // two in a row are one shortcut
        m_dialog->m_search->setText(QStringLiteral("Previews"));
        QTest::mouseClick(row(QStringLiteral("Previews")), Qt::LeftButton, {}, QPoint(60, 18));
        press(Qt::Key_K, Qt::ControlModifier | Qt::AltModifier);
        press(Qt::Key_L, Qt::ControlModifier | Qt::AltModifier);
        QTRY_VERIFY(!m_dialog->m_recorder->isRecording());
        QCOMPARE(action("show_preview")->shortcuts().first(), QKeySequence(key("Ctrl+Alt+K, Ctrl+Alt+L")));

        m_dialog->m_undoButton->click();
        QCOMPARE(action("show_preview")->shortcuts(), KActionCollection::defaultShortcuts(action("show_preview")));
        QVERIFY(!m_dialog->m_undoButton->isEnabled());

        m_dialog->m_resetButton->click();
        QCOMPARE(action("go_home")->shortcuts(), KActionCollection::defaultShortcuts(action("go_home")));
        QVERIFY(!m_dialog->m_resetButton->isEnabled());
        m_dialog->m_undoButton->click();
        QCOMPARE(action("go_home")->shortcuts(), kept);
    }

    void escapeLeavesEverything()
    {
        const Keys before = action("go_home")->shortcuts();
        m_dialog->m_search->setText(QStringLiteral("Home"));
        QTest::mouseClick(row(QStringLiteral("Home")), Qt::LeftButton, {}, QPoint(60, 18));
        QVERIFY(m_dialog->m_recorder->isRecording());
        press(Qt::Key_Escape);
        QVERIFY(!m_dialog->m_recorder->isRecording());
        QVERIFY(m_dialog->isVisible());
        QCOMPARE(action("go_home")->shortcuts(), before);
    }

    void conflictIsAskedAbout()
    {
        const Keys tab = action("new_tab")->shortcuts();
        QVERIFY(tab.contains(QKeySequence(key("Ctrl+T"))));
        const Keys before = action("show_preview")->shortcuts();
        record(QStringLiteral("Previews"), Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(question(), QStringLiteral("Ctrl+T is already used for “New tab”."));
        QCOMPARE(action("show_preview")->shortcuts(), before);
        press(Qt::Key_Escape);
        QVERIFY(question().isEmpty());
        QVERIFY(m_dialog->isVisible());
        QCOMPARE(action("new_tab")->shortcuts(), tab);

        record(QStringLiteral("Previews"), Qt::Key_T, Qt::ControlModifier);
        answer(QStringLiteral("Use it here"))->click();
        QCOMPARE(action("show_preview")->shortcuts().first(), QKeySequence(key("Ctrl+T")));
        QVERIFY(!action("new_tab")->shortcuts().contains(QKeySequence(key("Ctrl+T"))));

        // the usual keys of the other one are taken now
        m_dialog->m_search->setText(QStringLiteral("New tab"));
        QTest::keyClick(row(QStringLiteral("New tab")), Qt::Key_Down);
        m_dialog->m_undoButton->click(); // both at once
        QCOMPARE(action("new_tab")->shortcuts(), tab);
        QCOMPARE(action("show_preview")->shortcuts(), before);

        // the beginning of a longer shortcut
        action("add_bookmark")->setShortcuts({QKeySequence(key("Ctrl+Alt+K, B"))});
        record(QStringLiteral("Previews"), Qt::Key_K, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(question(), QStringLiteral("Ctrl+Alt+K gets in the way of “Add bookmark”: Ctrl+Alt+K, B."));
        answer(QStringLiteral("Cancel"))->click();
    }

    void standardAndSystemShortcuts()
    {
        record(QStringLiteral("Home"), Qt::Key_R, Qt::ControlModifier);
        QCOMPARE(question(), QStringLiteral("Ctrl+R usually means “Replace” in programs."));
        answer(QStringLiteral("Use it anyway"))->click();
        QCOMPARE(action("go_home")->shortcuts().first(), QKeySequence(key("Ctrl+R")));

        QAction foreign(QStringLiteral("Do things"));
        foreign.setObjectName(QStringLiteral("vbd_test_things"));
        foreign.setProperty("componentName", QStringLiteral("vbdtest"));
        foreign.setProperty("componentDisplayName", QStringLiteral("Some Program"));
        const Keys keys{QKeySequence(key("Ctrl+Alt+Shift+F9"))};
        KGlobalAccel::self()->setShortcut(&foreign, keys, KGlobalAccel::NoAutoloading);
        if (KGlobalAccel::globalShortcutsByKey(keys.first()).isEmpty()) {
            QSKIP("no kglobalaccel here");
        }
        record(QStringLiteral("Home"), Qt::Key_F9, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(question(), QStringLiteral("In every program Ctrl+Alt+Shift+F9 means “Do things” (Some Program). It will not work there any more."));
        answer(QStringLiteral("Use it here"))->click();
        QCOMPARE(action("go_home")->shortcuts().first(), keys.first());
        QTRY_VERIFY(KGlobalAccel::globalShortcutsByKey(keys.first()).isEmpty());
        m_dialog->m_undoButton->click();
        QTRY_COMPARE(KGlobalAccel::globalShortcutsByKey(keys.first()).size(), 1);
        KGlobalAccel::self()->removeAllShortcuts(&foreign);
    }

    void globalActionsHaveTheirPage()
    {
        QVERIFY(!m_dialog->m_navGroup->button(VbdShortcutsDialog::Everywhere));
        auto *own = new QAction(QStringLiteral("Show Dolphin"), m_window.get());
        m_window->actionCollection()->addAction(QStringLiteral("vbd_test_show"), own);
        const Keys usual{QKeySequence(key("Meta+Alt+F10"))}, other{QKeySequence(key("Meta+Alt+F11"))};
        KGlobalAccel::self()->setDefaultShortcut(own, usual, KGlobalAccel::NoAutoloading);
        KGlobalAccel::self()->setShortcut(own, usual, KGlobalAccel::NoAutoloading);
        QTRY_VERIFY(m_dialog->m_navGroup->button(VbdShortcutsDialog::Everywhere));
        m_dialog->m_navGroup->button(VbdShortcutsDialog::Everywhere)->click();
        QCOMPARE(visible(), QStringList{QStringLiteral("Show Dolphin")});
        const auto rows = m_dialog->rows();
        m_dialog->assign(rows.last(), 0, other.first());
        QCOMPARE(KGlobalAccel::self()->shortcut(own), other);
        QVERIFY(own->shortcuts().isEmpty());
        m_dialog->m_undoButton->click();
        QCOMPARE(KGlobalAccel::self()->shortcut(own), usual);
        KGlobalAccel::self()->removeAllShortcuts(own);
    }

    void secondKeysAndMenu()
    {
        QAbstractButton *home = row(QStringLiteral("Home"));
        m_dialog->m_search->setText(QStringLiteral("Home"));
        const int count = action("go_home")->shortcuts().size();
        m_dialog->record(m_dialog->rows().at(0), 0);
        m_dialog->stopRecording();
        for (auto *row : m_dialog->rows()) {
            if (reinterpret_cast<QObject *>(row) == home) {
                m_dialog->record(row, count);
            }
        }
        press(Qt::Key_H, Qt::ControlModifier | Qt::AltModifier);
        QTRY_COMPARE(action("go_home")->shortcuts().size(), count + 1);
        QCOMPARE(action("go_home")->shortcuts().last(), QKeySequence(key("Ctrl+Alt+H")));
        QTest::keyClick(home, Qt::Key_Delete);
        QCOMPARE(action("go_home")->shortcuts(), KActionCollection::defaultShortcuts(action("go_home")));

        QTest::keyClick(home, Qt::Key_Menu);
        QMenu *menu = nullptr;
        QTRY_VERIFY(menu = m_dialog->findChild<QMenu *>(QStringLiteral("vbdShortcutMenu")));
        const auto actions = menu->actions();
        for (QAction *entry : actions) {
            if (entry->text() == QLatin1String("Use the Esc key")) {
                entry->trigger();
            }
        }
        menu->close();
        if (QAbstractButton *use = answer(QStringLiteral("Use it here"))) {
            use->click();
        }
        QVERIFY(action("go_home")->shortcuts().contains(QKeySequence(Qt::Key_Escape)));
    }

    void searchFinds()
    {
        m_dialog->m_search->setText(QStringLiteral("previous tab"));
        QVERIFY(visible().contains(QStringLiteral("Previous tab")));
        m_dialog->m_search->setText(QStringLiteral("toggle filter")); // the name it has in KDE
        QCOMPARE(visible(), QStringList{QStringLiteral("Filter")});
        m_dialog->m_search->setText(QStringLiteral("ctrl+t"));
        QVERIFY(visible().contains(QStringLiteral("New tab")));
        m_dialog->m_byKeys->trigger();
        press(Qt::Key_T, Qt::ControlModifier);
        QTRY_COMPARE(visible(), QStringList{QStringLiteral("New tab")});
        m_dialog->m_byKeys->trigger();
        press(Qt::Key_F9, Qt::AltModifier | Qt::ShiftModifier);
        QTRY_VERIFY(m_dialog->m_nothing->isVisible());
        QCOMPARE(m_dialog->m_nothing->text(), QStringLiteral("Boring Files does nothing on Alt+Shift+F9."));
        QTest::keyClick(m_dialog->m_search, Qt::Key_Escape);
        QVERIFY(m_dialog->isVisible());
        QVERIFY(visible().contains(QStringLiteral("Home")));

        m_dialog->m_navGroup->button(VbdShortcutsDialog::Changed)->click();
        QVERIFY(visible().isEmpty());
        record(QStringLiteral("Home"), Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        m_dialog->m_search->clear();
        QCOMPARE(visible(), QStringList{QStringLiteral("Home")});
    }

    void setsOfShortcuts()
    {
        const Keys usual = action("go_home")->shortcuts(), tab = action("new_tab")->shortcuts();
        record(QStringLiteral("Home"), Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        const Keys changed = action("go_home")->shortcuts();
        choose(QStringLiteral("New set…"));
        auto *field = m_dialog->m_content->findChild<QLineEdit *>();
        QVERIFY(field);
        QVERIFY(!answer(QStringLiteral("Create"))->isEnabled());
        field->setText(QStringLiteral("a/b"));
        QVERIFY(!answer(QStringLiteral("Create"))->isEnabled());
        field->setText(QStringLiteral("Mine"));
        answer(QStringLiteral("Create"))->click();
        QCOMPARE(m_dialog->currentSet(), QStringLiteral("Mine"));
        QCOMPARE(action("go_home")->shortcuts(), changed);
        QCOMPARE(action("new_tab")->shortcuts(), tab);
        QVERIFY(!m_dialog->m_resetButton->isEnabled()); // they are the usual ones of this set
        QVERIFY(m_dialog->m_setButton->isVisible());

        record(QStringLiteral("Previews"), Qt::Key_L, Qt::ControlModifier | Qt::AltModifier);
        const Keys previews = action("show_preview")->shortcuts();
        choose(QStringLiteral("Default"));
        QVERIFY(action("show_preview")->shortcuts() != previews);
        QCOMPARE(action("go_home")->shortcuts(), changed);
        m_dialog->m_undoButton->click();
        QCOMPARE(m_dialog->currentSet(), QStringLiteral("Mine"));
        QCOMPARE(action("show_preview")->shortcuts(), previews);

        open(); // after a new start
        QCOMPARE(action("show_preview")->shortcuts(), previews);
        QCOMPARE(action("go_home")->shortcuts(), changed);
        QCOMPARE(action("go_back")->priority(), QAction::LowPriority); // the looks of the toolbar come along

        choose(QStringLiteral("Make these the usual keys of “Mine”"));
        QVERIFY(!m_dialog->m_resetButton->isEnabled());
        QCOMPARE(action("show_preview")->shortcuts(), previews);

        choose(QStringLiteral("Delete “Mine”…"));
        QCOMPARE(m_dialog->focusWidget(), answer(QStringLiteral("Cancel"))); // it is for good, Enter must not do it
        answer(QStringLiteral("Delete"))->click();
        QCOMPARE(m_dialog->sets(), QStringList{QStringLiteral("Default")});
        QVERIFY(!m_dialog->m_setButton->isVisible());
        m_dialog->m_resetButton->click();
        QCOMPARE(action("go_home")->shortcuts(), usual);
    }

    /** The buttons are in the same file. Another window, which can be a process of its own, may have changed them. */
    void toolBarOfAnotherWindowStays()
    {
        record(QStringLiteral("Home"), Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        const auto read = [this] {
            QDomDocument document;
            document.setContent(KXMLGUIFactory::readConfigFile(m_window->xmlFile(), m_window->componentName()));
            return document;
        };
        const auto bar = [](const QDomDocument &document) {
            QDomElement element = document.documentElement().firstChildElement(QStringLiteral("ToolBar"));
            while (!element.isNull() && element.attribute(QStringLiteral("name")) != QLatin1String("mainToolBar")) {
                element = element.nextSiblingElement(QStringLiteral("ToolBar"));
            }
            return element;
        };
        // the other window adds "Home" to the toolbar and calls it "House"
        QDomDocument document = read();
        QDomElement button = document.createElement(QStringLiteral("Action"));
        button.setAttribute(QStringLiteral("name"), QStringLiteral("go_home"));
        QVERIFY(!bar(document).isNull());
        bar(document).appendChild(button);
        QDomElement properties = KXMLGUIFactory::actionPropertiesElement(document);
        KXMLGUIFactory::findActionByName(properties, QStringLiteral("go_home"), true).setAttribute(QStringLiteral("iconText"), QStringLiteral("House"));
        QVERIFY(KXMLGUIFactory::saveConfigFile(document, m_window->xmlFile(), m_window->componentName()));

        const auto stays = [&] {
            QDomDocument now = read();
            QDomElement looks = KXMLGUIFactory::actionPropertiesElement(now);
            return bar(now).lastChildElement().attribute(QStringLiteral("name")) == QLatin1String("go_home")
                && KXMLGUIFactory::findActionByName(looks, QStringLiteral("go_home"), false).attribute(QStringLiteral("iconText")) == QLatin1String("House");
        };
        QVERIFY(stays());
        m_dialog->m_undoButton->click();
        QVERIFY(stays());
        record(QStringLiteral("Home"), Qt::Key_K, Qt::ControlModifier | Qt::AltModifier);
        QVERIFY(stays());
        m_dialog->m_resetButton->click();
        QVERIFY(stays());
        m_dialog->addSet(QStringLiteral("Mine"));
        QVERIFY(stays()); // a new set of shortcuts copies the names of the buttons too
        m_dialog->m_undoButton->click();
        QVERIFY(stays());
        m_dialog->removeSet(QStringLiteral("Mine"));
        QVERIFY(stays());
    }

    void files()
    {
        record(QStringLiteral("Home"), Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        const Keys changed = action("go_home")->shortcuts();
        const QString path = m_dir.filePath(QStringLiteral("mine.shortcuts"));
        m_dialog->exportTo(path);
        m_dialog->m_resetButton->click();
        QVERIFY(action("go_home")->shortcuts() != changed);
        m_dialog->importFrom(path);
        QCOMPARE(action("go_home")->shortcuts(), changed);
        m_dialog->m_undoButton->click();
        QVERIFY(action("go_home")->shortcuts() != changed);

        const QString other = m_dir.filePath(QStringLiteral("other.shortcuts"));
        QFile file(other);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[Else]\na=b\n");
        file.close();
        m_dialog->importFrom(other);
        QCOMPARE(question(), QStringLiteral("There are no shortcuts in this file."));

        const QString page = m_dialog->document();
        QVERIFY(page.contains(QStringLiteral("New tab")) && page.contains(QStringLiteral("Ctrl+T")));
    }

    void terminalKeepsItsKeys()
    {
        m_dialog->close();
        action("show_terminal_panel")->setChecked(false);
        action("show_terminal_panel")->trigger();
        QTest::qWait(500);
        show();
        if (!m_dialog->m_terminal) {
            QSKIP("no Konsole here");
        }
        QVERIFY(m_dialog->m_navGroup->button(VbdShortcutsDialog::Terminal));
        QAction *copy = m_dialog->m_terminal->action(QStringLiteral("edit_copy"));
        QVERIFY(copy);
        const Keys usual = copy->shortcuts();
        QVERIFY(usual.contains(QKeySequence(key("Ctrl+Shift+C"))));
        QVERIFY(!usual.contains(QKeySequence(key("Ctrl+C"))));

        const QString path = m_dir.filePath(QStringLiteral("both.shortcuts"));
        m_dialog->exportTo(path);
        m_dialog->importFrom(path);
        QVERIFY(!m_dialog->m_undoButton->isEnabled()); // nothing has mixed up

        // a set that was made without the terminal
        const auto *client = m_dialog->m_terminal->parentGUIClient();
        QVERIFY(m_dialog->writeSet(QStringLiteral("Old"), {m_window->actionCollection()}));
        m_dialog->switchSet(QStringLiteral("Old"));
        QCOMPARE(copy->shortcuts(), usual);
        QVERIFY(client->factory());
        m_dialog->switchSet(QStringLiteral("Default"));
        QCOMPARE(copy->shortcuts(), usual);

        // the terminal has gone while the window is open
        m_window.reset();
        open();
    }

    void actionsMayChangeMeanwhile()
    {
        m_dialog->m_navGroup->button(VbdActions::Files)->click();
        auto *own = new QAction(QStringLiteral("Pack"), m_window.get());
        m_window->actionCollection()->addAction(QStringLiteral("servicemenu_test.desktop::pack"), own);
        QTRY_VERIFY(row(QStringLiteral("Pack")));
        QCOMPARE(m_dialog->m_title->text(), QStringLiteral("Files"));
        record(QStringLiteral("Pack"), Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(own->shortcuts(), Keys{QKeySequence(key("Ctrl+Alt+J"))});
        delete own;
        QTRY_VERIFY(!row(QStringLiteral("Pack")));
        m_dialog->m_undoButton->click(); // there is nothing to give it back to
        QVERIFY(!m_dialog->m_undoButton->isEnabled());

        action("options_configure_toolbars")->trigger();
        QTRY_VERIFY(!m_window->findChild<VbdShortcutsDialog *>());
        QVERIFY(m_window->findChild<VbdToolBarDialog *>());
        m_dialog = nullptr;
    }
};

QTEST_MAIN(VbdShortcutsTest)
#include "vbdshortcutstest.moc"
