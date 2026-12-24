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

/** VBD: how to make the new names from the old ones. The extension always stays as it is. */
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

    QString name; // the number replaces "#". With "###" it has at least three digits
    bool number = true;
    int first = 1;
    int digits = 1;
    OldName oldName = Drop; // what happens to the old name

    QString find;
    QString with;
    bool exactCase = true;

    QString text;
    bool textAtEnd = false;

    /** Whether the user has entered enough to change anything. */
    bool isReady() const;

    /** The new name without the extension. \a index counts the items from 0. */
    QString apply(const QString &oldName, int index) const;
};

/** VBD: finds the new names of several items, what is wrong with them, and the order in which they can be renamed. */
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
        Taken, // an item that is not renamed has this name
    };

    /** Renames in the order they are done in, each from one url to another. */
    using Steps = QList<std::pair<QUrl, QUrl>>;

    explicit VbdRenamePlan(const KFileItemList &items);

    const KFileItemList &items() const;

    /** The folders of the items. In most cases it is only one, but results of a search can be from many. */
    QList<QUrl> folders() const;

    /** Sets the names of all items in \a folder, including the hidden ones. Without it no name is reported as Taken. */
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
        bool windows = false; // see VbdNames::isWindowsDisk()
        QSet<QString> others; // the keys of the items that are not renamed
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
    /** For comparing names: two names are the same in \a folder if their keys are the same. */
    QString key(int folder, const QString &name) const;

    const KFileItemList m_items;
    QList<Folder> m_folders;
    QList<Entry> m_entries;
    int m_changed = 0;
    int m_problems = 0;
};

/**
 * VBD: asks for new names in a window and renames the items. Replaces KIO::RenameFileDialog.
 *
 * It deletes itself at the end.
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
    /** \a urls has the new url of each item, in the same order as the items. */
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
