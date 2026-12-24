/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDACTIONNAMES_H
#define VBDACTIONNAMES_H

#include <QList>
#include <QStringList>

class KActionCollection;

/** VBD: the names and groups of all actions, for the windows "Toolbar Buttons" and "Keyboard Shortcuts". */
namespace VbdActions
{
/** The pages of the window "Keyboard Shortcuts". */
enum Page {
    Around,
    View,
    Files,
    Windows,
    Panels,
    Program,
    ContextMenu,
    Nowhere // for the line and the space, which only exist on the toolbar
};

struct Entry {
    QString name;
    QString title; // if it is empty, use the text of the action
};

struct Group {
    QString title;
    Page page;
    bool rare; // hidden until the user asks for more
    QList<Entry> actions;
};

/** Returns every action of \a collection exactly once. Actions that are not known here, for example new ones, are in "Other". */
QList<Group> groups(const KActionCollection *collection);

/** Whether the action is a field on the toolbar. There is nothing to rename in it and nothing to start with a shortcut. */
bool isField(const QString &name);

/** The text of an action without the mark of the accelerator and the dots at the end. */
QString plain(const QString &text);

/** Whether each of \a words is the beginning of a word in \a text. So "tab" does not fit "editable". */
bool fits(const QString &text, const QStringList &words);
}

#endif
