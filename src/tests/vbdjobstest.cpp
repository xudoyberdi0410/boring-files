/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Windows for copying, name conflicts, errors and deletion: they appear with a delay, do not cover a question, answer the job.
// Run: boring/dev/test.sh vbdjobstest
// To look at one: VBD_SHOW=progress|many|conflict|folder|itself|resume|blocked|skip|characters|delete|deletemany|trash|full|empty
#include "dolphinmainwindow.h"
#include "jobs/vbdjobparts.h"
#include "jobs/vbdquestions.h"
#include "jobs/vbdtransfers.h"

#include <KConfigGroup>
#include <KIO/CopyJob>
#include <KIO/DeleteOrTrashJob>
#include <KIO/DropJob>
#include <KIO/JobTracker>
#include <KIO/JobUiDelegateFactory>
#include <KJobWidgets>
#include <KSharedConfig>

#include <QDBusConnection>
#include <QDropEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

using namespace VbdJobs;

/** Goes only as far as it is told to. */
class SlowJob : public KJob
{
    Q_OBJECT
public:
    explicit SlowJob(QWidget *window, qulonglong size = 1200 * 1000 * 1000)
        : m_size(size)
    {
        setCapabilities(Killable | Suspendable);
        KJobWidgets::setWindow(this, window);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            advance(qMin<qulonglong>(m_size, processedAmount(Bytes) + 17 * 1000 * 1000));
        });
    }

    void start() override
    {
        KIO::getJobTracker()->registerJob(this);
        Q_EMIT description(
            this,
            QStringLiteral("Examining"),
            {QStringLiteral("Source"), QStringLiteral("/home/user/Downloads/a folder with a long name/Fedora-Workstation-Live-x86_64-41-1.4.iso")},
            {QStringLiteral("Destination"), QStringLiteral("/run/media/user/KINGSTON/Backups/2026/December/Fedora-Workstation-Live-x86_64-41-1.4.iso")});
        setTotalAmount(Bytes, m_size);
        setTotalAmount(Files, 350);
        setTotalAmount(Directories, 10);
        setProcessedAmount(Files, 120);
        setProcessedAmount(Directories, 3);
    }

    void run()
    {
        m_timer.start(200);
    }

    void advance(qulonglong bytes)
    {
        setProcessedAmount(Bytes, bytes);
        emitPercent(bytes, m_size);
    }

    void finish()
    {
        emitResult();
    }

protected:
    bool doKill() override
    {
        return true;
    }
    bool doSuspend() override
    {
        m_timer.stop();
        return true;
    }
    bool doResume() override
    {
        return true;
    }

private:
    qulonglong m_size;
    QTimer m_timer;
};

/** The part of Plasma that says it shows the jobs itself. */
class FakePlasma : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kuiserver")
public Q_SLOTS:
    bool requiresJobTracker()
    {
        return false;
    }
};

class VbdJobsTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<DolphinMainWindow> m_window;

    template<typename T>
    T *dialog() const
    {
        const auto widgets = QApplication::topLevelWidgets();
        for (QWidget *widget : widgets) {
            if (auto *found = qobject_cast<T *>(widget); found && found->isVisible()) {
                return found;
            }
        }
        return nullptr;
    }

    static QStringList buttons(const QWidget *window)
    {
        QStringList names;
        const auto buttons = window->findChildren<Button *>();
        for (const Button *button : buttons) {
            if (button->isVisibleTo(window)) {
                names << button->plainText();
            }
        }
        return names;
    }

    static Button *button(const QWidget *window, const QString &text)
    {
        const auto buttons = window->findChildren<Button *>();
        for (Button *button : buttons) {
            if (button->plainText() == text && button->isVisibleTo(window)) {
                return button;
            }
        }
        return nullptr;
    }

    QString path(const QString &name) const
    {
        return m_dir->filePath(name);
    }

    QUrl url(const QString &name) const
    {
        return QUrl::fromLocalFile(path(name));
    }

    void write(const QString &name, const QByteArray &text, int age = 0) const
    {
        QDir().mkpath(QFileInfo(path(name)).path());
        QFile file(path(name));
        QVERIFY(file.open(QFile::WriteOnly));
        file.write(text);
        file.flush();
        file.setFileTime(QDateTime::currentDateTime().addSecs(-age), QFileDevice::FileModificationTime);
    }

    QByteArray read(const QString &name) const
    {
        QFile file(path(name));
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray("no file");
    }

    KIO::CopyJob *copy(const QStringList &names, const QString &folder) const
    {
        QList<QUrl> urls;
        for (const QString &name : names) {
            urls << url(name);
        }
        auto *job = KIO::copy(urls, url(folder));
        KJobWidgets::setWindow(job, m_window->centralWidget());
        return job;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(!qEnvironmentVariableIsSet("VBD_SHOW")); // the colours are in the settings
        QCoreApplication::setApplicationName(QStringLiteral("boringfiles")); // the windows have their own headers only there
        install();
        QVERIFY(Tracker::self());
        m_window = std::make_unique<DolphinMainWindow>();
        m_window->openDirectories({QUrl::fromLocalFile(QDir::homePath())}, false);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    }

    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        write(QStringLiteral("from/a.txt"), "new a");
        write(QStringLiteral("from/b.txt"), "new b", 5000);
        write(QStringLiteral("to/a.txt"), "old", 1000);
        write(QStringLiteral("to/b.txt"), "newer b");
        QDir().mkpath(path(QStringLiteral("empty")));
    }

    void show()
    {
        const QString what = qEnvironmentVariable("VBD_SHOW");
        if (what.isEmpty()) {
            return;
        }
        QWidget *window = m_window.get();
        const QString home = QDir::homePath();
        const QUrl photo = QUrl::fromLocalFile(home + QStringLiteral("/Pictures/photo-1.jpg")),
                   notes = QUrl::fromLocalFile(home + QStringLiteral("/Documents/notes.txt"));
        const QUrl quarterly =
            QUrl::fromLocalFile(home + QStringLiteral("/Documents/Quarterly report with a very long file name that does not fit in one line.txt"));
        const QDateTime now = QDateTime::currentDateTime();
        const auto conflict = [&](const QUrl &from, const QUrl &to, KIO::RenameDialog_Options options, qint64 one = 5200000, qint64 two = 4100000) {
            new ConflictDialog(window, nullptr, {{from, KIO::filesize_t(one), now.addDays(-40)}, {to, KIO::filesize_t(two), now.addSecs(-3600)}, options});
        };
        using Type = KIO::AskUserActionInterface::DeletionType;
        const auto several = KIO::RenameDialog_MultipleItems | KIO::RenameDialog_Skip;
        if (what == QLatin1String("progress") || what == QLatin1String("many")) {
            for (int i = 0; i < (what == QLatin1String("many") ? 5 : 1); ++i) {
                auto *job = new SlowJob(window);
                job->start();
                job->run();
            }
        } else if (what == QLatin1String("conflict")) {
            conflict(photo, QUrl::fromLocalFile(home + QStringLiteral("/Pictures/photo-2.jpg")), KIO::RenameDialog_Overwrite | several);
        } else if (what == QLatin1String("folder")) {
            conflict(QUrl::fromLocalFile(home + QStringLiteral("/Pictures")),
                     QUrl::fromLocalFile(home + QStringLiteral("/Documents")),
                     KIO::RenameDialog_Overwrite | KIO::RenameDialog_DestIsDirectory | KIO::RenameDialog_SourceIsDirectory | several);
        } else if (what == QLatin1String("itself")) {
            conflict(quarterly, quarterly, KIO::RenameDialog_OverwriteItself);
        } else if (what == QLatin1String("resume")) {
            conflict(photo,
                     QUrl(QStringLiteral("sftp://server/home/me/photo-1.jpg")),
                     KIO::RenameDialog_Overwrite | KIO::RenameDialog_Resume | KIO::RenameDialog_NoRename,
                     1200000000,
                     412000000);
        } else if (what == QLatin1String("blocked")) {
            conflict(notes, QUrl::fromLocalFile(home + QStringLiteral("/Documents/Reports")), KIO::RenameDialog_DestIsDirectory | several);
        } else if (what == QLatin1String("skip")) {
            new VbdJobs::SkipDialog(
                window,
                nullptr,
                KIO::SkipDialog_MultipleItems,
                QStringLiteral(
                    "Could not write to file /run/media/user/KINGSTON/Backups/2026/December/Fedora-Workstation-Live-x86_64-41-1.4.iso.\nDisk full."));
        } else if (what == QLatin1String("characters")) {
            new VbdJobs::SkipDialog(
                window,
                nullptr,
                KIO::SkipDialog_MultipleItems | KIO::SkipDialog_Replace_Invalid_Chars,
                QStringLiteral(
                    "Could not create \"what: a *day*?.txt\". The destination filesystem does not allow the following characters in file names: :*?"));
        } else if (what == QLatin1String("delete")) {
            new DeleteDialog(window, {quarterly}, Type::Delete, true);
        } else if (what == QLatin1String("deletemany")) {
            QList<QUrl> urls;
            for (int i = 0; i < 60; ++i) {
                urls << QUrl::fromLocalFile(home + QStringLiteral("/Downloads/file-%1.txt").arg(i, 2, 10, QLatin1Char('0')));
            }
            new DeleteDialog(window, urls, Type::Delete, true);
        } else if (what == QLatin1String("trash")) {
            new DeleteDialog(window, {photo, notes, quarterly}, Type::Trash, true);
        } else if (what == QLatin1String("full")) {
            new DeleteDialog(window, {photo}, Type::DeleteInsteadOfTrash, false);
        } else if (what == QLatin1String("empty")) {
            new DeleteDialog(window, {}, Type::EmptyTrash, true);
        }
        QTest::qWait(600000);
    }

    void progressAppearsLater()
    {
        auto *job = new SlowJob(m_window->centralWidget());
        job->start();
        QTest::qWait(300);
        QVERIFY(!dialog<TransferWindow>());
        job->advance(120 * 1000 * 1000);
        QTRY_VERIFY(dialog<TransferWindow>());
        auto *window = dialog<TransferWindow>();
        QCOMPARE(window->host(), m_window.get());
        QCOMPARE(window->windowHandle()->transientParent(), m_window->windowHandle());
        QCOMPARE(window->minimumSize(), window->maximumSize()); // nothing can stretch it
        QTRY_VERIFY(window->windowTitle().contains(QLatin1String("10%")));

        // a second job goes to the same window
        auto *second = new SlowJob(m_window->centralWidget());
        second->start();
        QTRY_COMPARE(window->m_cards.size(), 2);
        QCOMPARE(dialog<TransferWindow>(), window);
        second->finish();
        QTRY_COMPARE(window->m_cards.size(), 1);

        // pause and resume
        button(window, QStringLiteral("Pause"))->click();
        QVERIFY(job->isSuspended());
        QTRY_VERIFY(button(window, QStringLiteral("Resume")));
        button(window, QStringLiteral("Resume"))->click();
        QVERIFY(!job->isSuspended());

        // put away and back
        window->close();
        QTRY_VERIFY(window->pill());
        QVERIFY(!window->isVisible());
        QVERIFY(!window->isEmpty());
        QTest::mouseClick(window->pill(), Qt::LeftButton);
        QTRY_VERIFY(window->isVisible());
        QVERIFY(!window->pill());

        QSignalSpy result(job, &KJob::result);
        button(window, QStringLiteral("Cancel"))->click();
        QCOMPARE(result.size(), 1);
        QTRY_VERIFY(!window->isVisible());
        QVERIFY(window->isEmpty());
    }

    void shortJobIsNotShown()
    {
        auto *job = new SlowJob(m_window->centralWidget());
        job->start();
        QTest::qWait(200);
        job->finish();
        QTest::qWait(800);
        QVERIFY(!dialog<TransferWindow>());
    }

    void keepOpen()
    {
        auto *job = new SlowJob(m_window->centralWidget());
        job->start();
        QTRY_VERIFY(dialog<TransferWindow>());
        auto *window = dialog<TransferWindow>();
        auto *toggle = window->findChild<QAbstractButton *>(QString(), Qt::FindChildrenRecursively);
        const auto all = window->findChildren<QAbstractButton *>();
        for (QAbstractButton *candidate : all) {
            if (dynamic_cast<VbdSettings::Toggle *>(candidate)) {
                toggle = candidate;
            }
        }
        toggle->click();
        job->finish();
        QTest::qWait(300);
        QVERIFY(window->isVisible());
        QVERIFY(window->windowTitle().contains(QLatin1String("Done")));
        button(window, QStringLiteral("Close"))->click();
        QTRY_VERIFY(!window->isVisible());
    }

    void questionIsNotCovered()
    {
        auto *other = new SlowJob(m_window->centralWidget()); // its window must not come on top of the question
        other->start();
        auto *job = copy({QStringLiteral("from/a.txt")}, QStringLiteral("to"));
        QSignalSpy result(job, &KJob::result);
        QTRY_VERIFY(dialog<ConflictDialog>());
        auto *question = dialog<ConflictDialog>();
        QCOMPARE(question->parentWidget(), m_window.get());
        QTest::qWait(1500);
        QVERIFY(!dialog<TransferWindow>());
        QVERIFY(question->isVisible());
        QCOMPARE(buttons(question), QStringList({QStringLiteral("Cancel"), QStringLiteral("Replace"), QStringLiteral("Keep both")}));
        button(question, QStringLiteral("Replace"))->click();
        QTRY_COMPARE(result.size(), 1);
        QCOMPARE(read(QStringLiteral("to/a.txt")), "new a");
        QTRY_VERIFY(dialog<TransferWindow>()); // the other job is still there
        auto *window = dialog<TransferWindow>();

        // and it steps aside for the next question
        job = copy({QStringLiteral("from/b.txt")}, QStringLiteral("to"));
        QTRY_VERIFY(dialog<ConflictDialog>());
        QVERIFY(!window->isVisible());
        dialog<ConflictDialog>()->reject();
        QTRY_VERIFY(window->isVisible());
        other->finish();
        QTRY_VERIFY(!window->isVisible());
        QCOMPARE(read(QStringLiteral("to/b.txt")), "newer b");
    }

    void conflictAnswers_data()
    {
        QTest::addColumn<QString>("press");
        QTest::addColumn<bool>("all");
        QTest::addColumn<int>("questions");
        QTest::addColumn<QByteArray>("a");
        QTest::addColumn<QByteArray>("b");
        QTest::addColumn<int>("files");
        QTest::newRow("replace") << QStringLiteral("Replace") << false << 2 << QByteArray("new a") << QByteArray("new b") << 2;
        QTest::newRow("replace all") << QStringLiteral("Replace") << true << 1 << QByteArray("new a") << QByteArray("new b") << 2;
        QTest::newRow("skip") << QStringLiteral("Skip") << false << 2 << QByteArray("old") << QByteArray("newer b") << 2;
        QTest::newRow("skip all") << QStringLiteral("Skip") << true << 1 << QByteArray("old") << QByteArray("newer b") << 2;
        QTest::newRow("both") << QStringLiteral("Keep both") << false << 2 << QByteArray("old") << QByteArray("newer b") << 4;
        QTest::newRow("both all") << QStringLiteral("Keep both") << true << 1 << QByteArray("old") << QByteArray("newer b") << 4;
        QTest::newRow("older") << QStringLiteral("Replace older") << true << 1 << QByteArray("new a") << QByteArray("newer b") << 2;
        QTest::newRow("cancel") << QStringLiteral("Cancel") << false << 1 << QByteArray("old") << QByteArray("newer b") << 2;
    }

    void conflictAnswers()
    {
        QFETCH(QString, press);
        QFETCH(bool, all);
        QFETCH(int, questions);
        auto *job = copy({QStringLiteral("from/a.txt"), QStringLiteral("from/b.txt")}, QStringLiteral("to"));
        QSignalSpy result(job, &KJob::result);
        for (int i = 0; i < questions; ++i) {
            QTRY_VERIFY(dialog<ConflictDialog>());
            auto *question = dialog<ConflictDialog>();
            QVERIFY(!button(question, QStringLiteral("Replace older")));
            if (all) {
                question->m_all->click();
            }
            Button *pressed = button(question, press);
            QVERIFY(pressed);
            pressed->click();
            QTRY_VERIFY(!dialog<ConflictDialog>() || dialog<ConflictDialog>() != question);
        }
        QTRY_COMPARE(result.size(), 1);
        QFETCH(QByteArray, a);
        QFETCH(QByteArray, b);
        QFETCH(int, files);
        QCOMPARE(read(QStringLiteral("to/a.txt")), a);
        QCOMPARE(read(QStringLiteral("to/b.txt")), b);
        QCOMPARE(QDir(path(QStringLiteral("to"))).entryList(QDir::Files).size(), files);
    }

    void foldersAreMerged()
    {
        auto *job = copy({QStringLiteral("from")}, QStringLiteral("empty"));
        QVERIFY(job->exec());
        write(QStringLiteral("from/c.txt"), "c");
        job = copy({QStringLiteral("from")}, QStringLiteral("empty"));
        QSignalSpy result(job, &KJob::result);
        QTRY_VERIFY(dialog<ConflictDialog>());
        auto *folder = dialog<ConflictDialog>();
        QCOMPARE(buttons(folder), QStringList({QStringLiteral("Cancel"), QStringLiteral("Skip"), QStringLiteral("Keep both"), QStringLiteral("Merge")}));
        button(folder, QStringLiteral("Merge"))->click();
        QTRY_VERIFY(dialog<ConflictDialog>() && dialog<ConflictDialog>() != folder);
        dialog<ConflictDialog>()->m_all->click();
        button(dialog<ConflictDialog>(), QStringLiteral("Skip"))->click();
        QTRY_COMPARE(result.size(), 1);
        QCOMPARE(read(QStringLiteral("empty/from/c.txt")), "c");
    }

    void copyOverItself()
    {
        auto *job = copy({QStringLiteral("from/a.txt")}, QStringLiteral("from"));
        QSignalSpy result(job, &KJob::result);
        QTRY_VERIFY(dialog<ConflictDialog>());
        auto *question = dialog<ConflictDialog>();
        QCOMPARE(buttons(question), QStringList({QStringLiteral("Cancel"), QStringLiteral("Make a copy")}));
        question->m_name->setText(QStringLiteral("b.txt"));
        QVERIFY(!button(question, QStringLiteral("Make a copy"))->isEnabled()); // taken as well
        question->m_name->setText(QStringLiteral("100% new.txt"));
        QTest::keyClick(question->m_name, Qt::Key_Return);
        QTRY_COMPARE(result.size(), 1);
        QCOMPARE(read(QStringLiteral("from/100% new.txt")), "new a");
    }

    void everyOptionHasButtons()
    {
        const QUrl from = url(QStringLiteral("from/a.txt")), to = url(QStringLiteral("to/a.txt"));
        const auto names = [&](KIO::RenameDialog_Options options) {
            auto *question = new ConflictDialog(m_window.get(), nullptr, {{from, KIO::filesize_t(-1), {}}, {to, KIO::filesize_t(-1), {}}, options});
            const QStringList result = buttons(question);
            question->reject();
            return result;
        };
        QCOMPARE(names(KIO::RenameDialog_Overwrite | KIO::RenameDialog_Resume | KIO::RenameDialog_NoRename),
                 QStringList({QStringLiteral("Cancel"), QStringLiteral("Start over"), QStringLiteral("Continue")}));
        QCOMPARE(names(KIO::RenameDialog_DestIsDirectory | KIO::RenameDialog_MultipleItems | KIO::RenameDialog_Skip),
                 QStringList({QStringLiteral("Cancel"), QStringLiteral("Skip"), QStringLiteral("Keep both")}));
        const auto skip = [&](KIO::SkipDialog_Options options) {
            auto *question = new VbdJobs::SkipDialog(m_window.get(), nullptr, options, QStringLiteral("Disk full"));
            const QStringList result = buttons(question);
            question->reject();
            return result;
        };
        QCOMPARE(skip({}), QStringList({QStringLiteral("Cancel"), QStringLiteral("Try again")}));
        QCOMPARE(skip(KIO::SkipDialog_Hide_Retry), QStringList({QStringLiteral("OK")}));
        QCOMPARE(skip(KIO::SkipDialog_MultipleItems),
                 QStringList({QStringLiteral("Cancel"), QStringLiteral("Skip all"), QStringLiteral("Skip"), QStringLiteral("Try again")}));
        QCOMPARE(skip(KIO::SkipDialog_MultipleItems | KIO::SkipDialog_Hide_Retry),
                 QStringList({QStringLiteral("Cancel"), QStringLiteral("Skip all"), QStringLiteral("Skip")}));
        QCOMPARE(skip(KIO::SkipDialog_MultipleItems | KIO::SkipDialog_Replace_Invalid_Chars),
                 QStringList(
                     {QStringLiteral("Cancel"), QStringLiteral("Skip all"), QStringLiteral("Skip"), QStringLiteral("Replace all"), QStringLiteral("Replace")}));
        QCOMPARE(skip(KIO::SkipDialog_Replace_Invalid_Chars), QStringList({QStringLiteral("Cancel"), QStringLiteral("Replace")}));
    }

    /** What happens when files are dragged into a folder with Ctrl held. */
    void dropAsksInTheSameWindow()
    {
        QMimeData data;
        data.setUrls({url(QStringLiteral("from/a.txt"))});
        QDropEvent event(QPointF(5, 5), Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, Qt::ControlModifier);
        event.setDropAction(Qt::CopyAction);
        auto *job = KIO::drop(&event, url(QStringLiteral("to")));
        KJobWidgets::setWindow(job, m_window.get());
        QSignalSpy finished(job, &KJob::result);
        QTRY_VERIFY(dialog<VbdJobs::ConflictDialog>());
        button(dialog<VbdJobs::ConflictDialog>(), QStringLiteral("Cancel"))->click();
        QTRY_COMPARE(finished.size(), 1);
    }

    void datesAreLocal()
    {
        const QDateTime now = QDateTime::currentDateTime();
        QCOMPARE(VbdJobs::shortDate(now.toUTC()), VbdJobs::shortDate(now));
        QCOMPARE(VbdJobs::shortDate(now.toUTC(), true), VbdJobs::shortDate(now, true));
        QVERIFY(VbdJobs::shortDate(now).contains(QLocale().toString(now.time(), QLocale::ShortFormat)));
    }

    void skipAnError()
    {
        for (const QString &name : {QStringLiteral("from/closed.txt"), QStringLiteral("from/closed2.txt")}) {
            write(name, "secret");
            QFile::setPermissions(path(name), {});
        }
        auto *job = copy({QStringLiteral("from/a.txt"), QStringLiteral("from/closed.txt"), QStringLiteral("from/closed2.txt")}, QStringLiteral("empty"));
        QSignalSpy result(job, &KJob::result);
        QTRY_VERIFY(dialog<VbdJobs::SkipDialog>());
        QTest::qWait(700);
        QVERIFY(!dialog<TransferWindow>());
        QVERIFY(dialog<VbdJobs::SkipDialog>());
        QCOMPARE(buttons(dialog<VbdJobs::SkipDialog>()),
                 QStringList({QStringLiteral("Cancel"), QStringLiteral("Skip all"), QStringLiteral("Skip"), QStringLiteral("Try again")}));
        button(dialog<VbdJobs::SkipDialog>(), QStringLiteral("Skip all"))->click();
        QTRY_COMPARE(result.size(), 1);
        QCOMPARE(read(QStringLiteral("empty/a.txt")), "new a");
    }

    void deleting()
    {
        const auto settings = [] {
            return KSharedConfig::openConfig(QStringLiteral("kiorc"), KConfig::NoGlobals)->group(QStringLiteral("Confirmations"));
        };
        settings().deleteEntry("ConfirmDelete");
        using Iface = KIO::AskUserActionInterface;
        const auto remove = [this](const QString &name) {
            auto *job = new KIO::DeleteOrTrashJob({url(name)}, Iface::Delete, Iface::DefaultConfirmation, m_window.get());
            job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, m_window.get()));
            job->start();
            return job;
        };
        QSignalSpy cancelled(remove(QStringLiteral("from/a.txt")), &KJob::result);
        QTRY_VERIFY(dialog<DeleteDialog>());
        QCOMPARE(button(dialog<DeleteDialog>(), QStringLiteral("Delete"))->tone(), Button::Danger);
        QTest::keyClick(dialog<DeleteDialog>(), Qt::Key_Escape);
        QTRY_COMPARE(cancelled.size(), 1);
        QVERIFY(QFile::exists(path(QStringLiteral("from/a.txt"))));
        QVERIFY(settings().readEntry("ConfirmDelete", true));

        QSignalSpy deleted(remove(QStringLiteral("from/a.txt")), &KJob::result);
        QTRY_VERIFY(dialog<DeleteDialog>());
        const auto all = dialog<DeleteDialog>()->findChildren<QAbstractButton *>();
        for (QAbstractButton *candidate : all) {
            if (dynamic_cast<VbdSettings::Toggle *>(candidate)) {
                candidate->click();
            }
        }
        button(dialog<DeleteDialog>(), QStringLiteral("Delete"))->click();
        QTRY_COMPARE(deleted.size(), 1);
        QVERIFY(!QFile::exists(path(QStringLiteral("from/a.txt"))));
        QVERIFY(!settings().readEntry("ConfirmDelete", true));

        QSignalSpy silent(remove(QStringLiteral("from/b.txt")), &KJob::result); // no question any more
        QTRY_COMPARE(silent.size(), 1);
        QVERIFY(!QFile::exists(path(QStringLiteral("from/b.txt"))));
        settings().deleteEntry("ConfirmDelete");
    }

    void lostQuestionCancelsTheJob()
    {
        auto *job = copy({QStringLiteral("from/a.txt")}, QStringLiteral("to"));
        QSignalSpy result(job, &KJob::result);
        QTRY_VERIFY(dialog<ConflictDialog>());
        delete dialog<ConflictDialog>();
        QTRY_COMPARE(result.size(), 1);
        QCOMPARE(read(QStringLiteral("to/a.txt")), "old");
    }

    void plasmaShowsTheJobs()
    {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            QSKIP("no D-Bus");
        }
        QThread thread;
        FakePlasma plasma;
        plasma.moveToThread(&thread);
        thread.start();
        auto other = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("plasma"));
        QVERIFY(other.registerObject(QStringLiteral("/JobViewServer"), &plasma, QDBusConnection::ExportAllSlots));
        QVERIFY(other.registerService(QStringLiteral("org.kde.kuiserver")));
        QTRY_COMPARE(Tracker::self()->m_plasmaState, -1);
        QVERIFY(Tracker::self()->plasmaShowsJobs());
        other.unregisterService(QStringLiteral("org.kde.kuiserver"));
        QTRY_COMPARE(Tracker::self()->m_plasmaState, -1);
        QVERIFY(!Tracker::self()->plasmaShowsJobs());
        QDBusConnection::disconnectFromBus(QStringLiteral("plasma"));
        thread.quit();
        thread.wait();
    }

    void workOutlivesTheWindow()
    {
        auto *job = new SlowJob(m_window->centralWidget());
        job->start();
        QTRY_VERIFY(dialog<TransferWindow>());
        auto *window = dialog<TransferWindow>();
        window->close();
        QTRY_VERIFY(window->pill());
        m_window.reset();
        QTRY_VERIFY(window->isVisible()); // there is no corner to stand in any more
        job->finish();
        QTRY_VERIFY(!window->isVisible());
    }
};

QTEST_MAIN(VbdJobsTest)

#include "vbdjobstest.moc"
