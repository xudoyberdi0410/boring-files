/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDTOOLBARDIALOG_H
#define VBDTOOLBARDIALOG_H

#include <QDialog>
#include <QDomDocument>
#include <QHash>
#include <QIcon>
#include <QListWidget>

#include <functional>

class KXmlGuiWindow;
class QAbstractButton;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QMenu;
class QScrollArea;
class QVBoxLayout;
namespace VbdSettings
{
class LineButton;
}

/**
 * VBD: the buttons of the toolbar as a list. They can be moved with the pointer or with the keyboard.
 *
 * The row under the pointer has two small buttons at its end, which are only painted. They are called parts.
 */
class VbdToolBarList : public QListWidget
{
    Q_OBJECT

public:
    enum Part {
        None,
        Remove, // takes the button off the toolbar
        More // opens the menu
    };
    static constexpr int RowHeight = 32;
    /** For dragging. The data is the name of an action, "Separator" or "Spacer". */
    static constexpr const char *MimeType = "application/x-vbd-toolbar-button";

    explicit VbdToolBarList(QWidget *parent);

    static QRect partRect(const QRect &row, Part part, Qt::LayoutDirection direction);
    /** Whether the row shows its small buttons. */
    bool hasParts(const QModelIndex &index) const;
    Part hoverPart() const
    {
        return m_hoverPart;
    }
    int hoverRow() const
    {
        return m_hoverRow;
    }
    /** Whether to show the focus. It is only shown to those who use the keyboard. */
    bool ring() const
    {
        return m_ring && hasFocus();
    }

Q_SIGNALS:
    void moved();
    void dropped(const QString &name, int row);
    void removeRequested(int row);
    void menuRequested(int row, const QPoint &globalPos);

protected:
    bool viewportEvent(QEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void startDrag(Qt::DropActions actions) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

public:
    /** Moves the row \a from to the place before the row \a to. */
    void moveRow(int from, int to);

private:
    Part partAt(const QPoint &pos) const;
    /** Highlights what is at \a pos. */
    void hover(const QPoint &pos);

    int m_hoverRow = -1;
    Part m_hoverPart = None;
    Part m_pressed = None;
    int m_dropRow = -1; // a dragged button would be inserted before this row
    bool m_ring = false;
};

/**
 * VBD: replaces the window "Configure Toolbars" of KDE.
 *
 * The buttons of the toolbar are on the left, and everything that can be added is on the right. A change is saved and shown
 * at once. The file is the same as in KDE.
 */
class VbdToolBarDialog : public QDialog
{
    Q_OBJECT

public:
    /** How an action looks when the user has not changed it. */
    struct Look {
        QIcon icon;
        QString text;
    };

    VbdToolBarDialog(KXmlGuiWindow *window, const QHash<QString, Look> &looks);
    ~VbdToolBarDialog() override;

    /** The looks of all actions. To be called before KDE applies the changes of the user. */
    static QHash<QString, Look> looks(const KXmlGuiWindow *window);

Q_SIGNALS:
    /** The file has been saved, and the main window has to load its toolbar again. */
    void layoutChanged();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class VbdToolBarTest;

    /** A group of buttons that can be added, in two columns. */
    struct Section {
        QLabel *title;
        QWidget *box;
        QGridLayout *grid;
        QList<QAbstractButton *> buttons;
    };
    /** The whole file before and after one change. undo() takes back only the difference. */
    struct Step {
        QDomDocument before, after;
    };

    QAction *action(const QString &name) const;
    QString title(const QString &name) const;
    /** The file of the user, or standard() if there is none. */
    QDomDocument read() const;
    /** The file that comes with the program. */
    QDomDocument standard() const;
    /** The element of the toolbar. */
    static QDomElement bar(const QDomDocument &document);
    static QStringList buttons(const QDomDocument &document);
    static QStringList signature(QDomDocument document);

    void addHeader(QVBoxLayout *layout);
    void addBar(QHBoxLayout *body);
    void addCatalog(QHBoxLayout *body);
    void addSections(QVBoxLayout *common, QVBoxLayout *rare);
    void addSection(const QString &title, const QStringList &names, QVBoxLayout *layout);

    void search(const QString &text);
    QAbstractButton *firstVisibleButton() const;
    /** Fills the list from the file. */
    void load();
    /** Marks the buttons that are on the toolbar, and enables "Undo" and "Reset". */
    void sync();
    /** Saves the buttons in the order of the list. */
    void store();
    /** Saves \a document as a new step for undo(). With \a rebuild the main window loads its toolbar again. */
    void write(const QDomDocument &document, bool rebuild);
    void applyLooks(QDomDocument before, QDomDocument after);
    /** Changes one of the attributes in "ActionProperties". An empty \a value brings back the usual look. */
    void setProperty(const QString &name, const QString &key, const QString &value);

    /** Without \a row the button is added after the selected one, or at the end. */
    void add(const QString &name, int row = -1);
    /** Adds the button, or takes it off if it is already there. */
    void toggle(const QString &name);
    void remove(int row);
    void rename(QListWidgetItem *item);
    void chooseIcon(const QString &name);
    void showMenu(int row, const QPoint &globalPos);
    void addLookActions(QMenu *menu, QListWidgetItem *item);
    void resetLook(const QString &name);
    void undo();
    void reset();

    KXmlGuiWindow *m_window;
    const QHash<QString, Look> m_looks;
    QHash<QString, QString> m_titles; // our names of the actions, empty when the text of the action is good enough
    QList<QDomElement> m_elements; // the elements of all rows, see ElementRole
    QList<Step> m_undo;
    bool m_loading = false; // the changes in the list do not come from the user

    VbdToolBarList *m_list;
    QLineEdit *m_search;
    QScrollArea *m_area;
    QList<Section> m_sections;
    QWidget *m_rare; // the sections behind the button "More buttons"
    VbdSettings::LineButton *m_more;
    QWidget *m_moreLine; // contains m_more
    QWidget *m_nothing;
    QWidget *m_hint;
    QAbstractButton *m_undoButton, *m_resetButton;
};

#endif
