/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdrename.h"

#include "vbdnamedialog.h"
#include "vbdnames.h"
#include "vbdrenamedialog.h"

#include <KFileUtils>
#include <KIO/BatchRenameJob>
#include <KIO/CopyJob>
#include <KIO/FileUndoManager>
#include <KIO/Global>
#include <KIO/JobTracker>
#include <KJobTrackerInterface>
#include <KJobWidgets>
#include <KLocalizedString>
#include <KMessageBox>

#include <QMetaMethod>
#include <QRandomGenerator>

#include <algorithm>
#include <numeric>

namespace
{
/** Puts a space between two words, so "Trip" and "1" become "Trip 1", but "Trip-" and "1" become "Trip-1". */
QString join(const QString &left, const QString &right)
{
    const bool space = !left.isEmpty() && !right.isEmpty() && left.back().isLetterOrNumber() && right.front().isLetterOrNumber();
    return left + (space ? QStringLiteral(" ") : QString()) + right;
}

QUrl withName(const QUrl &folder, const QString &name)
{
    QUrl url = folder;
    url.setPath(folder.path() + name);
    return url;
}

/**
 * Where \a folder is after some folders have been renamed: it can be one of them or be inside of them.
 * \a newNames has the new name for the old url of each.
 */
QUrl renamedFolder(const QUrl &folder, const QHash<QUrl, QString> &newNames)
{
    QString path = folder.path();
    // From the last part of the path to the first, so that everything before a part still has its old name
    qsizetype end = path.size() - 1;
    while (end > 0) {
        const qsizetype start = path.lastIndexOf(QLatin1Char('/'), end - 1) + 1;
        QUrl url = folder;
        url.setPath(path.left(end));
        const auto name = newNames.constFind(url);
        if (name != newNames.constEnd()) {
            path.replace(start, end - start, *name);
        }
        end = start - 1;
    }
    QUrl result = folder;
    result.setPath(path);
    return result;
}

/**
 * Renames one item after another.
 *
 * KIO::BatchRenameJob asks what to do when a name has been taken in the meantime, and an item skipped there counts as
 * a renamed one when undoing. This job stops with an error instead.
 *
 * After an error or a stop one item may be left with a temporary name. That name is hidden and the file would seem
 * lost, so the job gives the item a visible name before it ends.
 */
class RenameJob : public KIO::Job
{
public:
    explicit RenameJob(const VbdRenamePlan::Steps &steps)
        : m_steps(steps)
    {
        setTotalAmount(KJob::Items, steps.size());
        if (steps.size() > 1) {
            KIO::getJobTracker()->registerJob(this);
        }
        QMetaObject::invokeMethod(this, &RenameJob::startNextStep, Qt::QueuedConnection);
    }

    /** What has really been renamed. After an error or a stop this can differ from the first of the planned steps. */
    VbdRenamePlan::Steps doneSteps() const
    {
        return m_done;
    }

    QString errorString() const override
    {
        const QString text = KIO::Job::errorString();
        return m_hiddenItemText.isEmpty() ? text : text + QLatin1String("\n\n") + m_hiddenItemText;
    }

protected:
    /**
     * Refuses to be killed at once and stops after the current step instead. If that step was killed, nobody could tell
     * whether it was done, and an item with a temporary name still has to get a visible one.
     */
    bool doKill() override
    {
        m_stopped = true;
        if (isSuspended()) {
            resume();
        }
        return false;
    }

    void slotResult(KJob *job) override
    {
        removeSubjob(job);
        const bool restoring = !m_temporaryUrl.isEmpty();
        if (restoring) {
            finishRestoring(job);
        } else if (job->error()) {
            setError(job->error());
            setErrorText(job->errorText());
            restoreTemporary();
        } else {
            m_done << m_steps.at(m_done.size());
            startNextStep();
        }
    }

private:
    static constexpr int MaxRestoreAttempts = 100;

    void startNextStep()
    {
        const qsizetype count = m_done.size();
        setProcessedAmount(KJob::Items, count);
        emitPercent(count, m_steps.size());
        if (count == m_steps.size()) {
            emitResult();
            return;
        }
        const auto &[from, to] = m_steps.at(count);
        if (count % 50 == 0) { // drawing it for every file takes longer than renaming
            Q_EMIT description(this,
                               i18nc("@title job", "Renaming"),
                               {i18nc("@label the old name of a file", "From"), from.fileName()},
                               {i18nc("@label the new name of a file", "To"), to.fileName()});
        }
        if (m_stopped) {
            setError(KJob::KilledJobError);
            restoreTemporary();
            return;
        }
        startMoving(from, to);
    }

    void startMoving(const QUrl &from, const QUrl &to)
    {
        KIO::CopyJob *job = KIO::moveAs(from, to, KIO::HideProgressInfo);
        job->setUiDelegate(nullptr);
        job->setUiDelegateExtension(nullptr);
        addSubjob(job);
    }

    // ---- The item with a temporary name

    /** Starts to give it a visible name. Ends the job when there is no such item. */
    void restoreTemporary()
    {
        // An item has a temporary name when it was moved there and the step that moves it on is still to be done.
        // No other step begins where a done one has ended.
        QHash<QUrl, QUrl> oldUrls;
        for (const auto &[from, to] : std::as_const(m_done)) {
            oldUrls.insert(to, from);
        }
        for (qsizetype i = m_done.size(); i < m_steps.size(); ++i) {
            const auto &[from, to] = m_steps.at(i);
            const auto oldUrl = oldUrls.constFind(from);
            if (oldUrl != oldUrls.constEnd()) {
                m_temporaryUrl = from;
                m_oldUrl = *oldUrl;
                m_newUrl = to;
                tryToRestore(m_oldUrl);
                return;
            }
        }
        emitResult();
    }

    void tryToRestore(const QUrl &url)
    {
        m_triedUrl = url;
        startMoving(m_temporaryUrl, url);
    }

    /** Tries the old name, then the new one, then "name (1)", "name (2)" and so on while these are taken. */
    void finishRestoring(KJob *job)
    {
        if (!job->error()) {
            recordRestored();
            emitResult();
            return;
        }
        const int error = job->error();
        const bool taken = error == KIO::ERR_FILE_ALREADY_EXIST || error == KIO::ERR_DIR_ALREADY_EXIST || error == KIO::ERR_IDENTICAL_FILES;
        ++m_failedAttempts;
        if (m_failedAttempts == 1) {
            tryToRestore(m_newUrl);
        } else if (m_failedAttempts == 2) {
            tryToRestore(withNextNumber(m_oldUrl));
        } else if (taken && m_failedAttempts < MaxRestoreAttempts) {
            tryToRestore(withNextNumber(m_triedUrl));
        } else {
            giveUpRestoring(job);
        }
    }

    static QUrl withNextNumber(const QUrl &url)
    {
        return withName(url.adjusted(QUrl::RemoveFilename), KFileUtils::makeSuggestedName(url.fileName()));
    }

    /** Changes the done steps so that undoing them finds the item under its visible name. */
    void recordRestored()
    {
        // An item that was given this name before is gone, or the name would not have been free
        m_done.removeIf([this](const auto &step) {
            return step.second == m_triedUrl;
        });
        const auto hiding = std::find_if(m_done.begin(), m_done.end(), [this](const auto &step) {
            return step.second == m_temporaryUrl;
        });
        const bool anotherHadThisName = std::any_of(m_done.cbegin(), m_done.cend(), [this](const auto &step) {
            return step.first == m_triedUrl;
        });
        if (m_triedUrl == m_oldUrl) {
            m_done.erase(hiding);
        } else if (anotherHadThisName) {
            // Undoing goes backwards, so this item leaves the name before the other one gets it back
            m_done << std::pair(m_temporaryUrl, m_triedUrl);
        } else {
            hiding->second = m_triedUrl;
        }
    }

    /** Ends the job and tells where the item is. */
    void giveUpRestoring(KJob *job)
    {
        if (this->error() == KJob::KilledJobError) { // a stop shows no message, but this one has to be seen
            setError(job->error());
            setErrorText(job->errorText());
        }
        m_hiddenItemText = i18nc("@info %1 is the old name of a file, %2 is where it is now",
                                 "“%1” could not get its name back. It is here now: %2",
                                 m_oldUrl.fileName(),
                                 m_temporaryUrl.toDisplayString(QUrl::PreferLocalFile));
        emitResult();
    }

    const VbdRenamePlan::Steps m_steps;
    VbdRenamePlan::Steps m_done;
    bool m_stopped = false;

    // the item with a temporary name, set while it gets a visible one
    QUrl m_temporaryUrl;
    QUrl m_oldUrl;
    QUrl m_newUrl;
    QUrl m_triedUrl;
    int m_failedAttempts = 0;
    QString m_hiddenItemText; // where the item is, when no name was possible
};

/**
 * Lets the user undo \a done.
 *
 * KIO undoes the steps in the order they are recorded in, not backwards. That fails when a file has taken the name of
 * another one, so a job that does nothing records them, the last one first.
 */
void recordForUndo(const VbdRenamePlan::Steps &done)
{
    if (done.isEmpty()) {
        return;
    }
    const VbdRenamePlan::Steps backwards(done.crbegin(), done.crend());
    QList<QUrl> sources;
    for (const auto &[from, to] : backwards) {
        sources << from;
    }
    const auto same = [](QStringView name) {
        return name.toString();
    };
    KIO::BatchRenameJob *record = KIO::batchRenameWithFunction(QList<QUrl>(), same, KIO::HideProgressInfo);
    const QUrl folder = sources.first().adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
    KIO::FileUndoManager::self()->recordJob(KIO::FileUndoManager::BatchRename, sources, folder, record);
    for (const auto &[from, to] : backwards) {
        Q_EMIT record->fileRenamed(from, to);
    }
}
}

// ---- VbdRenameRule

bool VbdRenameRule::isReady() const
{
    switch (way) {
    case NewName:
        return !name.isEmpty() || (oldName != Drop && number);
    case ReplaceText:
        return !find.isEmpty();
    case AddText:
        return !text.isEmpty();
    }
    return false;
}

QString VbdRenameRule::apply(const QString &old, int index) const
{
    if (!isReady()) {
        return old;
    }
    switch (way) {
    case NewName: {
        QString result = name;
        if (number) {
            const qsizetype end = name.lastIndexOf(QLatin1Char('#')) + 1;
            qsizetype start = end;
            while (start > 0 && name.at(start - 1) == QLatin1Char('#')) {
                --start;
            }
            const int width = qMax(digits, int(end - start));
            const QString count = QString::number(first + qint64(index)).rightJustified(width, QLatin1Char('0'));
            result = end > 0 ? QString(name).replace(start, end - start, count) : join(name, count);
        }
        return oldName == Drop ? result : oldName == AtStart ? join(old, result) : join(result, old);
    }
    case ReplaceText: {
        QString result = old;
        result.replace(find, with, exactCase ? Qt::CaseSensitive : Qt::CaseInsensitive);
        if (result != old) {
            while (result.startsWith(QLatin1Char(' '))) { // it is left when the first word was removed
                result.remove(0, 1);
            }
        }
        return result;
    }
    case AddText:
        return textAtEnd ? old + text : text + old;
    }
    return old;
}

// ---- VbdRenamePlan

VbdRenamePlan::VbdRenamePlan(const KFileItemList &items)
    : m_items(items)
{
    QHash<QUrl, int> known;
    m_entries.reserve(items.size());
    for (const KFileItem &item : items) {
        const QUrl folder = item.url().adjusted(QUrl::RemoveFilename);
        auto place = known.constFind(folder);
        if (place == known.constEnd()) {
            place = known.insert(folder, int(m_folders.size()));
            m_folders << Folder{folder, VbdNames::isWindowsDisk(folder), {}};
        }
        Entry entry;
        entry.old = item.url().fileName();
        // The same rule as in KIO::RenameFileDialog: a link to a folder can have an extension
        const QString extension = VbdNames::extension(entry.old, item.isDir() && !item.isLink());
        if (!extension.isEmpty()) {
            entry.extension = entry.old.right(extension.size() + 1);
        }
        entry.base = entry.old.chopped(entry.extension.size());
        entry.name = entry.old;
        entry.folder = *place;
        m_entries << entry;
    }
}

const KFileItemList &VbdRenamePlan::items() const
{
    return m_items;
}

QList<QUrl> VbdRenamePlan::folders() const
{
    QList<QUrl> urls;
    for (const Folder &folder : m_folders) {
        urls << folder.url;
    }
    return urls;
}

QString VbdRenamePlan::key(int folder, const QString &name) const
{
    return m_folders.at(folder).windows ? name.toCaseFolded() : name;
}

void VbdRenamePlan::setContents(const QUrl &folder, const QStringList &names)
{
    for (int i = 0; i < m_folders.size(); ++i) {
        if (m_folders.at(i).url != folder) {
            continue;
        }
        QSet<QString> others;
        for (const QString &name : names) {
            others.insert(key(i, name));
        }
        for (const Entry &entry : std::as_const(m_entries)) {
            if (entry.folder == i) {
                others.remove(key(i, entry.old));
            }
        }
        m_folders[i].others = others;
    }
    check();
}

void VbdRenamePlan::setRule(const VbdRenameRule &rule)
{
    for (int i = 0; i < m_entries.size(); ++i) {
        Entry &entry = m_entries[i];
        const QString base = rule.apply(entry.base, i);
        entry.name = base == entry.base ? entry.old : base.isEmpty() ? QString() : KIO::encodeFileName(base + entry.extension);
    }
    check();
}

void VbdRenamePlan::check()
{
    m_changed = 0;
    m_problems = 0;
    QHash<std::pair<int, QString>, int> count;
    for (const Entry &entry : std::as_const(m_entries)) {
        ++count[{entry.folder, key(entry.folder, entry.name)}];
    }
    for (Entry &entry : m_entries) {
        entry.problem = NoProblem;
        if (entry.name == entry.old) {
            continue; // if another item gets the same name, the problem is reported for that one
        }
        ++m_changed;
        const Folder &folder = m_folders.at(entry.folder);
        const QString name = key(entry.folder, entry.name);
        if (entry.name.isEmpty()) {
            entry.problem = Empty;
        } else if (entry.name == QLatin1String(".") || entry.name == QLatin1String("..")) {
            entry.problem = Reserved;
        } else if (folder.windows && !VbdNames::forbiddenOnWindowsDisk(entry.name).isEmpty()) {
            entry.problem = Forbidden;
        } else if (VbdNames::isTooLong(entry.name)) {
            entry.problem = TooLong;
        } else if (count.value({entry.folder, name}) > 1) {
            entry.problem = Repeated;
        } else if (folder.others.contains(name)) {
            entry.problem = Taken;
        }
        m_problems += entry.problem != NoProblem;
    }
}

QString VbdRenamePlan::oldName(int index) const
{
    return m_entries.at(index).old;
}

QString VbdRenamePlan::newName(int index) const
{
    return m_entries.at(index).name;
}

QUrl VbdRenamePlan::newUrl(int index) const
{
    return isChanged(index) ? withName(m_folders.at(m_entries.at(index).folder).url, newName(index)) : m_items.at(index).url();
}

bool VbdRenamePlan::isChanged(int index) const
{
    return m_entries.at(index).name != m_entries.at(index).old;
}

bool VbdRenamePlan::becomesHidden(int index) const
{
    return newName(index).startsWith(QLatin1Char('.')) && !oldName(index).startsWith(QLatin1Char('.'));
}

VbdRenamePlan::Problem VbdRenamePlan::problem(int index) const
{
    return m_entries.at(index).problem;
}

int VbdRenamePlan::changed() const
{
    return m_changed;
}

int VbdRenamePlan::problems() const
{
    return m_problems;
}

int VbdRenamePlan::firstProblem() const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (problem(i) != NoProblem) {
            return i;
        }
    }
    return -1;
}

QList<QUrl> VbdRenamePlan::finalUrls() const
{
    QHash<QUrl, QString> newNames;
    for (int i = 0; i < m_entries.size(); ++i) {
        if (isChanged(i)) {
            newNames.insert(m_items.at(i).url(), newName(i));
        }
    }
    QList<QUrl> folders;
    for (const Folder &folder : m_folders) {
        folders << renamedFolder(folder.url, newNames);
    }
    QList<QUrl> urls;
    for (int i = 0; i < m_entries.size(); ++i) {
        const int folder = m_entries.at(i).folder;
        const bool moved = folders.at(folder) != m_folders.at(folder).url;
        urls << (moved ? withName(folders.at(folder), newName(i)) : newUrl(i));
    }
    return urls;
}

/** The order to rename in: an item cannot be found any more once a folder above it has a new name. */
QList<int> VbdRenamePlan::deepestFirst() const
{
    QList<qsizetype> depths;
    for (const Folder &folder : m_folders) {
        depths << folder.url.path().count(QLatin1Char('/'));
    }
    QList<int> order(m_entries.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return depths.at(m_entries.at(a).folder) > depths.at(m_entries.at(b).folder);
    });
    return order;
}

VbdRenamePlan::Steps VbdRenamePlan::steps() const
{
    QHash<std::pair<int, QString>, int> owners;
    for (int i = 0; i < m_entries.size(); ++i) {
        if (isChanged(i)) {
            owners.insert({m_entries.at(i).folder, key(m_entries.at(i).folder, m_entries.at(i).old)}, i);
        }
    }
    // The item that has to be renamed before item i, because it still has the name that i gets. An item is never its own
    // blocker, although on a Windows disk "a.txt" and "A.txt" are the same name
    const auto blocker = [&](int i) {
        const Entry &entry = m_entries.at(i);
        const int owner = owners.value({entry.folder, key(entry.folder, entry.name)}, -1);
        return owner == i ? -1 : owner;
    };

    Steps steps;
    enum State : char {
        Waiting,
        OnPath, // of the current start
        Done,
    };
    QList<State> states(m_entries.size(), Waiting);
    const QList<int> order = deepestFirst();
    for (const int start : order) {
        if (states.at(start) != Waiting || !isChanged(start)) {
            continue;
        }
        // Follow the blockers until a name is free
        QList<int> path;
        int next = start;
        while (next >= 0 && states.at(next) == Waiting) {
            states[next] = OnPath;
            path << next;
            next = blocker(next);
        }
        // If they form a circle, one of them gets a temporary name first
        int moved = -1;
        QUrl temporary;
        if (next >= 0 && states.at(next) == OnPath) {
            moved = next;
            temporary = withName(m_folders.at(m_entries.at(moved).folder).url,
                                 QStringLiteral(".rename-%1").arg(QRandomGenerator::global()->generate64(), 16, 16, QLatin1Char('0')));
            steps << std::pair(m_items.at(moved).url(), temporary);
        }
        // The last one of the path can be renamed at once, and that makes the name free for the one before it
        for (auto it = path.crbegin(); it != path.crend(); ++it) {
            steps << std::pair(*it == moved ? temporary : m_items.at(*it).url(), newUrl(*it));
            states[*it] = Done;
        }
    }
    return steps;
}

// ---- VbdRename

VbdRename::VbdRename(const KFileItemList &items, QWidget *parent)
    : m_items(items) // it is no child of the widget, because the user can close the tab while the job runs
    , m_parent(parent)
{
}

void VbdRename::open()
{
    QDialog *window = nullptr;
    if (m_items.size() == 1) {
        const KFileItem item = m_items.first();
        auto *dialog = new VbdNameDialog(VbdNameDialog::Rename,
                                         item.url().adjusted(QUrl::RemoveFilename),
                                         item.url().fileName(),
                                         QIcon::fromTheme(item.iconName()),
                                         m_parent);
        dialog->setItem(item);
        connect(dialog, &QDialog::accepted, this, [this, dialog] {
            startOne(dialog->name());
        });
        window = dialog;
    } else {
        auto *dialog = new VbdRenameDialog(m_items, m_parent);
        connect(dialog, &QDialog::accepted, this, [this, dialog] {
            start(dialog->plan());
        });
        window = dialog;
    }
    connect(window, &QObject::destroyed, this, [this] {
        if (!m_started) {
            deleteLater();
        }
    });
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->open();
}

void VbdRename::startOne(const QString &name)
{
    m_started = true;
    const QUrl oldUrl = m_items.first().url();
    const QUrl newUrl = withName(oldUrl.adjusted(QUrl::RemoveFilename), KIO::encodeFileName(name));
    KIO::CopyJob *job = KIO::moveAs(oldUrl, newUrl, KIO::HideProgressInfo);
    KJobWidgets::setWindow(job, m_parent);
    KIO::FileUndoManager::self()->recordJob(KIO::FileUndoManager::Rename, {oldUrl}, oldUrl.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash), job);
    connect(job, &KJob::result, this, [this, newUrl](KJob *job) {
        finish(job, {newUrl});
    });
}

void VbdRename::start(const VbdRenamePlan &plan)
{
    m_started = true;
    const QList<QUrl> urls = plan.finalUrls();
    auto *job = new RenameJob(plan.steps());
    KJobWidgets::setWindow(job, m_parent);
    connect(job, &KJob::result, this, [this, job, urls] {
        recordForUndo(job->doneSteps()); // after an error or a stop too
        finish(job, urls);
    });
}

bool VbdRename::reusesOldNames(const QList<QUrl> &oldUrls, const QList<QUrl> &newUrls)
{
    const QSet<QUrl> before(oldUrls.cbegin(), oldUrls.cend());
    for (qsizetype i = 0; i < oldUrls.size(); ++i) {
        const QUrl &oldUrl = oldUrls.at(i);
        const QUrl url = withName(oldUrl.adjusted(QUrl::RemoveFilename), newUrls.at(i).fileName());
        if (url != oldUrl && before.contains(url)) {
            return true;
        }
    }
    return false;
}

void VbdRename::finish(KJob *job, const QList<QUrl> &urls)
{
    if (!job->error()) {
        Q_EMIT renamingFinished(urls);
    } else if (job->error() == KJob::KilledJobError) {
        // The user has stopped it, so there is nothing to tell
    } else if (isSignalConnected(QMetaMethod::fromSignal(&VbdRename::error))) {
        Q_EMIT error(job);
    } else {
        KMessageBox::error(KJobWidgets::window(job), job->errorString());
    }
    deleteLater();
}

#include "moc_vbdrename.cpp"
