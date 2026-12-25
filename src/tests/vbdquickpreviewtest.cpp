/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Quick preview: Space opens it for the selected files only, the arrow keys go through the files, old answers are dropped.
// Run: boring/dev/test.sh vbdquickpreviewtest
#include "vbdquickpreview.h"
#include "dolphinmainwindow.h"
#include "dolphinviewcontainer.h"
#include "kitemviews/kfileitemmodel.h"
#include "kitemviews/kitemlistcontainer.h"
#include "kitemviews/kitemlistcontroller.h"
#include "kitemviews/kitemlistselectionmanager.h"
#include "panels/information/pixmapviewer.h"
#include "views/dolphinview.h"

#include <KActionCollection>
#include <KParts/ReadOnlyPart>
#include <KSqueezedTextLabel>

#include <QApplication>
#include <QImage>
#include <QLineEdit>
#include <QPainter>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QStackedLayout>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

class VbdQuickPreviewTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    std::unique_ptr<DolphinMainWindow> m_window;

    DolphinView *view() const
    {
        return m_window->activeViewContainer()->view();
    }

    VbdQuickPreview *preview() const
    {
        return m_window->findChild<VbdQuickPreview *>();
    }

    bool isOpen() const
    {
        return preview() && preview()->isVisible();
    }

    void select(const QStringList &names)
    {
        const auto *controller = static_cast<KItemListContainer *>(view()->focusProxy())->controller();
        const auto *model = static_cast<KFileItemModel *>(controller->model());
        KItemSet indexes;
        for (const QString &name : names) {
            indexes << model->index(QUrl::fromLocalFile(m_dir.filePath(name)));
        }
        controller->selectionManager()->setCurrentItem(indexes.first());
        controller->selectionManager()->setSelectedItems(indexes);
        QCOMPARE(view()->selectedItemsCount(), names.size());
    }

    /** Presses \a key in the list of files, as the user does. */
    void press(Qt::Key key)
    {
        m_window->QWidget::activateWindow(); // the main window has a function with the same name
        view()->setFocus();
        QTRY_VERIFY(view()->focusProxy()->hasFocus());
        QTest::keyClick(m_window->windowHandle(), key);
    }

    void write(const QString &name, const QByteArray &data)
    {
        QFile file(m_dir.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), data.size());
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
        write(QStringLiteral("a.txt"), "first\n");
        write(QStringLiteral("b.txt"),
              QByteArray::fromHex("cff0e8e2e5f22c20fdf2ee20f1f2e0f0fbe920f4e0e9eb20f120f2e5eaf1f2eeec2e0a").repeated(10)); // Windows-1251
        write(QStringLiteral("c.txt"), QByteArray("line\n").repeated(100000));
        write(QStringLiteral("d.txt"), QByteArray("\0\1\2\3", 4)); // only its name says that it is a text
        write(QStringLiteral("e.txt"), {});
        QImage image(300, 200, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(m_dir.filePath(QStringLiteral("f.png"))));
        QPdfWriter pdf(m_dir.filePath(QStringLiteral("g.pdf")));
        QPainter painter(&pdf);
        painter.drawText(500, 500, QStringLiteral("One"));
        QVERIFY(pdf.newPage());
        painter.drawText(500, 500, QStringLiteral("Two"));
    }

    void init()
    {
        m_window = std::make_unique<DolphinMainWindow>();
        m_window->openDirectories({QUrl::fromLocalFile(m_dir.path())}, false);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        QTRY_COMPARE(view()->itemsCount(), 7);
    }

    void cleanup()
    {
        m_window.reset();
    }

    void spaceWithoutSelection()
    {
        view()->clearSelection();
        press(Qt::Key_Space);
        QTRY_VERIFY(m_window->activeViewContainer()->isSelectionModeEnabled());
        QVERIFY(!isOpen());
        press(Qt::Key_Space);
        QTRY_VERIFY(!m_window->activeViewContainer()->isSelectionModeEnabled());
    }

    void spaceOpensAndCloses()
    {
        select({QStringLiteral("a.txt")});
        press(Qt::Key_Space);
        QTRY_VERIFY(isOpen());
        QVERIFY(!m_window->activeViewContainer()->isSelectionModeEnabled());
        QTRY_COMPARE(preview()->m_text->toPlainText(), QStringLiteral("first\n"));
        QCOMPARE(preview()->m_pages->currentIndex(), int(VbdQuickPreview::TextPage));
        QVERIFY(!preview()->m_textNote->isVisible());
        QVERIFY(preview()->width() > 800);

        QTest::keyClick(preview()->m_text, Qt::Key_Space); // also when the text has the focus
        QVERIFY(!isOpen());
        press(Qt::Key_Space);
        QTRY_VERIFY(isOpen());
        QTest::keyClick(preview(), Qt::Key_Escape);
        QVERIFY(!isOpen());
    }

    void heldSpaceDoesNotClose()
    {
        select({QStringLiteral("a.txt")});
        press(Qt::Key_Space);
        QTRY_VERIFY(isOpen());
        QKeyEvent repeated(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "), true);
        QApplication::sendEvent(preview(), &repeated);
        QVERIFY(isOpen());
    }

    void arrowsMoveInTheList()
    {
        select({QStringLiteral("a.txt")});
        press(Qt::Key_Space);
        QTRY_VERIFY(isOpen());
        QTest::keyClick(preview(), Qt::Key_Right);
        QCOMPARE(view()->selectedItems().size(), 1);
        QCOMPARE(view()->selectedItems().first().name(), QStringLiteral("b.txt"));
        QCOMPARE(preview()->m_name->fullText(), QStringLiteral("b.txt"));
        QTRY_VERIFY(preview()->m_text->toPlainText().startsWith(QStringLiteral("Привет")));
        QTest::keyClick(preview(), Qt::Key_Left);
        QCOMPARE(preview()->item().name(), QStringLiteral("a.txt"));

        // quickly through all of them: only the last one is loaded
        for (int i = 0; i < 5; ++i) {
            QTest::keyClick(preview(), Qt::Key_Right);
        }
        QCOMPARE(preview()->item().name(), QStringLiteral("f.png"));
        QTRY_COMPARE(preview()->m_pages->currentIndex(), int(VbdQuickPreview::PicturePage));
        QTRY_VERIFY(preview()->m_details->fullText().contains(QStringLiteral("300 × 200")));
        QTRY_VERIFY(!preview()->m_picture->pixmap().isNull()); // the icon if KIO has no thumbnail, which happens in the invisible KWin
        QTest::qWait(400);
        QCOMPARE(preview()->m_pages->currentIndex(), int(VbdQuickPreview::PicturePage)); // no text came late
    }

    void severalItems()
    {
        select({QStringLiteral("a.txt"), QStringLiteral("c.txt")});
        press(Qt::Key_Space);
        QTRY_VERIFY(isOpen());
        QVERIFY(preview()->m_details->fullText().startsWith(QStringLiteral("1 of 2")));
        QTest::keyClick(preview(), Qt::Key_Right);
        QCOMPARE(preview()->item().name(), QStringLiteral("c.txt"));
        QTRY_VERIFY(preview()->m_textNote->isVisible()); // it is too long to be shown whole
        QTest::keyClick(preview(), Qt::Key_Right); // the last one
        QCOMPARE(preview()->item().name(), QStringLiteral("c.txt"));
        QCOMPARE(view()->selectedItemsCount(), 2);
    }

    void nothingToRead()
    {
        for (const auto &name : {QStringLiteral("d.txt"), QStringLiteral("e.txt")}) {
            select({name});
            press(Qt::Key_Space);
            QTRY_VERIFY(isOpen());
            QTRY_VERIFY(!preview()->m_picture->pixmap().isNull());
            QCOMPARE(preview()->m_pages->currentIndex(), int(VbdQuickPreview::PicturePage));
            preview()->hide();
        }
    }

    void sameDocumentAgain()
    {
        // Okular remembers how a document was shown, and has crashed when it was opened for the second time
        for (int i = 0; i < 3; ++i) {
            select({QStringLiteral("g.pdf")});
            press(Qt::Key_Space);
            QTRY_VERIFY(isOpen());
            QTRY_VERIFY(!preview()->m_loadTimer->isActive());
            if (!preview()->m_document) {
                QSKIP("Okular is not installed");
            }
            QTRY_COMPARE(preview()->m_pages->currentIndex(), int(VbdQuickPreview::DocumentPage));
            QTest::qWait(300);
            QTest::keyClick(preview(), Qt::Key_Left); // to another file and back
            QCOMPARE(preview()->item().name(), QStringLiteral("f.png"));
            QTest::qWait(200);
            QTest::keyClick(preview(), Qt::Key_Right);
            QCOMPARE(preview()->item().name(), QStringLiteral("g.pdf"));
            QTRY_COMPARE(preview()->m_pages->currentIndex(), int(VbdQuickPreview::DocumentPage));
            preview()->hide();
        }
    }

    void enterGoesToThePage()
    {
        select({QStringLiteral("g.pdf")});
        press(Qt::Key_Space);
        QTRY_VERIFY(isOpen());
        QTRY_VERIFY(!preview()->m_loadTimer->isActive());
        if (!preview()->m_document) {
            QSKIP("Okular is not installed");
        }
        QLineEdit *field = nullptr;
        const auto fields = preview()->m_documentPage->findChildren<QLineEdit *>();
        for (QLineEdit *one : fields) {
            field = one->isVisible() ? one : field;
        }
        QVERIFY(field);
        disconnect(preview(), &VbdQuickPreview::openRequested, nullptr, nullptr); // without starting Okular
        QSignalSpy opened(preview(), &VbdQuickPreview::openRequested);
        field->setFocus();
        field->selectAll();
        QTest::keyClick(field, Qt::Key_2);
        QTest::keyClick(field, Qt::Key_Return);
        QVERIFY(isOpen());
        QCOMPARE(opened.count(), 0);
        QTRY_COMPARE(field->text(), QStringLiteral("2"));
    }

    void enterOpens()
    {
        select({QStringLiteral("a.txt")});
        press(Qt::Key_Space);
        QTRY_VERIFY(isOpen());
        disconnect(preview(), &VbdQuickPreview::openRequested, nullptr, nullptr); // without starting an editor
        QSignalSpy opened(preview(), &VbdQuickPreview::openRequested);
        QTest::keyClick(preview(), Qt::Key_Return);
        QCOMPARE(opened.count(), 1);
        QCOMPARE(opened.first().first().value<KFileItem>().name(), QStringLiteral("a.txt"));
        QVERIFY(!isOpen());
    }

    void closesWithoutSelection()
    {
        select({QStringLiteral("a.txt")});
        press(Qt::Key_Space);
        QTRY_VERIFY(isOpen());
        view()->clearSelection();
        QTRY_VERIFY(!isOpen());
    }
};

QTEST_MAIN(VbdQuickPreviewTest)
#include "vbdquickpreviewtest.moc"
