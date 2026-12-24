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

#include <utility>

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

    /** Renames in the order they are done in, each from one url to another. */
    using Steps = QList<std::pair<QUrl, QUrl>>;

    explicit VbdRenamePlan(const KFileItemList &items);

    const KFileItemList &items() const;

    /** The folders of the items, in most cases one. */
    QList<QUrl> folders() const;

    /** Everything that \a folder has, hidden files too. */
    void setContents(const QUrl &folder, const QStringList &names);

    void setRule(const VbdRenameRule &rule);

    QString oldName(int index) const;
    QString newName(int index) const;
    QUrl newUrl(int index) const; // in the folder as it is called now, see finalUrls()
    bool isChanged(int index) const;
    bool becomesHidden(int index) const;
    Problem problem(int index) const;

    int changed() const;
    int problems() const;
    int firstProblem() const;

    /** Where the items are after all steps. Differs from newUrl() when a folder is renamed together with items inside it. */
    QList<QUrl> finalUrls() const;

    /**
     * Items can take the names of each other: those in the way go first, circles are cut with a temporary name.
     * The items inside a folder go before the folder itself.
     */
    Steps steps() const;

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
    QList<int> deepestFirst() const;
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

    /**
     * Whether an item has got a name that another one of the items had before. The old url does not tell then which of
     * the two is meant. Only the names are compared, a folder above the items may have been renamed too.
     */
    static bool reusesOldNames(const QList<QUrl> &oldUrls, const QList<QUrl> &newUrls);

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
