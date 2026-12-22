/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Settings: no former setting is lost, a change is saved at once, resetting a page leaves the others alone.
// Run: boring/dev/test.sh vbdsettingstest
#include "dolphin_contextmenusettings.h"
#include "dolphin_detailsmodesettings.h"
#include "dolphin_generalsettings.h"
#include "settings/dolphinsettingsdialog.h"
#include "settings/vbdsettingsrows.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTest>

using namespace VbdSettings;

class VbdSettingsTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<DolphinSettingsDialog> m_dialog;

    Row *row(const QString &title) const
    {
        for (Row *row : std::as_const(m_dialog->m_rows)) {
            if (row->title == title) {
                return row;
            }
        }
        return nullptr;
    }

    Toggle *toggle(const QString &title) const
    {
        const auto children = row(title)->findChildren<QAbstractButton *>();
        for (auto *child : children) {
            if (auto *found = dynamic_cast<Toggle *>(child)) {
                return found;
            }
        }
        return nullptr;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setApplicationName(QStringLiteral("boringfiles"));
    }

    void init()
    {
        GeneralSettings::self()->setDefaults();
        GeneralSettings::self()->save();
        m_dialog = std::make_unique<DolphinSettingsDialog>(QUrl::fromLocalFile(QDir::homePath()));
        m_dialog->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_dialog.get()));
        for (int i = 0; i < m_dialog->m_pages.size(); ++i) {
            m_dialog->showPage(i);
        }
    }

    void nothingIsLost()
    {
        QTRY_VERIFY(row(QStringLiteral("Limit the size")));
        QSet<const QObject *> bound;
        for (const auto &value : std::as_const(m_dialog->m_values)) {
            bound << value.control;
        }
        QStringList lost;
        int seen = 0;
        const auto widgets = m_dialog->m_sources->findChildren<QWidget *>();
        for (const QWidget *widget : widgets) {
            const bool setting = qobject_cast<const QCheckBox *>(widget) || qobject_cast<const QRadioButton *>(widget)
                || qobject_cast<const QComboBox *>(widget) || qobject_cast<const QAbstractSpinBox *>(widget) || qobject_cast<const QSlider *>(widget);
            seen += setting;
            if (setting && !bound.contains(widget)) {
                lost << QLatin1String(widget->metaObject()->className()) + QLatin1Char(' ') + widget->property("text").toString();
            }
        }
        QVERIFY(seen > 40);
        QCOMPARE(lost, QStringList());

        // the controls that have moved into the rows are still there and can be reached
        for (const auto &value : std::as_const(m_dialog->m_values)) {
            QVERIFY(value.control);
            QVERIFY(value.page >= 0 && value.page < m_dialog->m_pages.size());
        }
        // every line of both long lists has a row
        const auto lists = m_dialog->m_sources->findChildren<QListView *>();
        int lines = 0;
        for (const QListView *list : lists) {
            lines += qobject_cast<const QListWidget *>(list) ? 0 : list->model()->rowCount();
        }
        int rows = 0;
        for (const Row *row : std::as_const(m_dialog->m_rows)) {
            rows += row->page == m_dialog->m_servicesPage || row->page == m_dialog->m_previewsPage;
        }
        QVERIFY(lines > 20);
        QCOMPARE(rows, lines + 3); // and three rows above the list of previews
    }

    void changeIsSavedAtOnce()
    {
        QSignalSpy spy(m_dialog.get(), &DolphinSettingsDialog::settingsChanged);
        const bool before = GeneralSettings::renameInline();
        QTest::mouseClick(row(QStringLiteral("Rename right in the list")), Qt::LeftButton, {}, QPoint(20, 10));
        QTRY_COMPARE(GeneralSettings::renameInline(), !before);
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(toggle(QStringLiteral("Rename right in the list"))->isChecked(), !before);

        // nothing goes on by itself afterwards
        QTest::qWait(500);
        QCOMPARE(spy.count(), 1);
    }

    void segmentsChoose()
    {
        auto *segments = row(QStringLiteral("Status bar"))->findChild<QButtonGroup *>();
        segments->button(2)->click();
        QTRY_COMPARE(GeneralSettings::showStatusBar(), int(GeneralSettings::EnumShowStatusBar::Disabled));
        QVERIFY(!row(QStringLiteral("Icon size slider in the status bar"))->isEnabled());
        segments->button(0)->click();
        QTRY_COMPARE(GeneralSettings::showStatusBar(), int(GeneralSettings::EnumShowStatusBar::FullWidth));
        QVERIFY(row(QStringLiteral("Icon size slider in the status bar"))->isEnabled());
    }

    void dependentRowsComeAndGo()
    {
        Row *folder = row(QStringLiteral("Startup folder"));
        auto *segments = row(QStringLiteral("Open Boring Files with"))->findChild<QButtonGroup *>();
        segments->button(0)->click();
        QVERIFY(folder->off);
        segments->button(1)->click();
        QVERIFY(!folder->off);
        QTRY_COMPARE(GeneralSettings::rememberOpenedTabs(), false);
    }

    void contextMenu()
    {
        const bool before = ContextMenuSettings::showDuplicateHere();
        m_dialog->showPage(m_dialog->m_servicesPage);
        Toggle *copy = toggle(QStringLiteral("'Copy To' and 'Move To' commands"));
        QVERIFY(copy);
        const bool shown = ContextMenuSettings::showCopyMoveMenu();
        copy->click();
        QTRY_COMPARE(ContextMenuSettings::showCopyMoveMenu(), !shown);
        QCOMPARE(ContextMenuSettings::showDuplicateHere(), before);
        copy->click();
        QTRY_COMPARE(ContextMenuSettings::showCopyMoveMenu(), shown);
    }

    void resetTouchesOnePage()
    {
        // both belong to one page of Dolphin and to two of ours
        toggle(QStringLiteral("Rename right in the list"))->click();
        toggle(QStringLiteral("Icons for folders with photos and videos"))->click();
        const bool rename = !GeneralSettings::renameInline(), dynamic = !GeneralSettings::dynamicView();
        QTRY_COMPARE(GeneralSettings::renameInline(), rename);
        QCOMPARE(GeneralSettings::dynamicView(), dynamic);

        m_dialog->resetPage(row(QStringLiteral("Rename right in the list"))->page);
        QTRY_COMPARE(GeneralSettings::renameInline(), !rename);
        QTest::qWait(300);
        QCOMPARE(GeneralSettings::dynamicView(), dynamic);
        QCOMPARE(toggle(QStringLiteral("Icons for folders with photos and videos"))->isChecked(), dynamic);
    }

    void searchLeadsToTheRow()
    {
        m_dialog->showPage(0);
        QTest::keyClicks(m_dialog->m_search, QStringLiteral("octal"));
        QCOMPARE(m_dialog->m_resultsLayout->count(), 1);
        QTest::keyClick(m_dialog->m_search, Qt::Key_Return);
        Row *permissions = row(QStringLiteral("Permissions"));
        QTRY_VERIFY(permissions->isVisible()); // it is under "More options"
        QCOMPARE(m_dialog->m_stack->currentIndex(), permissions->page);
        QVERIFY(m_dialog->m_search->text().isEmpty());

        // a setting of a view opens this view
        QTest::keyClicks(m_dialog->m_search, QStringLiteral("lines in a name"));
        QTest::keyClick(m_dialog->m_search, Qt::Key_Return);
        QTRY_VERIFY(row(QStringLiteral("Lines in a name"))->isVisible());
    }

    void closingKeepsTheLastChange()
    {
        const bool before = GeneralSettings::alwaysShowTabBar();
        toggle(QStringLiteral("Show the tab bar even with one tab"))->click();
        QTest::keyClick(m_dialog.get(), Qt::Key_Escape);
        QVERIFY(!m_dialog->isVisible());
        QCOMPARE(GeneralSettings::alwaysShowTabBar(), !before);
    }

    void cleanup()
    {
        m_dialog.reset();
    }
};

QTEST_MAIN(VbdSettingsTest)
#include "vbdsettingstest.moc"
