/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDNEWFILEMENU_H
#define VBDNEWFILEMENU_H

#include "dolphin_export.h"

#include <KNewFileMenu>

#include <QHash>
#include <QPointer>

/**
 * VBD: the menu "Create New" of KIO, but with our window for the name of the new folder or file.
 *
 * setParentWidget(), createDirectory() and createFile() are not virtual in KNewFileMenu. They only work as described when they
 * are called through this class.
 */
class DOLPHIN_EXPORT VbdNewFileMenu : public KNewFileMenu
{
    Q_OBJECT

public:
    explicit VbdNewFileMenu(QObject *parent);

    void setParentWidget(QWidget *widget);

    /** Sets another title for the window that asks for the name of a new folder. */
    void setWindowTitle(const QString &title);

    void createDirectory();
    void createFile();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class VbdNamesTest;

    /** Makes \a action open our window instead of the one from KIO. */
    void adopt(QAction *action);
    /** Asks for a name and creates the folder or the file. \a templatePath is the file to copy. */
    void ask(bool folder, const QString &name, const QIcon &icon, const QString &templatePath);
    void makeFolder(const QUrl &folder, const QString &name, const QString &iconName);
    void makeFile(const QUrl &folder, const QString &name, const QString &templatePath);
    /** Tells KNewFileMenu about the result, so that it sends its signals. */
    void start(KJob *job);

    QPointer<QWidget> m_window;
    QString m_title;
    QHash<QString, QString> m_templates; // the text of the entry and the file to copy
};

#endif
