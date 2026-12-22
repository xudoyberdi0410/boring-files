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
class QLabel;
class QLineEdit;
class QListView;
class VbdIconModel;
namespace VbdSettings
{
class Segments;
}

/** VBD: replaces the "Select Icon" window of KDE. One click takes an icon. */
class VbdIconDialog : public QDialog
{
    Q_OBJECT

public:
    /** Gives \a done the name of an icon of the theme or the path of a picture. Nothing is called when the user changes the mind. */
    static void choose(QWidget *parent, const QString &current, std::function<void(const QString &)> done);
    /** The same with a button that gives the usual icon back, unless \a reset is empty. */
    static void choose(QWidget *parent, const QString &current, std::function<void(const QString &)> done, std::function<void()> reset);

    ~VbdIconDialog() override;

protected:
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class VbdIconTest;

    enum Page { // the others are the contexts of KIconLoader
        Recent = -4,
        Other = -3,
        All = -2 // AllIcons in the .cpp, -1 is "nothing" for QButtonGroup
    };

    VbdIconDialog(QWidget *parent, const QString &current, std::function<void(const QString &)> done, std::function<void()> reset);

    const QStringList &paths(int page);
    void showFirst();
    void showPage(int page);
    void fill();
    void take(const QString &icon);
    void browse();

    const QString m_current;
    const std::function<void(const QString &)> m_done;
    QStringList m_recent;
    QHash<int, QStringList> m_paths; // of the pages that have been opened
    int m_page = All;
    bool m_taken = false;

    QLineEdit *m_search;
    QLabel *m_title;
    QButtonGroup *m_nav;
    VbdSettings::Segments *m_kinds;
    QListView *m_view;
    VbdIconModel *m_model;
    QWidget *m_nothing;
};

#endif
