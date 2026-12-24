/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDRENAMEDIALOG_H
#define VBDRENAMEDIALOG_H

#include "dolphin_export.h"
#include "vbdrename.h"

#include <QDialog>

class QAbstractButton;
class QButtonGroup;
class QComboBox;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QSpinBox;
class QVBoxLayout;
class VbdRenameModel;

/** VBD: the window that renames several items at once. It shows the old and the new name of every item. */
class DOLPHIN_EXPORT VbdRenameDialog : public QDialog
{
    Q_OBJECT

public:
    VbdRenameDialog(const KFileItemList &items, QWidget *parent);
    ~VbdRenameDialog() override;

    /** The new names, after the window was accepted. */
    const VbdRenamePlan &plan() const;

    void accept() override;

private:
    friend class VbdNamesTest;

    void addHeader(QVBoxLayout *layout, const QString &title);
    void addFields(QVBoxLayout *layout);
    QWidget *createNumberFields(QWidget *parent);
    void addOptions(QVBoxLayout *layout);
    void addList(QVBoxLayout *layout);
    void addSummary(QVBoxLayout *layout);

    /** Shows the fields and options of \a way, which is a VbdRenameRule::Way. */
    void showWay(int way);
    /** Tells the plan which names are already taken. */
    void readFolders();
    /** Computes the new names from the fields and shows them. */
    void update();
    void showSummary(const VbdRenameRule &rule);
    VbdRenameRule rule() const;

    VbdRenamePlan m_plan;
    QButtonGroup *m_way;
    QLineEdit *m_name;
    QSpinBox *m_first;
    QComboBox *m_digits;
    QAbstractButton *m_number;
    QButtonGroup *m_oldName;
    QLineEdit *m_find;
    QLineEdit *m_with;
    QAbstractButton *m_exactCase;
    QLineEdit *m_text;
    QButtonGroup *m_place;
    QList<QList<QWidget *>> m_fields; // for each way, with the labels
    QList<QWidget *> m_options; // for each way that has any. The last way has none
    QWidget *m_numberFields;
    QAbstractButton *m_more;
    VbdRenameModel *m_model;
    QListView *m_list;
    QLabel *m_summary;
    QAbstractButton *m_show;
    QPushButton *m_button;
};

#endif
