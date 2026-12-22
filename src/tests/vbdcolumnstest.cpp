/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// The columns of the table must not move while the number of files in folders and the types are still being read.
#include "dolphinmainwindow.h"
#include "kitemviews/kfileitemlistview.h"
#include "kitemviews/kfileitemmodel.h"
#include "kitemviews/kitemlistcontainer.h"
#include "kitemviews/kitemlistcontroller.h"
#include "kitemviews/kitemlistheader.h"
#include "views/zoomlevelinfo.h"
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTest>
class VbdColumnsTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    static void fill(const QString &path, int files)
    {
        QVERIFY(QDir().mkpath(path));
        for (int i = 0; i < files; ++i) {
            QFile file(path + QStringLiteral("/%1.txt").arg(i));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
    }
private Q_SLOTS:
    void initTestCase()
    {
        QCoreApplication::setApplicationName(QStringLiteral("boringfiles")); // the table view of the profile
        const QString root = m_dir.path();
        fill(root + QStringLiteral("/a/one"), 1);
        fill(root + QStringLiteral("/a/many"), 390);
        fill(root + QStringLiteral("/a/huge"), 6198);
        fill(root + QStringLiteral("/b/empty"), 0);
        fill(root + QStringLiteral("/b/some"), 17);
        fill(root + QStringLiteral("/long"), 300);
        QFile json(root + QStringLiteral("/b/Configuration.json"));
        QVERIFY(json.open(QIODevice::WriteOnly));
        json.write("{}");
        QVERIFY(QFile::link(root + QStringLiteral("/a/huge"), root + QStringLiteral("/b/link")));
    }
    void columnsStayStill_data()
    {
        QTest::addColumn<int>("width");
        QTest::newRow("wide") << 1200;
        QTest::newRow("half") << 760;
        QTest::newRow("narrow") << 600;
        QTest::newRow("small") << 480;
    }
    void columnsStayStill()
    {
        QFETCH(int, width);
        DolphinMainWindow w;
        w.openDirectories({QUrl::fromLocalFile(m_dir.path())}, false);
        w.resize(width, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTest::qWait(1500);
        QStringList dirs{m_dir.path() + QStringLiteral("/a"),
                         m_dir.path() + QStringLiteral("/b"),
                         m_dir.path() + QStringLiteral("/long"),
                         m_dir.path() + QStringLiteral("/a")};
        dirs += qEnvironmentVariable("VBD_DIRS").split(QLatin1Char(':'), Qt::SkipEmptyParts);
        QList<qreal> reference;
        int jumps = 0;
        QVERIFY(w.findChild<KItemListContainer *>()->controller()->view()->visibleRoles().count() > 1);
        for (const QString &dir : std::as_const(dirs)) {
            w.changeUrl(QUrl::fromLocalFile(dir));
            QList<qreal> last;
            QElapsedTimer clock;
            clock.start();
            while (clock.elapsed() < 2500) {
                QTest::qWait(4);
                auto *view = w.findChild<KItemListContainer *>()->controller()->view();
                auto *model = static_cast<KFileItemModel *>(view->model());
                if (model->directory() != QUrl::fromLocalFile(dir) || model->count() == 0)
                    continue;
                QList<qreal> now;
                for (const QByteArray &role : view->visibleRoles())
                    now << view->header()->columnWidth(role);
                if (now != last) {
                    qInfo() << dir << clock.elapsed() << "ms" << view->visibleRoles() << now;
                    if (!last.isEmpty())
                        ++jumps;
                    last = now;
                }
            }
            auto *view = w.findChild<KItemListContainer *>()->controller()->view();
            const QFontMetricsF metrics(view->styleOption().font);
            QVERIFY(metrics.horizontalAdvance(QStringLiteral("88,888 items")) + 6 * view->styleOption().padding <= view->header()->columnWidth("size"));
            if (reference.isEmpty())
                reference = last;
            if (last != reference) {
                qInfo() << "differs from the first folder" << dir << last << reference;
                ++jumps;
            }
        }
        QCOMPARE(jumps, 0);
        // no window scrolls sideways: columns without room go away
        auto *view = w.findChild<KItemListContainer *>()->controller()->view();
        QVERIFY(view->maximumItemOffset() <= view->size().width());
    }
    void rowIconIsAZoomStep()
    {
        // or else 24px icons turn into 22px after a change of the view and the rows shrink
        QCOMPARE(ZoomLevelInfo::iconSizeForZoomLevel(ZoomLevelInfo::zoomLevelForIconSize(QSize(24, 24))), 24);
    }
};
QTEST_MAIN(VbdColumnsTest)
#include "vbdcolumnstest.moc"
