/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDICONDIALOG_H
#define VBDICONDIALOG_H

#include <QDialog>
#include <QHash>
#include <QStringList>

#include <functional>

class QButtonGroup;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListView;
class QVBoxLayout;
class VbdIconModel;
namespace VbdSettings
{
class Segments;
}

/** VBD: replaces the window "Select Icon" of KDE. A single click on an icon chooses it and closes the window. */
class VbdIconDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * Opens the window. \a done gets the name of an icon of the theme or the path of a picture. It is not called when the
     * user closes the window without a choice.
     */
    static void choose(QWidget *parent, const QString &current, std::function<void(const QString &)> done);
    /** The same with the button "Usual icon", which calls \a reset. There is no button if \a reset is empty. */
    static void choose(QWidget *parent, const QString &current, std::function<void(const QString &)> done, std::function<void()> reset);

    ~VbdIconDialog() override;

protected:
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class VbdIconTest;

    /** The other pages have the numbers of the contexts of KIconLoader. -1 is not free, for QButtonGroup it means "none". */
    enum Page {
        Recent = -4,
        Other = -3,
        All = -2
    };

    VbdIconDialog(QWidget *parent, const QString &current, std::function<void(const QString &)> done, std::function<void()> reset);

    void addHeader(QVBoxLayout *layout);
    void addSidebar(QHBoxLayout *body, const std::function<void()> &reset);
    void addIcons(QHBoxLayout *body);
    /** Reads the icons of the themes if that has not been done yet, and shows the first page. */
    void readIcons();

    /** The paths of the icons on \a page. */
    const QStringList &paths(int page);
    /** Shows the page with the current icon. */
    void showFirst();
    void showPage(int page);
    /** Shows the icons for the current page or for the words in the search field. */
    void fill();
    void fitCells();
    /** Gives \a icon to the caller and closes the window. */
    void take(const QString &icon);
    /** Lets the user choose a picture from the disk. */
    void browse();

    const QString m_current;
    const std::function<void(const QString &)> m_done;
    QStringList m_recent;
    QHash<int, QStringList> m_paths; // only of the pages that have been opened, see paths()
    int m_page = All;
    bool m_taken = false; // the choice has been made

    QLineEdit *m_search;
    QLabel *m_title;
    QButtonGroup *m_nav;
    VbdSettings::Segments *m_kinds;
    QListView *m_view;
    VbdIconModel *m_model;
    QWidget *m_nothing;
};

#endif
