/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Address bar: no buttons in the field, one list below it, Esc and a click elsewhere close the field.
// Run: boring/dev/test.sh vbdaddresstest. With the offscreen platform the list takes the focus from the window.
#include "dolphin_generalsettings.h"
#include "dolphinmainwindow.h"
#include "dolphinurlnavigator.h"
#include "dolphinviewcontainer.h"
#include "vbdaddresslist.h"

#include <QAbstractButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

class VbdAddressTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    std::unique_ptr<DolphinMainWindow> m_window;
    DolphinUrlNavigator *m_navigator = nullptr;
    VbdAddressList *m_list = nullptr;

    QString text() const
    {
        return m_navigator->editor()->lineEdit()->text();
    }

    void open()
    {
        m_navigator->setUrlEditable(true);
        QTRY_VERIFY(m_list->isVisible());
    }

    void key(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QTest::keyClick(m_navigator->editor(), key, modifiers);
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (QGuiApplication::platformName() != QLatin1String("wayland")) {
            QSKIP("needs Wayland");
        }
        QStandardPaths::setTestModeEnabled(true);
        for (const auto &path : {"/one", "/two", "/twenty"}) {
            QVERIFY(QDir().mkpath(m_dir.path() + QLatin1String(path)));
        }
    }

    void init()
    {
        GeneralSettings::setEditableUrl(false);
        m_window = std::make_unique<DolphinMainWindow>();
        m_window->openDirectories({QUrl::fromLocalFile(m_dir.path())}, false);
        m_window->show();
        m_window->QWidget::activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        m_navigator = m_window->findChild<DolphinViewContainer *>()->urlNavigator();
        m_list = static_cast<VbdAddressList *>(m_navigator->findChild<KCompletionBox *>(QStringLiteral("vbd address list")));
        QVERIFY(m_list);
    }

    void cleanup()
    {
        m_window.reset();
    }

    void plainField()
    {
        open();
        QCOMPARE(m_navigator->editor()->lineEdit()->selectedText(), text());
        const auto buttons = m_navigator->findChildren<QAbstractButton *>();
        for (const auto *button : buttons) {
            QVERIFY2(!button->isVisible(), button->metaObject()->className());
        }
        key(Qt::Key_Escape);
        QVERIFY(!m_navigator->isUrlEditable());
        QVERIFY(!m_list->isVisible());
    }

    void everySchemeIsInTheEmptyField()
    {
        open();
        QVERIFY(!m_list->items().contains(QStringLiteral("trash:/")));
        key(Qt::Key_Backspace);
        QTRY_VERIFY(m_list->isVisible());
        const QStringList items = m_list->items();
        for (QString scheme : KProtocolInfo::protocols()) {
            QUrl url;
            url.setScheme(scheme);
            if (scheme != QLatin1String("file") && KProtocolManager::supportsListing(url)) {
                QVERIFY2(items.contains(scheme + QLatin1String("://")) || items.contains(scheme + QLatin1String(":/")), qPrintable(scheme));
            }
        }
        QVERIFY(items.contains(QStringLiteral("/")));
    }

    void serverWaitsForItsName()
    {
        const QUrl before = m_navigator->locationUrl();
        open();
        const int row = m_list->items().indexOf(QStringLiteral("sftp://"));
        if (row < 0) {
            QSKIP("no sftp worker");
        }
        for (int i = 0; i <= row; ++i) {
            key(Qt::Key_Down);
        }
        QCOMPARE(m_list->currentRow(), row);
        key(Qt::Key_Return);
        QVERIFY(m_navigator->isUrlEditable());
        QCOMPARE(text(), QStringLiteral("sftp://"));
        QCOMPARE(m_navigator->locationUrl(), before);
    }

    void typedFolderOpensAndIsRemembered()
    {
        open();
        QTest::keyClicks(m_navigator->editor(), QStringLiteral("tw"));
        QTRY_COMPARE(m_list->count(), 2); // two, twenty
        QVERIFY(!m_list->isStart());
        const QRect row = m_list->visualItemRect(m_list->item(1));
        const QString chosen = m_list->item(1)->text();
        QTest::mouseClick(m_list->viewport(), Qt::LeftButton, Qt::NoModifier, row.center());
        QVERIFY(!m_navigator->isUrlEditable());
        const QString path = m_dir.path() + QLatin1Char('/') + chosen.chopped(1);
        QTRY_COMPARE(VbdAddressList::addressOf(m_navigator->locationUrl()), path);

        cleanup(); // the next window knows it too
        init();
        open();
        QVERIFY(m_list->items().contains(path));
    }

    void clickElsewhereLeavesTheField()
    {
        open();
        m_window->findChild<DolphinViewContainer *>()->view()->setFocus(Qt::MouseFocusReason);
        QTRY_VERIFY(!m_navigator->isUrlEditable());
    }

    void alwaysEditable()
    {
        GeneralSettings::setEditableUrl(true);
        open();
        QTest::keyClicks(m_navigator->editor(), QStringLiteral("zzz"));
        key(Qt::Key_Escape);
        QVERIFY(m_navigator->isUrlEditable());
        QCOMPARE(QDir::cleanPath(text()), m_dir.path());
    }
};

QTEST_MAIN(VbdAddressTest)
#include "vbdaddresstest.moc"
