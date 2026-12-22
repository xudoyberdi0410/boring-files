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
#include <KPageWidget>
#include <KPropertiesDialog>
#include <KPropertiesDialogPlugin>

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
