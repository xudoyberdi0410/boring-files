/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDSHORTCUTSDIALOG_H
#define VBDSHORTCUTSDIALOG_H

#include <QDialog>
#include <QKeySequence>
#include <QPointer>
#include <QTimer>

#include <functional>

class KActionCollection;
class KKeySequenceRecorder;
class KXmlGuiWindow;
class QAbstractButton;
class QButtonGroup;
class QLabel;
class QLineEdit;
class QMenu;
class QScrollArea;
class QVBoxLayout;
class VbdShortcutNotice;
class VbdShortcutRow;
namespace VbdSettings
{
class LineButton;
}

/**
 * VBD: replaces the "Configure Keyboard Shortcuts" window of KDE. A click on a row waits for the keys,
 * a change is saved and works at once. The files are the same as those of KDE.
 */
class VbdShortcutsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit VbdShortcutsDialog(KXmlGuiWindow *window);
    ~VbdShortcutsDialog() override;

    /** The shortcuts of the terminal inside the window, nullptr while there is none. */
    void setTerminal(KActionCollection *terminal);

    /**
     * A set that was made without the terminal has nothing for it, and KXmlGui would give it the shortcuts of
     * Dolphin: Ctrl+C would copy instead of stopping a program. Gives it its usual ones.
     */
    static void completeSet(KActionCollection *terminal);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class VbdShortcutsTest;
    using Keys = QList<QKeySequence>;

    enum SpecialPage { // after those of VbdActions::Page
        Terminal = 100,
        Everywhere,
        Changed
    };

    struct Page {
        int id;
        QString title;
        QAbstractButton *button;
        VbdSettings::LineButton *more;
    };
    struct Section {
        int page;
        bool rare;
        QLabel *title;
        QWidget *box;
        QList<VbdShortcutRow *> rows;
    };
    struct Change {
        QPointer<KActionCollection> collection;
        QString name;
        bool global;
        Keys before, after;
    };
    /** A shortcut that has been taken away from another program. */
    struct Foreign {
        QStringList action;
        Keys keys;
    };
    struct Step {
        QList<Change> changes;
        QList<Foreign> foreign;
        QString set; // the one to go back to, empty if it stays
    };
    struct Conflict {
        QStringList lines;
        QList<Change> changes;
        Keys foreign;
        bool blocked = false;
    };

    void rebuild();
    void addPage(int id, const QString &title, const QString &icon);
    Section &addSection(int page, const QString &title, bool rare);
    void addRow(Section &section, KActionCollection *collection, QAction *action, const QString &title, bool global = false);
    void showPage(int id);
    void filter();
    void sync();
    QList<VbdShortcutRow *> rows() const;
    void step(VbdShortcutRow *from, int direction);

    void record(VbdShortcutRow *row, int index);
    void searchByKeys();
    void stopRecording();
    void recorded(const QKeySequence &keys);
    void assign(VbdShortcutRow *row, int index, const QKeySequence &keys);
    Conflict conflict(const VbdShortcutRow *row, const QKeySequence &keys) const;
    void setKeys(VbdShortcutRow *row, const Keys &keys);
    void apply(const QList<Change> &changes, bool back);
    void remember(const Step &step);
    void undo();
    void resetAll();
    void showRowMenu(VbdShortcutRow *row, const QPoint &globalPos);

    /** A question in the window itself: above the list or below \a row. */
    VbdShortcutNotice *
    ask(const QString &text, const QString &answer, const std::function<void()> &accepted, VbdShortcutRow *row = nullptr, bool danger = false);
    void closeNotice();

    void fillMenu(QMenu *menu);
    static QString currentSet();
    static QStringList sets();
    QList<KActionCollection *> collections() const;
    void switchSet(const QString &name);
    void addSet(const QString &name);
    static bool writeSet(const QString &name, const QList<KActionCollection *> &collections);
    void removeSet(const QString &name);
    void exportTo(const QString &path);
    void importFrom(const QString &path);
    QString document() const;
    void print();

    KXmlGuiWindow *m_window;
    QPointer<KActionCollection> m_terminal;
    QTimer m_rebuildTimer;
    QList<Page> m_pages;
    QList<Section> m_sections;
    QList<Step> m_undo;
    int m_page = 0;

    KKeySequenceRecorder *m_recorder;
    QPointer<VbdShortcutRow> m_row; // that waits for the keys, nullptr: the search does
    int m_index = 0;
    QKeySequence m_searchKeys;

    QLineEdit *m_search;
    QAction *m_byKeys;
    QLabel *m_title, *m_hint, *m_nothing;
    QScrollArea *m_area;
    QWidget *m_content = nullptr;
    QWidget *m_nav;
    QVBoxLayout *m_navLayout;
    QButtonGroup *m_navGroup;
    VbdShortcutNotice *m_notice = nullptr;
    QAbstractButton *m_setButton, *m_undoButton, *m_resetButton, *m_menuButton;
};

#endif
