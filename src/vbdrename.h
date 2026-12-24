/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDRENAME_H
#define VBDRENAME_H

#include "dolphin_export.h"

#include <KFileItem>

#include <QObject>
#include <QSet>
#include <QUrl>

class KJob;
class QWidget;

/** VBD: how the new names are made from the old ones. The extension is never part of it. */
struct DOLPHIN_EXPORT VbdRenameRule {
    enum Way {
        NewName,
        ReplaceText,
        AddText,
    };
    enum OldName {
        Drop,
        AtStart,
        AtEnd,
    };

    Way way = NewName;

    QString name; // a "#" is the place of the number, "###" makes it three digits long
    bool number = true;
    int first = 1;
    int digits = 1;
    OldName oldName = Drop;

    QString find;
    QString with;
    bool exactCase = true;

    QString text;
    bool textAtEnd = false;

    /** Whether there is something to do at all. */
    bool isReady() const;

    /** The new name without the extension. \a index counts the items from 0. */
    QString apply(const QString &oldName, int index) const;
};

/** VBD: the new names of some items, what is wrong with them, and in which order to rename. */
class DOLPHIN_EXPORT VbdRenamePlan
{
public:
    enum Problem {
        NoProblem,
        Empty,
        Reserved, // "." and ".."
        Forbidden, // characters the disk cannot store
        TooLong,
        Repeated, // two of the items get this name
        Taken, // by something that is not renamed
    };

    explicit VbdRenamePlan(const KFileItemList &items);

    const KFileItemList &items() const;

    /** The folders of the items, in most cases one. */
    QList<QUrl> folders() const;

    /** Everything that \a folder has, hidden files too. */
    void setContents(const QUrl &folder, const QStringList &names);

    void setRule(const VbdRenameRule &rule);

    QString oldName(int index) const;
    QString newName(int index) const;
    QUrl newUrl(int index) const; // while the folders of the item have their old names
    bool isChanged(int index) const;
    bool becomesHidden(int index) const;
    Problem problem(int index) const;

    int changed() const;
    int problems() const;
    int firstProblem() const;

    /** Where the items are when everything is renamed, the folders they are in too. */
    QList<QUrl> finalUrls() const;

    /**
     * Items can take the names of each other: those in the way go first, circles are cut with a temporary name.
     * What is inside of a folder goes before the folder.
     */
    QList<std::pair<QUrl, QUrl>> steps() const;

private:
    struct Folder {
        QUrl url;
        bool windows = false;
        QSet<QString> others; // names that stay
    };

    struct Entry {
        QString old;
        QString base;
        QString extension; // with the dot
        QString name;
        int folder = 0;
        Problem problem = NoProblem;
    };

    void check();
    QString key(int folder, const QString &name) const;

    const KFileItemList m_items;
    QList<Folder> m_folders;
    QList<Entry> m_entries;
    int m_changed = 0;
    int m_problems = 0;
};

/**
 * VBD: asks for the new names in a window and renames, used in place of KIO::RenameFileDialog.
 * It deletes itself when done.
 */
class DOLPHIN_EXPORT VbdRename : public QObject
{
    Q_OBJECT

public:
    VbdRename(const KFileItemList &items, QWidget *parent);

    void open();

    /** Renames without a window. */
    void start(const VbdRenamePlan &plan);

Q_SIGNALS:
    /** One url for each item, in the order of the items. */
    void renamingFinished(const QList<QUrl> &urls);
    void error(KJob *job);

private:
    void startOne(const QString &name);
    void finish(KJob *job, const QList<QUrl> &urls);

    const KFileItemList m_items;
    QWidget *const m_parent;
    bool m_started = false;
};

#endif
