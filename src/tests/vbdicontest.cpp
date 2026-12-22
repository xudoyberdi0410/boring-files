/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Window for choosing an icon: sections, search, current and recent icons, a picture from the disk, reset, lazy loading.
// Run: boring/dev/test.sh vbdicontest
#include "settings/vbdicondialog.h"
#include "settings/vbdsettingsrows.h"

#include <KIconLoader>
#include <KIconTheme>

#include <QAbstractItemModel>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QListView>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

class VbdIconTest : public QObject
{
    Q_OBJECT
    QStringList m_taken;
    int m_resets = 0;

    VbdIconDialog *open(QWidget *parent, const QString &current, bool reset = false)
    {
        QElapsedTimer timer;
        timer.start();
        const auto done = [this](const QString &icon) {
            m_taken << icon;
        };
        if (reset) {
            VbdIconDialog::choose(parent, current, done, [this] {
                ++m_resets;
            });
        } else {
            VbdIconDialog::choose(parent, current, done);
        }
        qInfo() << "made in" << timer.elapsed() << "ms";
        auto *dialog = parent->findChild<VbdIconDialog *>();
        const auto ready = [dialog] {
            return dialog->m_nav->checkedId() != -1 && dialog->paths(-2).size() > 1000;
        };
        if (!dialog || !QTest::qWaitForWindowActive(dialog) || !QTest::qWaitFor(ready)) {
            return nullptr;
        }
        qInfo() << "icons are here in" << timer.elapsed() << "ms";
        return dialog;
    }

    static QAbstractButton *button(VbdIconDialog *dialog, const QString &text)
    {
        const auto all = dialog->findChildren<QAbstractButton *>();
        for (QAbstractButton *button : all) {
            if (button->text() == text) {
                return button;
            }
        }
        return nullptr;
    }

    static QStringList names(const VbdIconDialog *dialog)
    {
        QStringList result;
        const auto *model = dialog->m_view->model();
        for (int i = 0; i < model->rowCount(); ++i) {
            result << model->index(i, 0).data().toString();
        }
        return result;
    }

    static QStringList names(VbdIconDialog *dialog, int page)
    {
        dialog->showPage(page);
        return names(dialog);
    }

    static void click(VbdIconDialog *dialog, int row)
    {
        QListView *view = dialog->m_view;
        const QModelIndex index = view->model()->index(row, 0);
        view->scrollTo(index);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->visualRect(index).center());
    }

private Q_SLOTS:
    void initTestCase()
    {
        // the theme under test lies in the home of the stand, the test mode looks into another one
        const QByteArray home = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation).toLocal8Bit();
        const QByteArray dirs = qEnvironmentVariableIsEmpty("XDG_DATA_DIRS") ? QByteArray("/usr/local/share:/usr/share") : qgetenv("XDG_DATA_DIRS");
        qputenv("XDG_DATA_DIRS", QByteArray(home + ':' + dirs));
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setApplicationName(QStringLiteral("boringfiles"));
        KSharedConfig::openStateConfig()->deleteGroup(QStringLiteral("IconWindow"));
    }

    void init()
    {
        m_taken.clear();
        m_resets = 0;
    }

    void currentIsShownAndClickTakes()
    {
        QWidget parent;
        parent.show();
        QElapsedTimer timer;
        timer.start();
        VbdIconDialog *dialog = open(&parent, QStringLiteral("go-home"));
        QVERIFY(dialog);
        qInfo() << "opened in" << timer.elapsed() << "ms";
        QCOMPARE(dialog->m_view->currentIndex().data().toString(), QStringLiteral("go-home"));
        QVERIFY(dialog->m_view->viewport()->rect().intersects(dialog->m_view->visualRect(dialog->m_view->currentIndex())));
        QVERIFY(!button(dialog, QStringLiteral("Recent")));
        QVERIFY(!button(dialog, QStringLiteral("Usual icon")));
        const QString other = names(dialog).at(0);
        QPointer<VbdIconDialog> guard(dialog);
        click(dialog, 0);
        QCOMPARE(m_taken, QStringList{other});
        QTRY_VERIFY(!guard);

        dialog = open(&parent, QStringLiteral("go-home"));
        QAbstractButton *recent = button(dialog, QStringLiteral("Recent"));
        QVERIFY(recent);
        recent->click();
        QCOMPARE(names(dialog), QStringList{other});
        dialog->close();
        QCOMPARE(m_taken.size(), 1);
    }

    void manyIconsDoNotStopTheWindow()
    {
        QWidget parent;
        parent.show();
        VbdIconDialog *dialog = open(&parent, {});
        QVERIFY(dialog);
        QCOMPARE(dialog->m_title->text(), QStringLiteral("All icons"));
        const int count = dialog->m_view->model()->rowCount();
        QVERIFY(count > 1000);
        qint64 longest = 0;
        for (int row = 0; row < count; row += count / 40) {
            QElapsedTimer timer;
            timer.start();
            dialog->m_view->scrollTo(dialog->m_view->model()->index(row, 0), QAbstractItemView::PositionAtTop);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            if (timer.elapsed() > 30) {
                qInfo() << "row" << row << timer.elapsed() << "ms";
            }
            longest = qMax(longest, timer.elapsed());
        }
        qInfo() << count << "icons, longest pause" << longest << "ms";
        QVERIFY(longest < 500); // usually 20, one heavy picture on a busy machine takes more
        QElapsedTimer timer;
        timer.start();
        dialog->m_search->setText(QStringLiteral("fold"));
        qInfo() << "search" << timer.elapsed() << "ms";
        QVERIFY(timer.elapsed() < 300);
        dialog->close();
    }

    void pagesShowTheRightPictures()
    {
        QWidget parent;
        parent.show();
        QElapsedTimer timer;
        timer.start();
        VbdIconDialog *dialog = open(&parent, {});
        QVERIFY(dialog);
        qInfo() << "opened again in" << timer.elapsed() << "ms";
        const auto places = names(dialog, KIconLoader::Place), types = names(dialog, KIconLoader::MimeType);
        QVERIFY(places.contains(QStringLiteral("folder")));
        QVERIFY(!places.contains(QStringLiteral("application-pdf")));
        QVERIFY(types.contains(QStringLiteral("application-pdf")));
        const auto all = names(dialog, -2);
        const QSet<QString> ours(all.cbegin(), all.cend());
        const auto kde = KIconLoader::global()->queryIconsByContext(-32, KIconLoader::Any);
        for (const QString &path : kde) {
            QVERIFY2(ours.contains(QFileInfo(path).completeBaseName()), qPrintable(path));
        }
        const auto pictures = dialog->paths(-2);
        for (const QString &path : pictures) {
            if (path.endsWith(QLatin1String("/application-pdf.png")) || path.endsWith(QLatin1String("/application-pdf.svg"))) {
                QVERIFY2(path.startsWith(KIconLoader::global()->theme()->dir()), qPrintable(path));
            }
        }
        for (const QString &path : dialog->paths(KIconLoader::MimeType)) {
            if (QFileInfo(path).completeBaseName() == QLatin1String("application-pdf")) {
                QVERIFY(dialog->paths(-2).contains(path));
            }
        }
        dialog->close();
    }

    void searchAndKinds()
    {
        QWidget parent;
        parent.show();
        VbdIconDialog *dialog = open(&parent, QStringLiteral("go-home"), true);
        QVERIFY(dialog);
        dialog->m_search->setText(QStringLiteral("folder music"));
        const QStringList found = names(dialog);
        QVERIFY(found.contains(QStringLiteral("folder-music"))); // it is not an action
        QCOMPARE(QSet<QString>(found.cbegin(), found.cend()).size(), found.size());
        dialog->m_search->setText(QStringLiteral("home"));
        QVERIFY(dialog->m_kinds->isVisible());
        dialog->m_kinds->group()->button(2)->click();
        const QStringList symbolic = names(dialog);
        QVERIFY(!symbolic.isEmpty());
        for (const QString &name : symbolic) {
            QVERIFY(name.endsWith(QLatin1String("-symbolic")));
        }
        dialog->m_kinds->group()->button(1)->click();
        QVERIFY(!names(dialog).contains(symbolic.first()));
        dialog->m_search->setText(QStringLiteral("qqqqq"));
        QVERIFY(dialog->m_nothing->isVisible());
        QTest::keyClick(dialog->m_search, Qt::Key_Escape);
        QVERIFY(dialog->isVisible());
        QVERIFY(!dialog->m_nothing->isVisible());
        QTest::keyClick(dialog->m_search, Qt::Key_Down);
        QTRY_VERIFY(dialog->m_view->hasFocus());
        QTest::keyClick(dialog->m_view, Qt::Key_Right);
        const QString next = dialog->m_view->currentIndex().data().toString();
        QVERIFY(next != QLatin1String("go-home"));
        QTest::keyClick(dialog->m_view, Qt::Key_Return);
        QCOMPARE(m_taken, QStringList{next});

        QTRY_VERIFY(!parent.findChild<VbdIconDialog *>());
        dialog = open(&parent, QStringLiteral("go-home"), true);
        button(dialog, QStringLiteral("Usual icon"))->click();
        QCOMPARE(m_resets, 1);
        QCOMPARE(m_taken.size(), 1);
    }

    void pictureFromTheDisk()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("my.picture.png"));
        QPixmap picture(40, 40);
        picture.fill(Qt::red);
        QVERIFY(picture.save(path));
        QWidget parent;
        parent.show();
        VbdIconDialog *dialog = open(&parent, {});
        button(dialog, QStringLiteral("Browse…"))->click();
        QFileDialog *files = nullptr;
        QTRY_VERIFY(files = dialog->findChild<QFileDialog *>());
        Q_EMIT files->fileSelected(path);
        QCOMPARE(m_taken, QStringList{path});
        QTRY_VERIFY(!parent.findChild<VbdIconDialog *>());

        dialog = open(&parent, path);
        QCOMPARE(dialog->m_title->text(), QStringLiteral("Recent"));
        QCOMPARE(names(dialog).first(), QStringLiteral("my.picture"));
        click(dialog, 0);
        QCOMPARE(m_taken, QStringList({path, path}));
    }
};

QTEST_MAIN(VbdIconTest)
#include "vbdicontest.moc"
