/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDNAMEDIALOG_H
#define VBDNAMEDIALOG_H

#include "dolphin_export.h"

#include <KFileItem>

#include <QDialog>
#include <QUrl>

#include <functional>

class KJob;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

/** VBD: a small window that asks for one name: of a new folder, of a new file, or a new name of an item. */
class DOLPHIN_EXPORT VbdNameDialog : public QDialog
{
    Q_OBJECT

public:
    enum Kind {
        NewFolder,
        NewFile,
        Rename,
    };

    /** \a folder is the one the item is in or will be in. */
    VbdNameDialog(Kind kind, const QUrl &folder, const QString &name, const QIcon &icon, QWidget *parent);
    ~VbdNameDialog() override;

    void setTitle(const QString &title);

    /** For Rename: what is renamed. */
    void setItem(const KFileItem &item);

    /** For NewFolder: colors and pictures. */
    void addIcons();

    /** The new name, without spaces at the end. */
    QString name() const;

    /** Of the icon that was chosen, empty for the usual one. */
    QString iconName() const;

    void accept() override;

    /** Asks for any icon. It gets the parent, the icon of now and what to call with the new one. KIconDialog, unless replaced. */
    using IconChooser = std::function<void(QWidget *, const QString &, const std::function<void(const QString &)> &)>;
    static void setIconChooser(const IconChooser &chooser);

private:
    friend class VbdNamesTest;

    enum Tone {
        Quiet,
        Warning,
        Error,
    };

    void check();
    void checkTaken();
    void say(const QString &text, Tone tone);
    void setIconName(const QString &name);
    QUrl url() const;

    const Kind m_kind;
    const QUrl m_folder;
    KFileItem m_item;
    QString m_iconName;
    QLabel *m_title;
    QLabel *m_icon;
    QLineEdit *m_edit;
    QLabel *m_message;
    QWidget *m_body;
    QPushButton *m_button;
    QTimer *m_delay;
    KJob *m_statJob = nullptr;
    std::function<void()> m_showIconName;
    bool m_valid = false; // as far as the name itself tells
    bool m_checked = false; // the folder has been looked at too
    bool m_acceptWhenChecked = false;
};

#endif
