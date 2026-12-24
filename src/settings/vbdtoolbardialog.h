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
class QLabel;
class QLineEdit;
class QScrollArea;
class QVBoxLayout;
namespace VbdSettings
{
class LineButton;
}

/** VBD: the buttons of the toolbar from top to bottom. They are moved with the pointer or the keyboard. */
class VbdToolBarList : public QListWidget
{
    Q_OBJECT

public:
    enum Part {
        None,
        Remove,
        More
    };
    static constexpr int RowHeight = 32;
    /** What is dragged: the name of an action, "Separator" or "Spacer". */
    static constexpr const char *MimeType = "application/x-vbd-toolbar-button";

    explicit VbdToolBarList(QWidget *parent);

    static QRect partRect(const QRect &row, Part part, Qt::LayoutDirection direction);
    bool hasParts(const QModelIndex &index) const;
    Part hoverPart() const
    {
        return m_hoverPart;
    }
    int hoverRow() const
    {
        return m_hoverRow;
    }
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
    /** Puts a row before the visible row \a to. */
    void moveRow(int from, int to);

private:
    Part partAt(const QPoint &pos) const;
    void hover(const QPoint &pos);

    int m_hoverRow = -1;
    Part m_hoverPart = None, m_pressed = None;
    int m_dropRow = -1;
    bool m_ring = false;
};

/**
 * VBD: replaces the "Configure Toolbars" window of KDE. The toolbar is on the left, everything that can be
 * put on it is on the right. A change is saved and shown at once.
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

    static QHash<QString, Look> looks(const KXmlGuiWindow *window);

Q_SIGNALS:
    /** The file has been written, the window has to read it again. */
    void layoutChanged();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class VbdToolBarTest;

    struct Section {
        QLabel *title;
        QWidget *box;
        QGridLayout *grid;
        QList<QAbstractButton *> buttons;
    };
    /** The file before and after a change. Undo takes back only the difference, see undo(). */
    struct Step {
        QDomDocument before, after;
    };

    QAction *action(const QString &name) const;
    QString title(const QString &name) const;
    QDomDocument read() const;
    QDomDocument standard() const;
    static QDomElement bar(const QDomDocument &document);
    static QStringList buttons(const QDomDocument &document);
    static QStringList signature(QDomDocument document);

    void addSections();
    void section(const QString &title, const QStringList &names, QVBoxLayout *layout);
    void search(const QString &text);
    void load(const QString &select = {});
    void sync();
    void store();
    void write(const QDomDocument &document, bool rebuild);
    void applyLooks(QDomDocument before, QDomDocument after);
    void setProperty(const QString &name, const QString &key, const QString &value);

    void add(const QString &name, int row = -1);
    void remove(int row);
    void rename(QListWidgetItem *item);
    void chooseIcon(const QString &name);
    void showMenu(int row, const QPoint &globalPos);
    void undo();
    void reset();

    KXmlGuiWindow *m_window;
    const QHash<QString, Look> m_looks;
    QHash<QString, QString> m_titles;
    QList<QDomElement> m_elements; // of the rows, the ones that are not shown too
    QList<Step> m_undo;
    bool m_loading = false;

    VbdToolBarList *m_list;
    QLineEdit *m_search;
    QScrollArea *m_area;
    QList<Section> m_sections;
    int m_rareSections = 0; // the first of them
    QWidget *m_rare;
    VbdSettings::LineButton *m_more;
    QWidget *m_nothing, *m_hint, *m_moreLine;
    QAbstractButton *m_undoButton, *m_resetButton;
};

#endif
