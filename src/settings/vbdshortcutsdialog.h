/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDSHORTCUTSDIALOG_H
#define VBDSHORTCUTSDIALOG_H

#include "vbdactionnames.h"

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
class QHBoxLayout;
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
 * VBD: replaces the window "Configure Keyboard Shortcuts" of KDE.
 *
 * After a click on a row the window waits for the new keys. A change is saved and works at once. The shortcuts are saved in
 * the same files as in KDE.
 */
class VbdShortcutsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit VbdShortcutsDialog(KXmlGuiWindow *window);
    ~VbdShortcutsDialog() override;

    /** Adds the shortcuts of the terminal panel. \a terminal is null when the panel is not open. */
    void setTerminal(KActionCollection *terminal);

    /**
     * Gives \a terminal its usual shortcuts if the current set has none for it.
     *
     * That happens when the set was created while the terminal was closed. KXmlGui would then use the shortcuts of Dolphin,
     * and Ctrl+C in the terminal would copy instead of stopping a program.
     */
    static void completeSet(KActionCollection *terminal);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class VbdShortcutsTest;
    using Keys = QList<QKeySequence>;

    /** The pages that are not in VbdActions::Page. */
    enum SpecialPage {
        Terminal = 100,
        Everywhere, // the shortcuts that work in every program
        Changed // by the user
    };

    struct Page {
        int id;
        QString title;
        QAbstractButton *button;
        VbdSettings::LineButton *more; // shows the rare actions, may be null
    };
    struct Section {
        int page;
        bool rare;
        QLabel *title;
        QWidget *box;
        QList<VbdShortcutRow *> rows;
    };
    /** New keys for one action. */
    struct Change {
        QPointer<KActionCollection> collection;
        QString name;
        bool global;
        Keys before, after;
    };
    /** A shortcut that has been taken away from another program. */
    struct Foreign {
        QStringList action; // the way KGlobalAccel identifies it
        Keys keys;
    };
    /** What undo() takes back at once. */
    struct Step {
        QList<Change> changes;
        QList<Foreign> foreign;
        QString set; // the one that was used before, empty if it has not changed
    };
    /** What happens when an action gets keys that are used elsewhere. */
    struct Conflict {
        QStringList lines; // the text for the user
        QList<Change> changes; // the other actions of this program lose the keys
        Keys foreign; // these are taken away from other programs
        bool blocked = false; // one of the actions cannot be changed
    };

    void addHeader(QVBoxLayout *layout);
    void addSidebar(QHBoxLayout *body);
    void connectRecorder();
    void fixUsualKeysOfCut();

    /** Creates all pages and rows anew. */
    void rebuild();
    void addPages(const QSet<int> &withRareShown);
    void addActions(VbdActions::Page page, const QList<VbdActions::Group> &groups, bool showRare);
    void addCaption(const QString &title);
    void addPage(int id, const QString &title, const QString &icon);
    Section &addSection(int page, const QString &title, bool rare);
    void addRow(Section &section, KActionCollection *collection, QAction *action, const QString &title, bool global = false);
    void showPage(int id);
    /** Shows the rows for the current page or for the search. */
    void filter();
    /** Shows the current keys in the rows and updates the buttons. */
    void sync();
    QList<VbdShortcutRow *> rows() const;
    /** Moves the focus to the next visible row, up if \a direction is -1. */
    void step(VbdShortcutRow *from, int direction);

    /** Waits for keys that replace those with \a index. If \a row is null the keys are searched for. */
    void record(VbdShortcutRow *row, int index);
    void searchByKeys();
    void stopRecording();
    void recorded(const QKeySequence &keys);
    /** Sets new keys from the user. Asks first if they are used elsewhere. */
    void assign(VbdShortcutRow *row, int index, const QKeySequence &keys);
    Conflict conflict(const VbdShortcutRow *row, const QKeySequence &keys) const;
    void findOwnConflicts(const VbdShortcutRow *row, const QKeySequence &keys, Conflict *result) const;
    void findGlobalConflicts(const VbdShortcutRow *row, const QKeySequence &keys, Conflict *result) const;
    static void addConflict(const Conflict &conflict, Conflict *sum);
    /** Replaces all keys of \a row, to remove some or to bring back the usual ones. */
    void setKeys(VbdShortcutRow *row, const Keys &keys);
    /** Changes the actions and saves them. With \a back they get the keys from before the change. */
    void apply(const QList<Change> &changes, bool back);
    void remember(const Step &step);
    void undo();
    void resetAll();
    void showRowMenu(VbdShortcutRow *row, const QPoint &globalPos);

    /** Asks a question inside the window, below \a row or above all rows. The button \a answer calls \a accepted. */
    VbdShortcutNotice *
    ask(const QString &text, const QString &answer, const std::function<void()> &accepted, VbdShortcutRow *row = nullptr, bool danger = false);
    /** Shows \a text in the same way, with nothing to choose. */
    void tell(const QString &text);
    void closeNotice();

    void fillMenu(QMenu *menu);
    static QString currentSet();
    static QStringList sets();
    QList<KActionCollection *> collections() const;
    void switchSet(const QString &name);
    void copyButtonLooks(const QString &from, const QString &to);
    void askForNewSet();
    void addSet(const QString &name);
    static bool writeSet(const QString &name, const QList<KActionCollection *> &collections);
    void removeSet(const QString &name);
    void exportTo(const QString &path);
    void importFrom(const QString &path);
    /** All shortcuts as HTML, for printing. */
    QString document() const;
    void print();

    KXmlGuiWindow *m_window;
    QPointer<KActionCollection> m_terminal;
    QTimer m_rebuildTimer; // calls rebuild() once after many changes
    QList<Page> m_pages;
    QList<Section> m_sections;
    QList<Step> m_undo;
    int m_page = 0;

    KKeySequenceRecorder *m_recorder;
    QPointer<VbdShortcutRow> m_row; // the one that waits for keys, null if the search does
    int m_index = 0; // of the keys that are replaced
    QKeySequence m_searchKeys; // empty if the search is for words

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
