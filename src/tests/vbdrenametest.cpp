/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// New names for one and many items, and that undoing brings all of them back.
// Run: kde/stand.py start -- .../vbdrenametest
#include "vbdrename.h"
#include "kitemviews/kitemlistcontainer.h"
#include "kitemviews/kitemlistcontroller.h"
#include "kitemviews/kitemmodelbase.h"
#include "vbdnamedialog.h"
#include "vbdnames.h"
#include "vbdrenamedialog.h"
#include "views/dolphinview.h"

#include <KIO/FileUndoManager>
#include <KJob>

#include <QAbstractButton>
#include <QButtonGroup>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>

class VbdNamesTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        static QTemporaryDir home;
        for (const char *name : {"XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"}) {
            qputenv(name, QFile::encodeName(home.path() + QLatin1Char('/') + QLatin1String(name)));
        }
    }

private Q_SLOTS:
    void init();
    void rule_data();
    void rule();
    void problems();
    void otherFolders();
    void renamesAndUndoes_data();
    void renamesAndUndoes();
    void undoesWhatWasDoneBeforeAnError();
    void renamesFolders();
    void manyFiles();
    void windowForSeveral();
    void windowRemembersTheWay();
    void windowSeesANewFile();
    void windowForOne();
    void viewShowsTheNewNames();
    void placeText();

private:
    KFileItemList create(const QStringList &names, bool folders = false);
    QStringList contents() const; // "name=what was written into it"
    static VbdRenameRule newName(const QString &name, int first = 1, int digits = 1);

    std::unique_ptr<QTemporaryDir> m_dir;
};

void VbdNamesTest::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
}

KFileItemList VbdNamesTest::create(const QStringList &names, bool folders)
{
    KFileItemList items;
    for (const QString &name : names) {
        const QString path = m_dir->filePath(name);
        if (folders) {
            QDir().mkpath(path);
        } else {
            QDir().mkpath(QFileInfo(path).path());
            QFile file(path);
            [[maybe_unused]] const bool open = file.open(QIODevice::WriteOnly);
            file.write(name.toUtf8());
        }
        items << KFileItem(QUrl::fromLocalFile(path));
    }
    return items;
}

QStringList VbdNamesTest::contents() const
{
    QStringList result;
    const auto names = QDir(m_dir->path()).entryList(QDir::Files | QDir::Hidden, QDir::Name);
    for (const QString &name : names) {
        QFile file(m_dir->filePath(name));
        [[maybe_unused]] const bool open = file.open(QIODevice::ReadOnly);
        result << name + QLatin1Char('=') + QString::fromUtf8(file.readAll());
    }
    return result;
}

VbdRenameRule VbdNamesTest::newName(const QString &name, int first, int digits)
{
    VbdRenameRule rule;
    rule.name = name;
    rule.first = first;
    rule.digits = digits;
    return rule;
}

void VbdNamesTest::rule_data()
{
    QTest::addColumn<VbdRenameRule>("rule");
    QTest::addColumn<QStringList>("names");

    QTest::newRow("nothing typed") << newName({}) << QStringList{"b one.jpg", "a one.tar.gz", "README"};
    QTest::newRow("number after a word") << newName("Trip") << QStringList{"Trip 1.jpg", "Trip 2.tar.gz", "Trip 3"};
    QTest::newRow("number after a sign") << newName("trip_", 9, 2) << QStringList{"trip_09.jpg", "trip_10.tar.gz", "trip_11"};
    QTest::newRow("place") << newName("Day # in Rome") << QStringList{"Day 1 in Rome.jpg", "Day 2 in Rome.tar.gz", "Day 3 in Rome"};
    QTest::newRow("digits from the place") << newName("###", 0) << QStringList{"000.jpg", "001.tar.gz", "002"};
    QTest::newRow("last place") << newName("#a ##") << QStringList{"#a 01.jpg", "#a 02.tar.gz", "#a 03"};
    VbdRenameRule rule = newName("x#");
    rule.number = false;
    QTest::newRow("no number") << rule << QStringList{"x#.jpg", "x#.tar.gz", "x#"};
    rule = newName({});
    rule.oldName = VbdRenameRule::AtStart;
    QTest::newRow("old name and number") << rule << QStringList{"b one 1.jpg", "a one 2.tar.gz", "README 3"};
    rule = newName("#_");
    rule.oldName = VbdRenameRule::AtEnd;
    QTest::newRow("number before the old name") << rule << QStringList{"1_b one.jpg", "2_a one.tar.gz", "3_README"};

    VbdRenameRule replace;
    replace.way = VbdRenameRule::ReplaceText;
    replace.find = "One";
    QTest::newRow("other letters") << replace << QStringList{"b one.jpg", "a one.tar.gz", "README"};
    replace.exactCase = false;
    replace.with = "two";
    QTest::newRow("any letters") << replace << QStringList{"b two.jpg", "a two.tar.gz", "README"};
    replace.find = "b";
    replace.with.clear();
    QTest::newRow("space is not left at the start") << replace << QStringList{"one.jpg", "a one.tar.gz", "README"};
    replace.find = "jpg";
    replace.with = "png";
    QTest::newRow("extension stays") << replace << QStringList{"b one.jpg", "a one.tar.gz", "README"};

    VbdRenameRule add;
    add.way = VbdRenameRule::AddText;
    add.text = "2024-";
    QTest::newRow("before") << add << QStringList{"2024-b one.jpg", "2024-a one.tar.gz", "2024-README"};
    add.text = " (old/new)";
    add.textAtEnd = true;
    QTest::newRow("after") << add << QStringList{"b one (old⁄new).jpg", "a one (old⁄new).tar.gz", "README (old⁄new)"};
}

void VbdNamesTest::rule()
{
    QFETCH(VbdRenameRule, rule);
    QFETCH(QStringList, names);
    VbdRenamePlan plan(create({"b one.jpg", "a one.tar.gz", "README"}));
    plan.setRule(rule);
    QCOMPARE((QStringList{plan.newName(0), plan.newName(1), plan.newName(2)}), names);
}

void VbdNamesTest::problems()
{
    VbdRenamePlan plan(create({"a.txt", "b.txt", "c.png"}));
    plan.setContents(plan.folders().first(), {"a.txt", "b.txt", "c.png", "New 2.txt", "taken.png"});

    plan.setRule(newName("New"));
    QCOMPARE(plan.problem(0), VbdRenamePlan::NoProblem);
    QCOMPARE(plan.problem(1), VbdRenamePlan::Taken);
    QCOMPARE(plan.problems(), 1);
    QCOMPARE(plan.firstProblem(), 1);

    VbdRenameRule rule = newName("same");
    rule.number = false; // one name for all is fine when the extensions differ
    plan.setRule(rule);
    QCOMPARE(plan.problem(0), VbdRenamePlan::Repeated);
    QCOMPARE(plan.problem(1), VbdRenamePlan::Repeated);
    QCOMPARE(plan.problem(2), VbdRenamePlan::NoProblem);

    rule = VbdRenameRule();
    rule.way = VbdRenameRule::ReplaceText;
    rule.find = "a";
    plan.setRule(rule);
    QCOMPARE(plan.problem(0), VbdRenamePlan::Empty);
    rule.with = "b"; // b.txt keeps its name
    plan.setRule(rule);
    QCOMPARE(plan.problem(0), VbdRenamePlan::Repeated);
    QCOMPARE(plan.problem(1), VbdRenamePlan::NoProblem);
    rule.with = QString(300, 'x');
    plan.setRule(rule);
    QCOMPARE(plan.problem(0), VbdRenamePlan::TooLong);
    rule.with = ".a";
    plan.setRule(rule);
    QVERIFY(plan.becomesHidden(0));
    QCOMPARE(plan.problems(), 0);

    VbdRenamePlan folder(create({"x"}, true));
    rule.find = "x";
    rule.with = "..";
    folder.setRule(rule);
    QCOMPARE(folder.problem(0), VbdRenamePlan::Reserved);
}

void VbdNamesTest::otherFolders()
{
    // search results: the same name twice is fine in two folders
    VbdRenamePlan plan(create({"one/a.txt", "two/b.txt"}));
    QCOMPARE(plan.folders().size(), 2);
    VbdRenameRule rule = newName("same");
    rule.number = false;
    plan.setRule(rule);
    QCOMPARE(plan.problems(), 0);
    plan.setContents(plan.folders().at(1), {"b.txt", "same.txt"});
    QCOMPARE(plan.problem(0), VbdRenamePlan::NoProblem);
    QCOMPARE(plan.problem(1), VbdRenamePlan::Taken);
}

void VbdNamesTest::renamesAndUndoes_data()
{
    QTest::addColumn<QStringList>("before");
    QTest::addColumn<VbdRenameRule>("rule");
    QTest::addColumn<QStringList>("after");

    QTest::newRow("plain") << QStringList{"a.txt", "b.txt"} << newName("n") << QStringList{"n 1.txt=a.txt", "n 2.txt=b.txt"};
    QTest::newRow("shift up") << QStringList{"1.txt", "2.txt", "3.txt"} << newName("#", 2) << QStringList{"2.txt=1.txt", "3.txt=2.txt", "4.txt=3.txt"};
    QTest::newRow("shift down") << QStringList{"2.txt", "3.txt", "4.txt"} << newName("#", 1) << QStringList{"1.txt=2.txt", "2.txt=3.txt", "3.txt=4.txt"};
    QTest::newRow("exchange") << QStringList{"2.txt", "1.txt"} << newName("#") << QStringList{"1.txt=2.txt", "2.txt=1.txt"};
    QTest::newRow("circle and a tail") << QStringList{"2.txt", "3.txt", "1.txt", "9.txt"} << newName("#")
                                       << QStringList{"1.txt=2.txt", "2.txt=3.txt", "3.txt=1.txt", "4.txt=9.txt"};
    QTest::newRow("no extension") << QStringList{"2", "1", "x"} << newName("#") << QStringList{"1=2", "2=1", "3=x"};
}

void VbdNamesTest::renamesAndUndoes()
{
    QFETCH(QStringList, before);
    QFETCH(VbdRenameRule, rule);
    QFETCH(QStringList, after);
    const KFileItemList items = create(before);
    const QStringList original = contents();
    VbdRenamePlan plan(items);
    plan.setRule(rule);
    QCOMPARE(plan.problems(), 0);

    auto *rename = new VbdRename(items, nullptr);
    QSignalSpy finished(rename, &VbdRename::renamingFinished);
    QSignalSpy recorded(KIO::FileUndoManager::self(), &KIO::FileUndoManager::jobRecordingFinished);
    rename->start(plan);
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(contents(), after);
    const auto urls = finished.first().first().value<QList<QUrl>>();
    QCOMPARE(urls.size(), items.size());
    for (int i = 0; i < urls.size(); ++i) {
        QVERIFY(after.contains(urls.at(i).fileName() + QLatin1Char('=') + before.at(i)));
    }

    QTRY_COMPARE(recorded.size(), 1);
    QSignalSpy undone(KIO::FileUndoManager::self(), &KIO::FileUndoManager::undoJobFinished);
    KIO::FileUndoManager::self()->undo();
    QTRY_COMPARE(undone.size(), 1);
    QCOMPARE(contents(), original);
}

void VbdNamesTest::undoesWhatWasDoneBeforeAnError()
{
    const KFileItemList items = create({"a.txt", "b.txt", "c.txt"});
    VbdRenamePlan plan(items);
    plan.setRule(newName("n"));
    create({"n 3.txt"}); // after the check
    const QStringList original = contents();

    auto *rename = new VbdRename(items, nullptr);
    QSignalSpy failed(rename, &VbdRename::error);
    QSignalSpy recorded(KIO::FileUndoManager::self(), &KIO::FileUndoManager::jobRecordingFinished);
    rename->start(plan);
    QTRY_COMPARE(failed.size(), 1);
    QTRY_COMPARE(recorded.size(), 1);
    QCOMPARE(contents(), (QStringList{"c.txt=c.txt", "n 1.txt=a.txt", "n 2.txt=b.txt", "n 3.txt=n 3.txt"}));
    QSignalSpy undone(KIO::FileUndoManager::self(), &KIO::FileUndoManager::undoJobFinished);
    KIO::FileUndoManager::self()->undo();
    QTRY_COMPARE(undone.size(), 1);
    QCOMPARE(contents(), original);
}

void VbdNamesTest::renamesFolders()
{
    const KFileItemList items = create({"Vol.1.zip", "Vol.2.zip"}, true);
    VbdRenamePlan plan(items);
    VbdRenameRule rule;
    rule.way = VbdRenameRule::AddText;
    rule.text = " new";
    rule.textAtEnd = true;
    plan.setRule(rule);
    QCOMPARE(plan.newName(0), "Vol.1.zip new"); // folders have no extension
    auto *rename = new VbdRename(items, nullptr);
    QSignalSpy finished(rename, &VbdRename::renamingFinished);
    rename->start(plan);
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(QDir(m_dir->path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot), (QStringList{"Vol.1.zip new", "Vol.2.zip new"}));
}

void VbdNamesTest::manyFiles()
{
    KFileItemList items;
    for (int i = 0; i < 20000; ++i) {
        items << KFileItem(QUrl::fromLocalFile(m_dir->filePath(QStringLiteral("IMG_%1.jpg").arg(i))), QStringLiteral("image/jpeg"), S_IFREG);
    }
    VbdRenamePlan plan(items);
    QElapsedTimer timer;
    timer.start();
    plan.setRule(newName("Trip"));
    qInfo() << "names of 20000 files, ms:" << timer.elapsed();
    QVERIFY(timer.elapsed() < 500);
    QCOMPARE(plan.steps().size(), 20000);
}

void VbdNamesTest::windowForSeveral()
{
    VbdRenameDialog dialog(create({"a.txt", "b.txt"}), nullptr);
    create({"Photo 2.txt"});
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QVERIFY(!dialog.m_button->isEnabled());
    QCOMPARE(dialog.focusWidget(), dialog.m_name);

    dialog.readFolders();
    QTest::keyClicks(dialog.m_name, "Photo");
    QVERIFY(!dialog.m_button->isEnabled());
    QVERIFY(dialog.m_show->isVisible());
    dialog.m_first->setValue(5);
    QVERIFY(dialog.m_button->isEnabled());
    QVERIFY(!dialog.m_show->isVisible());
    dialog.m_digits->setCurrentIndex(2);
    QCOMPARE(dialog.plan().newName(1), "Photo 006.txt");
    dialog.m_oldName->button(VbdRenameRule::AtStart)->click();
    QCOMPARE(dialog.plan().newName(1), "b Photo 006.txt");

    dialog.m_way->button(VbdRenameRule::ReplaceText)->click();
    QVERIFY(dialog.m_find->isVisible() && !dialog.m_name->isVisible());
    QVERIFY(!dialog.m_button->isEnabled());
    dialog.m_find->setText("zzz");
    QVERIFY(!dialog.m_button->isEnabled());
    dialog.m_find->setText("a");
    dialog.m_with->setText("c");
    QVERIFY(dialog.m_button->isEnabled());
    QCOMPARE(dialog.plan().changed(), 1);

    dialog.m_way->button(VbdRenameRule::AddText)->click();
    QVERIFY(!dialog.m_more->isVisible());
    dialog.m_text->setText("x");
    dialog.m_place->button(1)->click();
    QCOMPARE(dialog.plan().newName(0), "ax.txt");
}

void VbdNamesTest::windowRemembersTheWay()
{
    const KFileItemList items = create({"a.txt", "b.txt"});
    {
        VbdRenameDialog dialog(items, nullptr);
        dialog.m_way->button(VbdRenameRule::AddText)->click();
        dialog.m_text->setText("x");
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
    }
    VbdRenameDialog dialog(items, nullptr);
    QCOMPARE(dialog.m_way->checkedId(), int(VbdRenameRule::AddText));
    dialog.m_way->button(VbdRenameRule::NewName)->click();
    dialog.m_name->setText("x");
    dialog.accept();
}

void VbdNamesTest::windowSeesANewFile()
{
    VbdRenameDialog dialog(create({"a.txt", "b.txt"}), nullptr);
    dialog.show();
    dialog.m_name->setText("Photo");
    QVERIFY(dialog.m_button->isEnabled());
    create({"Photo 1.txt"});
    dialog.accept();
    QVERIFY(dialog.isVisible());
    QVERIFY(!dialog.m_button->isEnabled());
}

void VbdNamesTest::windowForOne()
{
    const KFileItemList items = create({"photo.tar.gz"});
    create({"taken"});
    auto *rename = new VbdRename(items, nullptr);
    QSignalSpy finished(rename, &VbdRename::renamingFinished);
    rename->open();
    auto *dialog = qobject_cast<VbdNameDialog *>(QApplication::activeModalWidget());
    QVERIFY(dialog);
    QCOMPARE(dialog->m_edit->selectedText(), "photo");
    QVERIFY(!dialog->m_button->isEnabled());
    dialog->m_edit->setText("taken");
    QTRY_VERIFY(!dialog->m_button->isEnabled());
    dialog->m_edit->setText("other.zip");
    QVERIFY(!dialog->m_message->text().isEmpty()); // another extension
    QVERIFY(dialog->m_button->isEnabled());
    QTest::keyClick(dialog->m_edit, Qt::Key_Return); // before the folder has been looked at
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(contents(), (QStringList{"other.zip=photo.tar.gz", "taken=taken"}));
    QTRY_VERIFY(KIO::FileUndoManager::self()->isUndoAvailable());
    QSignalSpy undone(KIO::FileUndoManager::self(), &KIO::FileUndoManager::undoJobFinished);
    KIO::FileUndoManager::self()->undo();
    QTRY_COMPARE(undone.size(), 1);
    QCOMPARE(contents(), (QStringList{"photo.tar.gz=photo.tar.gz", "taken=taken"}));
}

void VbdNamesTest::viewShowsTheNewNames()
{
    create({"1.txt", "2.txt", "3.txt"});
    DolphinView view(QUrl::fromLocalFile(m_dir->path()), nullptr);
    QSignalSpy loaded(&view, &DolphinView::directoryLoadingCompleted);
    view.resize(600, 400);
    view.show();
    QVERIFY(loaded.wait());
    view.selectAll();
    view.renameSelectedItems();
    auto *dialog = view.findChild<VbdRenameDialog *>();
    QVERIFY(dialog);
    dialog->m_way->button(VbdRenameRule::NewName)->click();
    dialog->m_name->setText("#");
    dialog->m_first->setValue(2);
    dialog->accept();
    const auto shown = [&view] {
        QStringList names;
        const auto *model = view.findChild<KItemListContainer *>()->controller()->model();
        for (int i = 0; i < model->count(); ++i) {
            names << model->data(i).value("text").toString();
        }
        return names;
    };
    QTRY_COMPARE(shown(), (QStringList{"2.txt", "3.txt", "4.txt"}));
    QCOMPARE(contents(), (QStringList{"2.txt=1.txt", "3.txt=2.txt", "4.txt=3.txt"}));
}

void VbdNamesTest::placeText()
{
    const QString home = VbdNames::placeText(QUrl::fromLocalFile(QDir::homePath()));
    QVERIFY(!home.contains('/'));
    QCOMPARE(VbdNames::placeText(QUrl::fromLocalFile(QDir::homePath() + "/one/two/")), home + " › one › two");
    QCOMPARE(VbdNames::placeText(QUrl::fromLocalFile(QDir::homePath() + "/1/2/3/4/5")), home + " › … › 4 › 5");
    QVERIFY(!VbdNames::placeText(QUrl::fromLocalFile("/")).isEmpty());
}

QTEST_MAIN(VbdNamesTest)

#include "vbdrenametest.moc"
