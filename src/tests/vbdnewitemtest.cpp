/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// The window for a new folder and a new file, whichever way it is opened.
// Run: kde/stand.py start -- .../vbdnewitemtest
#include "dolphinnewfilemenu.h"
#include "vbdnamedialog.h"

#include <KDesktopFile>
#include <KIO/FileUndoManager>

#include <QApplication>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class VbdNamesTest : public QObject // a friend of the windows
{
    Q_OBJECT

public:
    static void initMain()
    {
        static QTemporaryDir home;
        for (const char *name : {"XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"}) {
            qputenv(name, QFile::encodeName(home.path() + QLatin1Char('/') + QLatin1String(name)));
        }
        // two templates of the user, one is a link to a file next to it
        const QString templates = home.path() + QStringLiteral("/XDG_DATA_HOME/templates/");
        QDir().mkpath(templates + QStringLiteral(".source"));
        write(templates + QStringLiteral(".source/Letter.txt"), "Dear friend");
        write(templates + QStringLiteral("Letter.desktop"), "[Desktop Entry]\nName=Letter...\nType=Link\nURL=.source/Letter.txt\nIcon=text-plain\n");
        write(templates + QStringLiteral("Report.md"), "# Report");
    }

private Q_SLOTS:
    void init();
    void cleanup();
    void createsAFolder();
    void undoesAFolder();
    void nestedFolders();
    void checksTheName_data();
    void checksTheName();
    void enterBeforeTheCheckIsDone();
    void iconOfAFolder();
    void createsAFile();
    void templatesOfTheUser();
    void otherEntriesStayWithKio();
    void cancel();
    void errorLetsCreateAgain();

private:
    static void write(const QString &path, const QByteArray &text)
    {
        QFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(text);
        }
    }

    VbdNameDialog *window();
    QAction *entry(const QString &text) const;

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<QWidget> m_parent;
    DolphinNewFileMenu *m_menu = nullptr;
};

void VbdNamesTest::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    m_parent = std::make_unique<QWidget>();
    m_parent->show();
    m_menu = new DolphinNewFileMenu(nullptr, nullptr, m_parent.get());
    m_menu->checkUpToDate();
    m_menu->setWorkingDirectory(QUrl::fromLocalFile(m_dir->path()));
}

void VbdNamesTest::cleanup()
{
    m_parent.reset();
}

VbdNameDialog *VbdNamesTest::window()
{
    VbdNameDialog *found = nullptr;
    [&] {
        QTRY_VERIFY(found = m_parent->findChild<VbdNameDialog *>());
    }();
    return found;
}

QAction *VbdNamesTest::entry(const QString &text) const
{
    const auto actions = m_menu->menu()->actions();
    for (QAction *action : actions) {
        if (action->text().remove(QLatin1Char('&')).startsWith(text)) {
            return action;
        }
    }
    return nullptr;
}

void VbdNamesTest::createsAFolder()
{
    QSignalSpy created(m_menu, &KNewFileMenu::directoryCreated);
    QDir(m_dir->path()).mkdir("New Folder");
    m_menu->createDirectory();
    QVERIFY(m_menu->isCreateDirectoryRunning());
    VbdNameDialog *dialog = window();
    QVERIFY(dialog);
    QCOMPARE(dialog->name(), "New Folder (1)");
    QCOMPARE(dialog->m_edit->selectedText(), "New Folder (1)");
    dialog->m_edit->setText("Photos  ");
    dialog->accept();
    QTRY_COMPARE(created.size(), 1);
    QVERIFY(QFileInfo(m_dir->filePath("Photos")).isDir());
    QVERIFY(!m_menu->isCreateDirectoryRunning());

    // the first entry of the menu does the same
    m_menu->menu()->actions().first()->trigger();
    QTRY_COMPARE(m_parent->findChildren<VbdNameDialog *>().size(), 1);
}

void VbdNamesTest::undoesAFolder()
{
    QSignalSpy recorded(KIO::FileUndoManager::self(), &KIO::FileUndoManager::jobRecordingFinished);
    m_menu->createDirectory();
    window()->accept();
    QTRY_COMPARE(recorded.size(), 1);
    QVERIFY(QFileInfo::exists(m_dir->filePath("New Folder")));
    KIO::FileUndoManager::self()->undo();
    QTRY_VERIFY(!QFileInfo::exists(m_dir->filePath("New Folder")));
}

void VbdNamesTest::nestedFolders()
{
    QSignalSpy created(m_menu, &KNewFileMenu::directoryCreated);
    m_menu->createDirectory();
    VbdNameDialog *dialog = window();
    dialog->m_edit->setText("a/b c/d");
    QVERIFY(dialog->m_message->text().contains("a › b c › d"));
    dialog->accept();
    QTRY_COMPARE(created.size(), 1);
    QVERIFY(QFileInfo(m_dir->filePath("a/b c/d")).isDir());
    QCOMPARE(created.first().first().toUrl(), QUrl::fromLocalFile(m_dir->filePath("a/b c/d")));
}

void VbdNamesTest::checksTheName_data()
{
    QTest::addColumn<bool>("folder");
    QTest::addColumn<QString>("name");
    QTest::addColumn<bool>("allowed");
    QTest::addColumn<bool>("message");

    QTest::newRow("plain") << true << "one" << true << false;
    QTest::newRow("empty") << true << "" << false << false;
    QTest::newRow("spaces") << true << "   " << false << false;
    QTest::newRow("slash only") << true << "/" << false << false;
    QTest::newRow("dots") << true << ".." << false << true;
    QTest::newRow("taken folder") << true << "folder" << false << true;
    QTest::newRow("taken by a file") << true << "file" << false << true;
    QTest::newRow("in a file") << true << "file/x" << false << true;
    QTest::newRow("in a folder") << true << "folder/x" << true << true;
    QTest::newRow("hidden") << true << ".one" << true << true;
    QTest::newRow("home") << true << "~" << false << true;
    QTest::newRow("no such user") << true << "~nobody-here" << true << true;
    QTest::newRow("user") << true << "~root" << false << true;
    QTest::newRow("space first") << true << " one" << true << true;
    QTest::newRow("too long") << true << QString(256, 'x') << false << true;
    QTest::newRow("too long part") << true << "a/" + QString(256, 'x') << false << true;
    QTest::newRow("file with a slash") << false << "a/b" << true << true;
    QTest::newRow("hidden file") << false << ".b" << true << true;
}

void VbdNamesTest::checksTheName()
{
    QFETCH(bool, folder);
    QFETCH(QString, name);
    QFETCH(bool, allowed);
    QFETCH(bool, message);
    QDir(m_dir->path()).mkdir("folder");
    write(m_dir->filePath("file"), "");
    VbdNameDialog dialog(folder ? VbdNameDialog::NewFolder : VbdNameDialog::NewFile, QUrl::fromLocalFile(m_dir->path()), "start", {}, nullptr);
    dialog.m_edit->setText(name);
    QTRY_VERIFY(!dialog.m_valid || dialog.m_checked);
    QCOMPARE(dialog.m_button->isEnabled(), allowed);
    QCOMPARE(!dialog.m_message->text().isEmpty(), message);
}

void VbdNamesTest::enterBeforeTheCheckIsDone()
{
    QDir(m_dir->path()).mkdir("folder");
    VbdNameDialog dialog(VbdNameDialog::NewFolder, QUrl::fromLocalFile(m_dir->path()), "start", {}, nullptr);
    dialog.show();
    QSignalSpy accepted(&dialog, &QDialog::accepted);
    dialog.m_edit->setText("folder");
    dialog.accept();
    QTRY_VERIFY(!dialog.m_button->isEnabled());
    QVERIFY(dialog.isVisible());
    dialog.m_edit->setText("other");
    dialog.accept();
    QTRY_COMPARE(accepted.size(), 1);
}

void VbdNamesTest::iconOfAFolder()
{
    QString asked = "nothing";
    VbdNameDialog::setIconChooser([&asked](QWidget *, const QString &current, const std::function<void(const QString &)> &done) {
        asked = current;
        done("folder-games");
    });
    QSignalSpy created(m_menu, &KNewFileMenu::directoryCreated);
    m_menu->createDirectory();
    VbdNameDialog *dialog = window();
    const auto buttons = dialog->findChildren<QAbstractButton *>();
    const auto named = [&buttons](const QString &name) {
        const auto it = std::find_if(buttons.cbegin(), buttons.cend(), [&name](const QAbstractButton *button) {
            return button->accessibleName() == name || button->text() == name;
        });
        return it == buttons.cend() ? nullptr : *it;
    };
    named("Color and icon")->click();
    QVERIFY(named("Red")->isVisible());
    named("Red")->click();
    QCOMPARE(dialog->iconName(), "folder-red");
    named("Usual")->click();
    QCOMPARE(dialog->iconName(), "");
    named("Red")->click();
    named("Other icon…")->click();
    QCOMPARE(asked, "folder-red");
    QCOMPARE(dialog->iconName(), "folder-games");
    dialog->m_edit->setText("Games");
    dialog->accept();
    QTRY_COMPARE(created.size(), 1);
    QCOMPARE(KDesktopFile(m_dir->filePath("Games/.directory")).readIcon(), "folder-games");

    // the taken icon is offered next time, and the part stays open
    m_menu->createDirectory();
    dialog = nullptr;
    QTRY_VERIFY((dialog = m_parent->findChild<VbdNameDialog *>()) && dialog->isVisible() && dialog->name() == "New Folder");
    const auto next = dialog->findChildren<QAbstractButton *>();
    QVERIFY(std::any_of(next.cbegin(), next.cend(), [](const QAbstractButton *button) {
        return button->accessibleName() == "folder-games" && button->isVisible();
    }));
}

void VbdNamesTest::createsAFile()
{
    QSignalSpy created(m_menu, &KNewFileMenu::fileCreated);
    QSignalSpy recorded(KIO::FileUndoManager::self(), &KIO::FileUndoManager::jobRecordingFinished);
    m_menu->createFile();
    VbdNameDialog *dialog = window();
    QVERIFY(dialog);
    const QString name = dialog->name();
    QVERIFY(name.endsWith(".txt") || name.endsWith(".md"));
    QCOMPARE(dialog->m_edit->selectedText(), QFileInfo(name).completeBaseName());
    dialog->accept();
    QTRY_COMPARE(created.size(), 1);
    QCOMPARE(created.first().first().toUrl(), QUrl::fromLocalFile(m_dir->filePath(name)));
    QVERIFY(QFileInfo(m_dir->filePath(name)).isFile());
    QTRY_COMPARE(recorded.size(), 1);
    QVERIFY(!m_menu->isCreateFileRunning());
}

void VbdNamesTest::templatesOfTheUser()
{
    QSignalSpy created(m_menu, &KNewFileMenu::fileCreated);
    QAction *letter = entry("Letter");
    QVERIFY(letter);
    letter->setText("&Letter"); // what an open menu does
    letter->trigger();
    VbdNameDialog *dialog = window();
    QVERIFY(dialog);
    QCOMPARE(dialog->name(), "Letter.txt");
    dialog->accept();
    QTRY_COMPARE(created.size(), 1);
    QFile file(m_dir->filePath("Letter.txt"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), "Dear friend");
    QVERIFY(entry("Report"));
    QVERIFY(entry("Report")->property("vbdNewFile").toString().endsWith("Report.md"));
}

void VbdNamesTest::otherEntriesStayWithKio()
{
    int links = 0;
    const auto actions = m_menu->menu()->actions();
    for (QAction *action : actions) {
        if (!action->isSeparator() && !action->property("vbdNewFile").isValid()) {
            ++links;
            QVERIFY(action->actionGroup()); // KIO runs it
        }
    }
    qInfo() << "left to KIO:" << links << "of" << actions.size();
    QVERIFY(links >= 2);
}

void VbdNamesTest::cancel()
{
    QSignalSpy rejected(m_menu, &KNewFileMenu::directoryCreationRejected);
    m_menu->createDirectory();
    window()->reject();
    QCOMPARE(rejected.size(), 1);
    QVERIFY(!m_menu->isCreateDirectoryRunning());
}

void VbdNamesTest::errorLetsCreateAgain()
{
    QSignalSpy errors(m_menu, &DolphinNewFileMenu::errorMessage);
    QSignalSpy rejected(m_menu, &KNewFileMenu::directoryCreationRejected);
    m_menu->createDirectory();
    VbdNameDialog *dialog = window();
    QTRY_VERIFY(dialog->m_checked);
    QFile::setPermissions(m_dir->path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner);
    dialog->accept();
    QTRY_COMPARE(errors.size(), 1);
    QFile::setPermissions(m_dir->path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QCOMPARE(rejected.size(), 1);
    QVERIFY(!m_menu->isCreateDirectoryRunning());
}

QTEST_MAIN(VbdNamesTest)

#include "vbdnewitemtest.moc"
