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
 * VBD: the menu of KIO, but the name of a new folder or file is asked for in our window.
 * The slots below hide those of KNewFileMenu, so they have to be called through this class.
 */
class DOLPHIN_EXPORT VbdNewFileMenu : public KNewFileMenu
{
    Q_OBJECT

public:
    explicit VbdNewFileMenu(QObject *parent);

    void setParentWidget(QWidget *widget);

    /** What the window for a new folder is called. */
    void setWindowTitle(const QString &title);

    void createDirectory();
    void createFile();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class VbdNamesTest;

    void adopt(QAction *action);
    void ask(bool folder, const QString &name, const QIcon &icon, const QString &templatePath);
    void makeFolder(const QUrl &folder, const QString &name, const QString &iconName);
    void makeFile(const QUrl &folder, const QString &name, const QString &templatePath);
    void start(KJob *job);

    QPointer<QWidget> m_window;
    QString m_title;
    QHash<QString, QString> m_templates; // the text in the menu and the file to copy
};

#endif
