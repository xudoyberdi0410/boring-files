/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Clicks through the sidebar and the table; a crash is a failure.
#include "dolphinmainwindow.h"
#include "kitemviews/kitemlistcontainer.h"
#include "panels/places/placespanel.h"
#include <KFilePlacesModel>
#include <QHelpEvent>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QToolTip>
class VbdPlacesTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void clicks()
    {
        DolphinMainWindow w;
        const QString start = qEnvironmentVariable("VBD_DIR", QDir::homePath());
        w.openDirectories({QUrl::fromLocalFile(start)}, false);
        w.resize(1200, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTest::qWait(1500);
        auto *places = w.findChild<PlacesPanel *>();
        QVERIFY(places);
        QSignalSpy activated(places, &PlacesPanel::placeActivated);
        QWidget *port = places->viewport();
        int local = 0;
        for (int row = 0; row < places->model()->rowCount(); ++row) {
            const QModelIndex index = places->model()->index(row, 0);
            const QUrl url = index.data(KFilePlacesModel::UrlRole).toUrl();
            const QRect rect = places->visualRect(index);
            if (places->isRowHidden(row) || rect.isEmpty())
                continue;
            QTest::mouseMove(port, QPoint(40, rect.top() + 3));
            QTest::mouseMove(port, QPoint(40, rect.bottom() - 12));
            QTest::mouseMove(port, QPoint(rect.right() - 14, rect.bottom() - 12));
            QTest::qWait(30);
            if (!url.isLocalFile())
                continue;
            ++local;
            qInfo() << "click" << index.data().toString() << url;
            QTest::mouseClick(port, Qt::LeftButton, {}, QPoint(60, rect.bottom() - 12));
            QTest::qWait(200);
            QCOMPARE(activated.last().first().toUrl(), url);
            if (index.data().toString() == QLatin1String("Downloads")) {
                QVERIFY(url != QUrl::fromLocalFile(QDir::homePath()));
            }
            const QPoint pos(60, places->visualRect(index).bottom() - 12);
            QHelpEvent help(QEvent::ToolTip, pos, port->mapToGlobal(pos));
            QApplication::sendEvent(port, &help);
            QVERIFY2(QToolTip::text().contains(url.toLocalFile()), qPrintable(QToolTip::text()));
            QToolTip::hideText();
        }
        QVERIFY(local > 0);
        QCOMPARE(activated.count(), local);
        auto *view = w.findChild<KItemListContainer *>();
        QVERIFY(view);
        for (int y = 5; y < view->height(); y += 16) {
            for (int x = 10; x < view->width(); x += 60)
                QTest::mouseMove(view->viewport(), QPoint(x, y));
        }
        for (int i = 0; i < 4; ++i) { // sort by clicking the header
            QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, QPoint(view->width() - 40 - i * 100, 17));
            QTest::qWait(300);
        }
    }
};
QTEST_MAIN(VbdPlacesTest)
#include "vbdplacestest.moc"
