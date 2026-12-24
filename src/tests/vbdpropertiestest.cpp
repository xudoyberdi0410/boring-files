/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Properties: the pages of KIO are recognized, name and permissions change on the disk, unknown and changed pages stay visible.
// Run: boring/dev/test.sh vbdpropertiestest
#include "vbdproperties.h"
#include "settings/vbdsettingsrows.h"

#include <KFileItem>
#include <KIO/ChmodJob>
#include <KIO/JobTracker>
#include <KIO/SimpleJob>
#include <KJobTrackerInterface>
#include <KPageWidget>
#include <KPropertiesDialog>
#include <KPropertiesDialogPlugin>

#include <QAbstractEventDispatcher>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTextEdit>
#include <QTreeWidget>

#include <memory>

#include <sys/stat.h>

class ForeignPlugin : public KPropertiesDialogPlugin
{
    Q_OBJECT
public:
    explicit ForeignPlugin(KPropertiesDialog *dialog)
        : KPropertiesDialogPlugin(dialog)
        , field(new QLineEdit)
    {
        auto *page = new QWidget;
        (new QVBoxLayout(page))->addWidget(field);
        dialog->addPage(page, QStringLiteral("&Foreign"));
        connect(field, &QLineEdit::textChanged, this, &KPropertiesDialogPlugin::changed);
    }

    QLineEdit *field;
};

/**
 * Calls a function once, after KIO has started to change the access and before anything is changed.
 * With skipTime() in it the change seems to take long, and the test does not have to wait.
 */
class SlowAccess : public KJobTrackerInterface
{
public:
    explicit SlowAccess(const std::function<void()> &during)
        : m_during(during)
        , m_tracker(KIO::getJobTracker())
    {
        KIO::setJobTracker(this);
    }

    ~SlowAccess() override
    {
        KIO::setJobTracker(m_tracker);
    }

    void registerJob(KJob *job) override
    {
        if (m_during && qobject_cast<KIO::ChmodJob *>(job)) {
            job->installEventFilter(this); // the first MetaCall event of a job starts its work
        }
        m_tracker->registerJob(job);
    }

    void unregisterJob(KJob *job) override
    {
        m_tracker->unregisterJob(job);
    }

    /** Fires every running timer of a second or more, as if that time had passed. */
    static void skipTime()
    {
        QCoreApplication::processEvents();
        auto *dispatcher = QAbstractEventDispatcher::instance();
        // QTimer::singleShot() keeps its timers in the dispatcher, all others belong to the program
        QList<QPointer<QObject>> objects;
        for (QObject *root : {static_cast<QObject *>(dispatcher), static_cast<QObject *>(qApp)}) {
            const auto children = root->findChildren<QObject *>();
            for (QObject *child : children) {
                objects << child;
            }
        }
        for (const QPointer<QObject> &object : std::as_const(objects)) {
            const auto timers = object ? dispatcher->timersForObject(object) : QList<QAbstractEventDispatcher::TimerInfoV2>();
            for (const auto &timer : timers) {
                if (object && timer.interval >= std::chrono::seconds(1)) {
                    QTimerEvent event(timer.timerId);
                    QCoreApplication::sendEvent(object, &event);
                }
            }
        }
        QCoreApplication::processEvents();
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::MetaCall && m_during) {
            object->removeEventFilter(this);
            std::exchange(m_during, {})();
        }
        return false;
    }

private:
    std::function<void()> m_during;
    KJobTrackerInterface *const m_tracker;
};

class VbdPropertiesTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> m_dir;
    QPointer<KPropertiesDialog> m_dialog;
    VbdProperties *m_own = nullptr;

    QString path(const QString &name) const
    {
        return m_dir->filePath(name);
    }

    QString file(const QString &name, mode_t mode = 0644, const QByteArray &text = "text\n") const
    {
        QFile file(path(name));
        if (file.open(QIODevice::WriteOnly)) {
            file.write(text);
        }
        file.close();
        ::chmod(QFile::encodeName(path(name)).constData(), mode);
        return path(name);
    }

    static int mode(const QString &path)
    {
        struct stat info;
        return ::lstat(QFile::encodeName(path).constData(), &info) ? -1 : info.st_mode & 07777;
    }

    void prepare(const QStringList &paths)
    {
        delete m_dialog;
        QList<QUrl> urls;
        for (const QString &path : paths) {
            urls << QUrl::fromLocalFile(path);
        }
        m_dialog = urls.size() == 1 ? new KPropertiesDialog(urls.first()) : new KPropertiesDialog(urls);
        m_dialog->setAttribute(Qt::WA_DeleteOnClose);
    }

    void show()
    {
        m_dialog->show();
        m_own = m_dialog->findChild<VbdProperties *>();
        QVERIFY(m_own);
        QVERIFY(QTest::qWaitForWindowActive(m_dialog));
    }

    void open(const QStringList &paths)
    {
        prepare(paths);
        show();
    }

    QStringList sections() const
    {
        QStringList result;
        for (const auto &section : std::as_const(m_own->m_sections)) {
            result << (section.id.isEmpty() ? QLatin1Char('*') + section.button->text() : section.id);
        }
        return result;
    }

    /** The controls on the page "Access". */
    template<typename T>
    QList<T *> controls() const
    {
        QList<T *> result;
        const auto widgets = m_own->m_accessRows->findChildren<QWidget *>();
        for (QWidget *widget : widgets) {
            if (auto *control = dynamic_cast<T *>(widget)) {
                result << control;
            }
        }
        return result;
    }

    void choose(int who, int what)
    {
        const auto choices = controls<VbdSettings::Segments>();
        QCOMPARE(choices.size(), 3);
        QTest::mouseClick(choices.at(who)->group()->button(what), Qt::LeftButton);
    }

    void setName(const QString &name)
    {
        m_own->findChild<QTextEdit *>()->setPlainText(name);
    }

    /** Opens "Detailed access", sets or clears "Set GID" there and presses OK. */
    void setGroupId(bool set)
    {
        QTimer::singleShot(0, this, [set] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto boxes = dialog->findChildren<QCheckBox *>();
            for (QCheckBox *box : boxes) {
                if (box->toolTip() == QStringLiteral("Set GID")) {
                    box->setChecked(set);
                }
            }
            dialog->accept();
        });
        m_own->m_access.advanced->click();
        QCoreApplication::processEvents(); // the page makes its rows again
    }

    /** Presses OK in the next modal window. */
    void answer(QString *text)
    {
        auto *timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [timer, text] {
            auto *box = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (box) {
                const auto labels = box->findChildren<QLabel *>();
                for (const QLabel *label : labels) {
                    *text += label->text();
                }
                timer->deleteLater();
                box->accept();
            }
        });
        timer->start(50);
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setApplicationName(QStringLiteral("boringfiles"));
        VbdProperties::install(qApp);
    }

    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QApplication::clipboard()->clear();
    }

    void cleanup()
    {
        delete m_dialog;
    }

    /** Fails when KIO has changed a page: then the window shows the old one, and the code has to follow. */
    void pagesAreKnown()
    {
        const auto own = [this] {
            QStringList result = sections();
            result.removeAll(QStringLiteral("*Details")); // Baloo, if it is there
            return result.join(QLatin1Char(' '));
        };
        open({file(QStringLiteral("a.txt"))});
        QCOMPARE(own(), QStringLiteral("general access checksums"));
        open({file(QStringLiteral("a.txt")), file(QStringLiteral("b.txt"))});
        QCOMPARE(own(), QStringLiteral("general access checksums"));
        open({m_dir->path()});
        QCOMPARE(own(), QStringLiteral("general access"));
        QVERIFY(QFile::link(path(QStringLiteral("a.txt")), path(QStringLiteral("link"))));
        open({path(QStringLiteral("link"))});
        QCOMPARE(own(), QStringLiteral("general access"));
        QVERIFY(m_own->m_linkTarget);
        open({file(QStringLiteral("app.desktop"), 0755, "[Desktop Entry]\nType=Application\nName=App\nExec=true\n")});
        QCOMPARE(own(), QStringLiteral("general access checksums program"));
        open({file(QStringLiteral("site.desktop"), 0644, "[Desktop Entry]\nType=Link\nName=Site\nURL=https://kde.org\n")});
        QCOMPARE(own(), QStringLiteral("general access checksums link"));
    }

    void rename()
    {
        file(QStringLiteral("old name.txt"));
        open({path(QStringLiteral("old name.txt"))});
        QVERIFY(m_own->m_bar->isHidden());
        QTest::keyClick(m_dialog, Qt::Key_F2);
        auto *name = m_own->findChild<QTextEdit *>();
        QTRY_VERIFY(name->hasFocus());
        QCOMPARE(name->textCursor().selectedText(), QStringLiteral("old name"));
        QTest::keyClicks(name, QStringLiteral("new"));
        QCOMPARE(name->toPlainText(), QStringLiteral("new.txt"));
        QVERIFY(m_own->m_bar->isVisible());
        QTest::keyClick(name, Qt::Key_Return);
        QTRY_VERIFY(!m_dialog);
        QVERIFY(QFile::exists(path(QStringLiteral("new.txt"))));
        QVERIFY(!QFile::exists(path(QStringLiteral("old name.txt"))));
        QCOMPARE(mode(path(QStringLiteral("new.txt"))), 0644);
    }

    void renameKeepsTheHiddenExtension()
    {
        open({file(QStringLiteral("site.desktop"), 0644, "[Desktop Entry]\nType=Link\nName=Site\nURL=https://kde.org\n")});
        QCOMPARE(m_own->findChild<QTextEdit *>()->toPlainText(), QStringLiteral("site"));
        setName(QStringLiteral("other"));
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QVERIFY(QFile::exists(path(QStringLiteral("other.desktop"))));
    }

    void renameFails()
    {
        QVERIFY(QDir(m_dir->path()).mkdir(QStringLiteral("sub")));
        const QString old = file(QStringLiteral("sub/old.txt"));
        open({old});
        ::chmod(QFile::encodeName(path(QStringLiteral("sub"))).constData(), 0555);
        setName(QStringLiteral("new.txt"));
        QString error;
        answer(&error);
        m_own->save();
        QTRY_VERIFY(!error.isEmpty());
        QTRY_COMPARE(m_own->m_barState, VbdProperties::Bar::Edited);
        QVERIFY(m_dialog->isVisible());
        QVERIFY(QFile::exists(old));
        ::chmod(QFile::encodeName(path(QStringLiteral("sub"))).constData(), 0755);
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QVERIFY(QFile::exists(path(QStringLiteral("sub/new.txt"))));
    }

    void emptyNameIsNotSaved()
    {
        open({file(QStringLiteral("a.txt"))});
        setName(QString());
        QVERIFY(!m_own->m_barSave->isEnabled());
        setName(QStringLiteral("a.txt"));
        QVERIFY(m_own->m_bar->isHidden()); // the same as before, nothing to save
    }

    void closingAsks()
    {
        open({file(QStringLiteral("a.txt"))});
        setName(QStringLiteral("b.txt"));
        QTest::keyClick(m_dialog, Qt::Key_Escape);
        QVERIFY(m_dialog && m_dialog->isVisible());
        QCOMPARE(m_own->m_barState, VbdProperties::Bar::AskClose);
        m_own->m_barBack->click(); // do not save
        QTRY_VERIFY(!m_dialog);
        QVERIFY(QFile::exists(path(QStringLiteral("a.txt"))));

        open({path(QStringLiteral("a.txt"))});
        QTest::keyClick(m_dialog, Qt::Key_Escape);
        QTRY_VERIFY(!m_dialog);
    }

    void access()
    {
        const QString script = file(QStringLiteral("run.sh"), 0644);
        open({script});
        choose(1, 0);
        choose(2, 2);
        controls<VbdSettings::Toggle>().first()->click();
        QCOMPARE(mode(script), 0644); // nothing before "Save"
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QCOMPARE(mode(script), 0707);
    }

    void accessThereAndBack()
    {
        const QString text = file(QStringLiteral("a.txt"), 0644);
        open({text});
        choose(1, 2);
        QVERIFY(m_own->m_bar->isVisible());
        choose(1, 1);
        QVERIFY(m_own->m_bar->isHidden());
        setName(QStringLiteral("b.txt")); // KIO alone would wait for the rights forever
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QCOMPARE(mode(path(QStringLiteral("b.txt"))), 0644);
    }

    void accessOfMany()
    {
        QStringList files;
        for (int i = 0; i < 60; ++i) {
            files << file(QStringLiteral("f%1").arg(i), i % 2 ? 0600 : 0644);
        }
        open(files);
        choose(2, 1);
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        for (int i = 0; i < 60; ++i) {
            QCOMPARE(mode(files.at(i)), i % 2 ? 0604 : 0644); // the group differed and was not touched
        }
    }

    void recursiveAsksAgain()
    {
        QVERIFY(QDir(m_dir->path()).mkpath(QStringLiteral("top/deep")));
        const QString one = file(QStringLiteral("top/one"), 0600), two = file(QStringLiteral("top/deep/two"), 0600);
        open({path(QStringLiteral("top"))});
        const int before = mode(path(QStringLiteral("top")));
        const auto toggles = controls<VbdSettings::Toggle>();
        toggles.last()->click();
        QVERIFY(m_own->willRecurse());
        choose(2, 0);
        m_own->save();
        QCOMPARE(m_own->m_barState, VbdProperties::Bar::AskRecursive);
        QVERIFY(m_own->m_barDanger->isVisible());
        QTest::keyClick(m_dialog->focusWidget(), Qt::Key_Return); // goes back
        QCOMPARE(m_own->m_barState, VbdProperties::Bar::Edited);
        QTest::qWait(200);
        QCOMPARE(mode(path(QStringLiteral("top"))), before);
        QCOMPARE(mode(one), 0600);

        m_own->save();
        m_own->m_barDanger->click();
        QTRY_VERIFY(!m_dialog);
        QCOMPARE(mode(path(QStringLiteral("top"))) & 07, 0);
        QCOMPARE(mode(one), 0640);
        QCOMPARE(mode(two), 0640);
    }

    void folderAlone()
    {
        QVERIFY(QDir(m_dir->path()).mkpath(QStringLiteral("top")));
        const QString one = file(QStringLiteral("top/one"), 0600);
        open({path(QStringLiteral("top"))});
        choose(2, 0);
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QCOMPARE(mode(path(QStringLiteral("top"))) & 07, 0);
        QCOMPARE(mode(one), 0600);
    }

    void detailedAccess()
    {
        const QString program = file(QStringLiteral("run.sh"), 0755);
        const auto change = [this](bool set) {
            QTimer::singleShot(300, this, [set] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto boxes = dialog->findChildren<QCheckBox *>();
                for (QCheckBox *box : boxes) {
                    if (box->text() == QStringLiteral("Runs with the rights of its group")) {
                        box->setChecked(set);
                    }
                }
                dialog->accept();
            });
            m_own->m_access.advanced->click();
            QTest::qWait(50);
        };
        open({program});
        change(false); // OK without a change
        QVERIFY(m_own->m_bar->isHidden());
        change(true);
        QVERIFY(m_own->m_bar->isVisible());
        QCOMPARE(controls<VbdSettings::Segments>().size(), 0); // three choices cannot show it
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QCOMPARE(mode(program), 02755);

        open({program});
        QCOMPARE(controls<VbdSettings::Segments>().size(), 0);
        change(false);
        change(true);
        m_own->save(); // there is nothing to do, the window must not stay forever
        QTRY_VERIFY(!m_dialog);
        QCOMPARE(mode(program), 02755);
    }

    /** The window has to stay until KIO is done: KIO changes the files first, and the folders only when the window still exists. */
    void slowAccess()
    {
        const QString text = file(QStringLiteral("a.txt"));
        const QString folder = path(QStringLiteral("folder"));
        QVERIFY(QDir().mkdir(folder));
        open({text, folder});
        setGroupId(true);
        QVERIFY(m_own->m_advancedChanged);
        bool started = false, waits = false;
        SlowAccess slow([&] {
            started = true;
            SlowAccess::skipTime();
            waits = m_dialog && m_dialog->isVisible() && m_own->m_barState == VbdProperties::Bar::Saving;
        });
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QVERIFY(started);
        QVERIFY(waits);
        QCOMPARE(mode(text) & 02000, 02000);
        QCOMPARE(mode(folder) & 02000, 02000);
    }

    void slowAccessFails()
    {
        const QString text = file(QStringLiteral("a.txt"));
        open({text});
        setGroupId(true);
        SlowAccess slow([&] {
            SlowAccess::skipTime();
            QFile::remove(text);
        });
        QString error;
        answer(&error);
        m_own->save();
        QTRY_VERIFY(!error.isEmpty());
        QVERIFY2(error.contains(QStringLiteral("a.txt")), qPrintable(error));
        QTRY_VERIFY(!m_dialog);
    }

    void twoWindowsSaveAtOnce()
    {
        KJobTrackerInterface *const tracker = KIO::getJobTracker();
        open({file(QStringLiteral("a.txt"))});
        setGroupId(true);
        const std::unique_ptr<KPropertiesDialog> first(m_dialog);
        VbdProperties *const own = m_own;
        m_dialog = nullptr;
        open({file(QStringLiteral("b.txt"))});
        setGroupId(true);
        for (VbdProperties *properties : {own, m_own}) {
            properties->setBar(VbdProperties::Bar::Saving);
            properties->checkSaving();
            QVERIFY(properties->m_watch);
        }
        QTRY_VERIFY(!own->m_watch && !m_own->m_watch);
        KJobTrackerInterface *const after = KIO::getJobTracker();
        KIO::setJobTracker(tracker); // the other tests need it, even if this one fails
        QCOMPARE(after, tracker);
    }

    /** The detailed access is changed and changed back. KIO does nothing then and does not say so, but the new name has to be saved. */
    void nothingToDoForAccess()
    {
        const QString folder = path(QStringLiteral("folder"));
        QVERIFY(QDir().mkdir(folder));
        // only for a folder with a default ACL does KIO notice that nothing has changed
        auto *job = KIO::chmod(QUrl::fromLocalFile(folder), 0755);
        job->addMetaData(QStringLiteral("DEFAULT_ACL_STRING"), QStringLiteral("user::rwx,group::r-x,other::---"));
        QVERIFY(job->exec());
        const int before = mode(folder);
        open({folder});
        if (!m_dialog->item().defaultACL().isValid()) {
            QSKIP("no ACL here");
        }
        setGroupId(true);
        setGroupId(false);
        setName(QStringLiteral("other"));
        QVERIFY(m_own->m_advancedChanged);
        bool started = false;
        SlowAccess slow([&started] {
            started = true;
        });
        m_own->save();
        QTRY_VERIFY_WITH_TIMEOUT(!m_dialog, 2000);
        QVERIFY(!started);
        QCOMPARE(mode(path(QStringLiteral("other"))), before);
    }

    /** KIO gives the right to run a file only to those who may view it, so the switch is off when nobody may. */
    void nobodyViewsNobodyRuns()
    {
        const QString script = file(QStringLiteral("run.sh"), 0);
        open({script});
        auto *run = controls<VbdSettings::Toggle>().first();
        run->click();
        QVERIFY(!run->isEnabled());
        QVERIFY(!run->isChecked());
        QVERIFY(m_own->m_bar->isHidden());
        choose(0, 1);
        QVERIFY(run->isEnabled());
        run->click();
        QVERIFY(run->isChecked());
        choose(0, 0);
        QVERIFY(!run->isEnabled());
        QVERIFY(!run->isChecked());
        QVERIFY(m_own->m_bar->isHidden()); // the same access as at the start, nothing to save
        choose(0, 1);
        QVERIFY(run->isChecked());
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QCOMPARE(mode(script), 0500);
    }

    /** KIO takes a link to a folder for a folder and offers its switches for folders, which do nothing without a real one. */
    void linkToFolderAmongFiles()
    {
        const QString script = file(QStringLiteral("run.sh"));
        const QString folder = path(QStringLiteral("folder")), link = path(QStringLiteral("link"));
        QVERIFY(QDir().mkdir(folder));
        QVERIFY(QFile::link(folder, link));
        const int before = mode(folder);
        open({script, link});
        QCOMPARE(controls<VbdSettings::Toggle>().size(), 0);
        choose(2, 0);
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QCOMPARE(mode(script), 0640);
        QCOMPARE(mode(folder), before);

        open({script, link, folder});
        QCOMPARE(controls<VbdSettings::Toggle>().size(), 2);
        controls<VbdSettings::Toggle>().first()->click();
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QCOMPARE(mode(script), 0640);
        QCOMPARE(mode(folder), before | 01000);
    }

    void unusualNames_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("no-break space") << QStringLiteral("10\u00a0km.txt");
        QTest::newRow("no-break space at the end") << QStringLiteral("10 km\u00a0");
        QTest::newRow("line separator") << QStringLiteral("a\u2028b.txt");
        QTest::newRow("paragraph separator") << QStringLiteral("a\u2029b.txt");
        QTest::newRow("U+FDD0") << QStringLiteral("a\ufdd0b.txt");
        QTest::newRow("U+FDD1") << QStringLiteral("a\ufdd1b.txt");
        QTest::newRow("new line") << QStringLiteral("a\nb.txt");
        QTest::newRow("carriage return") << QStringLiteral("a\rb.txt");
        QTest::newRow("both") << QStringLiteral("a\r\nb\u2029.txt");
    }

    /** Characters that a text field usually changes stay in the name while the user edits another part of it. */
    void unusualNames()
    {
        QFETCH(const QString, name);
        const QString old = file(name);
        QVERIFY(QFile::exists(old));
        open({old});
        auto *field = m_own->findChild<QTextEdit *>();
        field->moveCursor(QTextCursor::Start);
        QTest::keyClicks(field, QStringLiteral("x"));
        QVERIFY(m_own->m_bar->isVisible());
        QTest::keyClick(field, Qt::Key_Backspace);
        QCOMPARE(m_own->m_sourceName->text(), name);
        QVERIFY(m_own->m_bar->isHidden());
        if (name.back().isSpace() || name.contains(QChar(0xfdd0)) || name.contains(QChar(0xfdd1))) {
            return; // cannot be saved: KIO cuts spaces at the end of a new name, and a QUrl cannot have U+FDD0 and U+FDD1
        }
        QTest::keyClicks(field, QStringLiteral("x"));
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QVERIFY(!QFile::exists(old));
        QVERIFY(QFile::exists(path(QLatin1Char('x') + name)));
    }

    void linkTarget()
    {
        file(QStringLiteral("one"));
        file(QStringLiteral("two"));
        QVERIFY(QFile::link(QStringLiteral("one"), path(QStringLiteral("link"))));
        open({path(QStringLiteral("link"))});
        m_own->m_linkTarget->setText(QStringLiteral("two"));
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QCOMPARE(QFile::symLinkTarget(path(QStringLiteral("link"))), path(QStringLiteral("two")));
    }

    void folderIcon()
    {
        open({m_dir->path()});
        m_own->changeIcon(QStringLiteral("folder-red"));
        QFile settings(path(QStringLiteral(".directory")));
        QVERIFY(settings.open(QIODevice::ReadOnly));
        QVERIFY(settings.readAll().contains("Icon=folder-red"));
        settings.close();
        QVERIFY(m_own->m_bar->isHidden()); // already saved
        m_own->changeIcon(QString());
        QVERIFY(settings.open(QIODevice::ReadOnly));
        QVERIFY(!settings.readAll().contains("Icon="));
    }

    void program()
    {
        const QString app = file(QStringLiteral("app.desktop"), 0755, "[Desktop Entry]\nType=Application\nName=App\nExec=true\n");
        open({app});
        m_own->findChild<QLineEdit *>(QStringLiteral("commentEdit"))->setText(QStringLiteral("Does nothing"));
        m_own->changeIcon(QStringLiteral("kate"));
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QFile settings(app);
        QVERIFY(settings.open(QIODevice::ReadOnly));
        const QByteArray text = settings.readAll();
        QVERIFY(text.contains("Comment=Does nothing"));
        QVERIFY(text.contains("Icon=kate"));
        QVERIFY(text.contains("Exec=true"));
    }

    void checksums()
    {
        open({file(QStringLiteral("a.txt"), 0644, "hello")});
        auto *expected = m_own->findChild<QLineEdit *>(QStringLiteral("lineEdit"));
        auto *result = m_own->findChild<QLabel *>(QStringLiteral("feedbackLabel"));
        QVERIFY(result->isHidden());
        QApplication::clipboard()->setText(QStringLiteral("5d41402abc4b2a76b9719d911017c592"));
        m_own->findChild<QPushButton *>(QStringLiteral("pasteButton"))->click();
        QTRY_VERIFY(!m_own->findChild<QLineEdit *>(QStringLiteral("md5LineEdit"))->isHidden());
        QTRY_COMPARE(result->text(), QStringLiteral("Checksums match."));
        expected->setText(QStringLiteral("5d41402abc4b2a76b9719d911017c593"));
        QTRY_VERIFY(result->text().contains(QStringLiteral("do not match")));
        QVERIFY(m_own->m_bar->isHidden());
    }

    void foreignPages()
    {
        prepare({file(QStringLiteral("a.txt"))});
        auto *plugin = new ForeignPlugin(m_dialog);
        show();
        QVERIFY(sections().contains(QStringLiteral("*Foreign")));
        m_own->m_sections.at(sections().indexOf(QStringLiteral("*Foreign"))).button->click(); // the page of Baloo may come after it
        QTRY_VERIFY(plugin->field->isVisible());

        // a page that comes late, the old list of pages takes all of them back for a moment
        m_dialog->addPage(new QLabel(QStringLiteral("late")), QStringLiteral("Late"));
        QTRY_VERIFY(sections().contains(QStringLiteral("*Late")));
        QTRY_VERIFY(plugin->field->isVisible());

        plugin->field->setText(QStringLiteral("value"));
        QVERIFY(m_own->m_bar->isVisible());
        m_own->save();
        QTRY_VERIFY(!m_dialog);
    }

    /** What a newer KIO adds must not get lost. */
    void changedPagesAreShownAsTheyAre()
    {
        prepare({file(QStringLiteral("a.txt"))});
        auto *name = m_dialog->findChild<QLineEdit *>(QStringLiteral("fileNameLineEdit"));
        QWidget *general = name->parentWidget();
        auto *novelty = new QPushButton(QStringLiteral("New"), general);
        novelty->setObjectName(QStringLiteral("newButton"));
        auto *checksums = m_dialog->findChild<QWidget *>(QStringLiteral("ChecksumsWidget"));
        QVERIFY(checksums);
        new QCheckBox(checksums);
        show();
        QCOMPARE(sections().first(), QStringLiteral("*General"));
        QVERIFY(name->isVisible());
        QVERIFY(novelty->isVisible());
        QVERIFY(!sections().contains(QStringLiteral("checksums")));
        name->setText(QStringLiteral("b.txt"));
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QVERIFY(QFile::exists(path(QStringLiteral("b.txt"))));
    }

    void newFromTemplate()
    {
        const QString source = file(QStringLiteral("template.desktop"), 0644, "[Desktop Entry]\nType=Link\nName=Site\nURL=\n");
        QVERIFY(QDir(m_dir->path()).mkdir(QStringLiteral("to")));
        m_dialog = new KPropertiesDialog(QUrl::fromLocalFile(source), QUrl::fromLocalFile(path(QStringLiteral("to"))), QStringLiteral("My site.desktop"));
        show();
        QVERIFY(m_own->m_bar->isVisible());
        setName(QStringLiteral("Other"));
        m_own->save();
        QTRY_VERIFY(!m_dialog);
        QVERIFY(QFile::exists(path(QStringLiteral("to/Other.desktop"))));
        QVERIFY(QFile::exists(source));
    }

    /** Closing in the middle of counting and of a checksum. */
    void closeWhileBusy()
    {
        for (int i = 0; i < 5; ++i) {
            prepare({QStringLiteral("/usr/share")});
            m_dialog->show();
            QTest::qWait(30 * i);
            m_dialog->close();
            QTRY_VERIFY(!m_dialog);
        }
        open({file(QStringLiteral("big"), 0644, QByteArray(80'000'000, 'x'))});
        m_own->findChild<QPushButton *>(QStringLiteral("sha512Button"))->click();
        QTest::qWait(50);
        m_dialog->close();
        QTRY_VERIFY(!m_dialog);
    }
};

QTEST_MAIN(VbdPropertiesTest)

#include "vbdpropertiestest.moc"
