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

/** VBD: what the actions of Dolphin are called in the windows "Toolbar Buttons" and "Keyboard Shortcuts". */
namespace VbdActions
{
enum Page {
    Around,
    View,
    Files,
    Windows,
    Panels,
    Program,
    ContextMenu,
    Nowhere // only on the toolbar: a line and a space
};

struct Entry {
    QString name;
    QString title; // empty: the text of the action
};

struct Group {
    QString title;
    Page page;
    bool rare;
    QList<Entry> actions;
};

/** Every action of the collection once. A new one that is not known here comes to "Other". */
QList<Group> groups(const KActionCollection *collection);

/** The text of an action without the mark of the accelerator and the dots at the end. */
QString plain(const QString &text);

/** Whether every word begins some word of the text: "tab" is not in "editable". */
bool fits(const QString &text, const QStringList &words);
}

#endif
