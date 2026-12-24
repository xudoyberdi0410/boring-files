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
class KSqueezedTextLabel;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;
class QVBoxLayout;

/** VBD: a small window that asks for the name of a new folder or file, or for a new name of an item. */
class DOLPHIN_EXPORT VbdNameDialog : public QDialog
{
    Q_OBJECT

public:
    enum Kind {
        NewFolder,
        NewFile,
        Rename,
    };

    /** \a folder is where the item is or will be created. */
    VbdNameDialog(Kind kind, const QUrl &folder, const QString &name, const QIcon &icon, QWidget *parent);
    ~VbdNameDialog() override;

    void setTitle(const QString &title);

    /** Sets the item that is renamed. Only for Rename. */
    void setItem(const KFileItem &item);

    /** Lets the user choose a color or an icon. Only for NewFolder. */
    void addIcons();

    /** The new name, without spaces at the end. */
    QString name() const;

    /** The name of the icon that was chosen, empty for the usual one. */
    QString iconName() const;

    void accept() override;

    /** Opens a window with all icons. It gets the parent, the name of the current icon and the function to call with the new name. */
    using IconChooser = std::function<void(QWidget *, const QString &, const std::function<void(const QString &)> &)>;
    /** Replaces KIconDialog, which is used otherwise. */
    static void setIconChooser(const IconChooser &chooser);

private:
    friend class VbdNamesTest;

    enum Tone {
        Quiet,
        Warning,
        Error,
    };

    void addHeader(QVBoxLayout *layout);
    void addNameField(QVBoxLayout *layout, const QString &name, const QIcon &icon);

    /** Checks the name itself and shows what is wrong with it. */
    void check();
    /** Checks whether the folder already has an item with this name. */
    void checkTaken();
    /** Shows \a text below the field. */
    void say(const QString &text, Tone tone);
    void setIconName(const QString &name);
    /** The URL that the item will have. */
    QUrl url() const;

    const Kind m_kind;
    const QUrl m_folder;
    KFileItem m_item;
    QString m_iconName;
    KSqueezedTextLabel *m_title;
    QLabel *m_icon;
    QLineEdit *m_edit;
    QLabel *m_message;
    QWidget *m_body;
    QPushButton *m_button;
    QTimer *m_delay;
    KJob *m_statJob = nullptr;
    std::function<void()> m_showIconName; // marks the button of the current icon
    bool m_valid = false; // the name can be used, as far as we know
    bool m_checked = false; // checkTaken() is done
    bool m_acceptWhenChecked = false; // the user has pressed the button before that
};

#endif
