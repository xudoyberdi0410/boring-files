/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Window "Open With": search, own command, terminal, remembering. Any request of KIO for a program gets it.
// Run: boring/dev/test.sh vbdopenwithtest
#include "vbdopenwith.h"
#include "settings/vbdsettingsrows.h"

#include <KApplicationTrader>
#include <KHistoryComboBox>
#include <KIO/ApplicationLauncherJob>
#include <KIO/JobUiDelegateFactory>
#include <KSycoca>
#include <KUrlRequester>

#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

class VbdOpenWithTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    QUrl file(const QString &name)
    {
        QFile file(m_dir.filePath(name));
        if (file.open(QIODevice::WriteOnly)) {
            file.write("text\n");
        }
        return QUrl::fromLocalFile(file.fileName());
    }

    static void app(const QString &id, const QString &name, const QString &more)
    {
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
        QVERIFY(QDir().mkpath(folder));
        QFile file(folder + QLatin1Char('/') + id + QStringLiteral(".desktop"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nExec=true %f\n%2\n").arg(name, more).toUtf8());
    }

    static QStringList shown(const VbdOpenWithDialog &dialog)
    {
        QStringList names;
        for (int i = 0; i < dialog.m_list->count(); ++i) {
            names << dialog.m_list->item(i)->text();
        }
        return names;
    }

    static QString chosen(const VbdOpenWithDialog &dialog)
    {
        return dialog.m_list->currentItem() ? dialog.m_list->currentItem()->text() : QString();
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
        QCoreApplication::setApplicationName(QStringLiteral("boringfiles"));
        app(QStringLiteral("vbdtest-zebra"), QStringLiteral("Zebra Notes"), QStringLiteral("MimeType=text/plain;\nKeywords=stripes;"));
        app(QStringLiteral("vbdtest-console"), QStringLiteral("Zebra Console"), QStringLiteral("Terminal=true"));
        app(QStringLiteral("vbdtest-hidden"), QStringLiteral("Zebra Hidden"), QStringLiteral("NoDisplay=true"));
        KSycoca::self()->ensureCacheValid();
        QVERIFY(KService::serviceByDesktopName(QStringLiteral("vbdtest-zebra")));
    }

    void suggestedFirst()
    {
        VbdOpenWithDialog dialog({file(QStringLiteral("a.txt"))}, {});
        const QStringList names = shown(dialog);
        const qsizetype others = names.indexOf(QStringLiteral("Other apps"));
        QCOMPARE(names.first(), QStringLiteral("Suggested"));
        QVERIFY(names.indexOf(QStringLiteral("Zebra Notes")) < others);
        QVERIFY(names.indexOf(QStringLiteral("Zebra Console")) > others);
        QVERIFY(!names.contains(QStringLiteral("Zebra Hidden")));
        QCOMPARE(chosen(dialog), names.at(1));
        QVERIFY(dialog.m_open->isEnabled());
        QVERIFY(dialog.m_remember);
    }

    void search()
    {
        VbdOpenWithDialog dialog({file(QStringLiteral("a.txt"))}, {});
        dialog.m_search->setText(QStringLiteral("stripes")); // a keyword
        QCOMPARE(shown(dialog), QStringList{QStringLiteral("Zebra Notes")});
        QCOMPARE(chosen(dialog), QStringLiteral("Zebra Notes"));
        dialog.m_search->setText(QStringLiteral("zebra"));
        QCOMPARE(shown(dialog), (QStringList{QStringLiteral("Zebra Notes"), QStringLiteral("Zebra Console")}));
        QTest::keyClick(dialog.m_search, Qt::Key_Down);
        QCOMPARE(chosen(dialog), QStringLiteral("Zebra Console"));
        QTest::keyClick(dialog.m_search, Qt::Key_Down);
        QCOMPARE(chosen(dialog), QStringLiteral("Zebra Console"));
        QVERIFY(dialog.m_terminal->isChecked()); // as the app asks
        QTest::keyClick(dialog.m_search, Qt::Key_Up);
        QVERIFY(!dialog.m_terminal->isChecked());
        dialog.m_search->setText(QStringLiteral("no such app"));
        QVERIFY(shown(dialog).isEmpty());
        QVERIFY(!dialog.m_open->isEnabled());
        dialog.m_search->clear();
        QVERIFY(dialog.m_open->isEnabled());
    }

    void commandInTheSearchField()
    {
        VbdOpenWithDialog dialog({file(QStringLiteral("a.txt"))}, {});
        dialog.m_search->setText(QStringLiteral("test -e"));
        QCOMPARE(dialog.m_list->count(), 1);
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(dialog.service()->exec(), QStringLiteral("test -e"));
    }

    void ownCommand()
    {
        VbdOpenWithDialog dialog({file(QStringLiteral("a.txt"))}, {});
        dialog.m_requester->setText(QStringLiteral("test -f %f"));
        QVERIFY(chosen(dialog).isEmpty()); // one or the other
        dialog.m_terminal->click();
        dialog.m_keepOpen->click();
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(dialog.service()->exec(), QStringLiteral("test -f %f"));
        QVERIFY(dialog.service()->terminal());
        QCOMPARE(dialog.service()->terminalOptions(), QStringLiteral("--noclose"));

        VbdOpenWithDialog next({file(QStringLiteral("a.txt"))}, {});
        QVERIFY(next.m_command->historyItems().contains(QStringLiteral("test -f %f")));
        QVERIFY(next.m_requester->text().isEmpty());
        next.m_requester->setText(QStringLiteral("test"));
        next.m_list->setCurrentRow(1);
        QVERIFY(next.m_requester->text().isEmpty());
    }

    void remember()
    {
        VbdOpenWithDialog dialog({file(QStringLiteral("a.txt"))}, {});
        dialog.m_search->setText(QStringLiteral("zebra notes"));
        dialog.m_remember->click();
        dialog.accept();
        QCOMPARE(dialog.service()->desktopEntryName(), QStringLiteral("vbdtest-zebra"));
        QTRY_COMPARE(KApplicationTrader::preferredService(QStringLiteral("text/plain"))->desktopEntryName(), QStringLiteral("vbdtest-zebra"));
    }

    /** The properties window asks for the app of a type, there is no file to open. */
    void chooseForType()
    {
        VbdOpenWithDialog dialog({}, QStringLiteral("text/plain"));
        QCOMPARE(dialog.m_open->text(), QStringLiteral("Choose"));
        QVERIFY(dialog.m_remember->isChecked());
        QVERIFY(dialog.m_remember->parentWidget()->isHidden());
        dialog.m_search->setText(QStringLiteral("zebra console"));
        dialog.accept();
        QTRY_COMPARE(KApplicationTrader::preferredService(QStringLiteral("text/plain"))->desktopEntryName(), QStringLiteral("vbdtest-console"));
    }

    void rememberForUnknownType()
    {
        const QUrl url = file(QStringLiteral("a.vbdtest"));
        {
            QFile file(url.toLocalFile());
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QByteArray("\x00\x01\x02\x03", 4));
        }
        VbdOpenWithDialog dialog({url}, QStringLiteral("application/octet-stream"));
        QVERIFY(chosen(dialog).isEmpty()); // no guess
        QVERIFY(!dialog.m_open->isEnabled());
        dialog.m_search->setText(QStringLiteral("zebra notes"));
        dialog.m_remember->click();
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        KService::Ptr app;
        QTRY_VERIFY_WITH_TIMEOUT(app = KApplicationTrader::preferredService(QStringLiteral("application/x-extension-vbdtest")),
                                 15000); // Qt looks for new types every 5 s
        QCOMPARE(app->desktopEntryName(), QStringLiteral("vbdtest-zebra"));
    }

    void severalFiles()
    {
        VbdOpenWithDialog same({file(QStringLiteral("a.txt")), file(QStringLiteral("b.txt"))}, {});
        QVERIFY(same.m_remember);
        VbdOpenWithDialog mixed({file(QStringLiteral("a.txt")), file(QStringLiteral("b.png"))}, {});
        QVERIFY(!mixed.m_remember);
        QCOMPARE(shown(mixed).first(), QStringLiteral("All apps"));
    }

    void kioAsksThisWindow()
    {
        VbdOpenWithHandler::install();
        VbdOpenWithHandler::install(); // a second time changes nothing
        QWidget window;
        window.show();
        for (const bool agree : {false, true}) {
            auto *job = new KIO::ApplicationLauncherJob;
            job->setUrls({file(QStringLiteral("a.txt"))});
            job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoWarningHandlingEnabled, &window));
            QSignalSpy finished(job, &KJob::result);
            job->start();
            VbdOpenWithDialog *dialog = nullptr;
            QTRY_VERIFY(dialog = window.findChild<VbdOpenWithDialog *>());
            if (agree) {
                dialog->m_search->setText(QStringLiteral("zebra notes"));
                dialog->accept();
            } else {
                dialog->reject();
            }
            QTRY_COMPARE(finished.count(), 1);
            QCOMPARE(finished.first().first().value<KJob *>()->error(), agree ? 0 : int(KIO::ERR_USER_CANCELED));
            QTRY_VERIFY(!window.findChild<VbdOpenWithDialog *>());
        }
    }
};

QTEST_MAIN(VbdOpenWithTest)
#include "vbdopenwithtest.moc"
