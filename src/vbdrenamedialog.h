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
class VbdRenameModel;

/** VBD: new names for several items, with the list of all the old and new names. */
class DOLPHIN_EXPORT VbdRenameDialog : public QDialog
{
    Q_OBJECT

public:
    VbdRenameDialog(const KFileItemList &items, QWidget *parent);
    ~VbdRenameDialog() override;

    const VbdRenamePlan &plan() const;

    void accept() override;

private:
    friend class VbdNamesTest;

    void createFields(QWidget *parent);
    void showWay(int way);
    void readFolders();
    void update();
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
    QList<QList<QWidget *>> m_pages; // the fields of each way
    QList<QWidget *> m_extras; // the options of each way, or nothing
    QWidget *m_numberFields;
    QAbstractButton *m_more;
    VbdRenameModel *m_model;
    QListView *m_list;
    QLabel *m_summary;
    QAbstractButton *m_show;
    QPushButton *m_button;
};

#endif
