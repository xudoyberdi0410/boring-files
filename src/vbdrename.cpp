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
/** Words are kept apart, "Trip" and "1" make "Trip 1". Signs the user has typed do that themselves. */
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
 * Renames one after another. Unlike KIO::BatchRenameJob it stops when a name has been taken in the meantime: that one
 * asks what to do, and an item skipped there is taken for a renamed one when undoing.
 * After an error or a stop the item with a temporary name gets a real one, its file would seem lost otherwise.
 */
class RenameJob : public KIO::Job
{
public:
    explicit RenameJob(const QList<std::pair<QUrl, QUrl>> &steps)
        : m_steps(steps)
    {
        setTotalAmount(KJob::Items, steps.size());
        if (steps.size() > 1) {
            KIO::getJobTracker()->registerJob(this);
        }
        QMetaObject::invokeMethod(this, &RenameJob::next, Qt::QueuedConnection);
    }

    /** What has really happened, in this order. */
    QList<std::pair<QUrl, QUrl>> done() const
    {
        return m_done;
    }

    QString errorString() const override
    {
        const QString text = KIO::Job::errorString();
        return m_lost.isEmpty() ? text : text + QLatin1String("\n\n") + m_lost;
    }

protected:
    /** The step that runs now is waited for: nobody could tell whether it was done, and there may be a name to give back. */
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
        if (!m_temporary.isEmpty()) {
            triedToPutBack(job);
        } else if (job->error()) {
            setError(job->error());
            setErrorText(job->errorText());
            putBack();
        } else {
            m_done << m_steps.at(m_done.size());
            next();
        }
    }

private:
    void next()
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
            putBack();
            return;
        }
        move(from, to);
    }

    void move(const QUrl &from, const QUrl &to)
    {
        KIO::CopyJob *job = KIO::moveAs(from, to, KIO::HideProgressInfo);
        job->setUiDelegate(nullptr);
        job->setUiDelegateExtension(nullptr);
        addSubjob(job);
    }

    void putBack()
    {
        // only a step that takes an item from its temporary name begins where another one has ended
        QHash<QUrl, QUrl> origins;
        for (const auto &[from, to] : std::as_const(m_done)) {
            origins.insert(to, from);
        }
        for (qsizetype i = m_done.size(); i < m_steps.size(); ++i) {
            const auto &[from, to] = m_steps.at(i);
            const auto origin = origins.constFind(from);
            if (origin != origins.constEnd()) {
                m_temporary = from;
                m_old = *origin;
                m_new = to;
                m_place = m_old;
                move(m_temporary, m_place);
                return;
            }
        }
        emitResult();
    }

    void triedToPutBack(KJob *job)
    {
        if (!job->error()) {
            m_done.removeIf([this](const auto &step) { // another item had this name before, but that one is gone
                return step.second == m_place;
            });
            const auto hiding = std::find_if(m_done.begin(), m_done.end(), [this](const auto &step) {
                return step.second == m_temporary;
            });
            const bool wasNeeded = std::any_of(m_done.cbegin(), m_done.cend(), [this](const auto &step) {
                return step.first == m_place;
            });
            if (m_place == m_old) {
                m_done.erase(hiding);
            } else if (wasNeeded) { // the item has to make room for another one when undoing
                m_done << std::pair(m_temporary, m_place);
            } else {
                hiding->second = m_place;
            }
            emitResult();
            return;
        }

        const int error = job->error();
        const bool taken = error == KIO::ERR_FILE_ALREADY_EXIST || error == KIO::ERR_DIR_ALREADY_EXIST || error == KIO::ERR_IDENTICAL_FILES;
        ++m_tries;
        if (m_tries == 1) {
            m_place = m_new;
        } else if (m_tries == 2 || (taken && m_tries < 100)) {
            const QString name = m_tries == 2 ? m_old.fileName() : m_place.fileName();
            m_place = withName(m_old.adjusted(QUrl::RemoveFilename), KFileUtils::makeSuggestedName(name));
        } else {
            if (this->error() == KJob::KilledJobError) { // nothing is shown for it
                setError(error);
                setErrorText(job->errorText());
            }
            m_lost = i18nc("@info %1 is the old name of a file, %2 is where it is now",
                           "“%1” could not get its name back. It is here now: %2",
                           m_old.fileName(),
                           m_temporary.toDisplayString(QUrl::PreferLocalFile));
            emitResult();
            return;
        }
        move(m_temporary, m_place);
    }

    const QList<std::pair<QUrl, QUrl>> m_steps;
    QList<std::pair<QUrl, QUrl>> m_done;
    bool m_stopped = false;

    // the item that gets a real name back
    QUrl m_temporary;
    QUrl m_old;
    QUrl m_new;
    QUrl m_place; // the name that is tried now
    int m_tries = 0;
    QString m_lost;
};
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
            while (result.startsWith(QLatin1Char(' '))) { // left over when the first word is taken away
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
        // the same rule as in KIO::RenameFileDialog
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
            continue; // the one that takes the name of this one is to blame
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
        QString path = folder.url.path();
        // from the end, so that the part before is still the old one
        for (qsizetype end = path.size() - 1; end > 0; end = path.lastIndexOf(QLatin1Char('/'), end - 1)) {
            QUrl url = folder.url;
            url.setPath(path.left(end));
            const auto name = newNames.constFind(url);
            if (name != newNames.constEnd()) {
                const qsizetype start = path.lastIndexOf(QLatin1Char('/'), end - 1) + 1;
                path.replace(start, end - start, *name);
            }
        }
        QUrl url = folder.url;
        url.setPath(path);
        folders << url;
    }
    QList<QUrl> urls;
    for (int i = 0; i < m_entries.size(); ++i) {
        const int folder = m_entries.at(i).folder;
        urls << (folders.at(folder) == m_folders.at(folder).url ? newUrl(i) : withName(folders.at(folder), newName(i)));
    }
    return urls;
}

QList<std::pair<QUrl, QUrl>> VbdRenamePlan::steps() const
{
    QHash<std::pair<int, QString>, int> owners;
    for (int i = 0; i < m_entries.size(); ++i) {
        if (isChanged(i)) {
            owners.insert({m_entries.at(i).folder, key(m_entries.at(i).folder, m_entries.at(i).old)}, i);
        }
    }
    // the item that has the wanted name now; not the item itself, "a.txt" can become "A.txt"
    const auto blocker = [&](int i) {
        const Entry &entry = m_entries.at(i);
        const int owner = owners.value({entry.folder, key(entry.folder, entry.name)}, -1);
        return owner == i ? -1 : owner;
    };

    QList<std::pair<QUrl, QUrl>> steps;
    enum State : char {
        Waiting,
        OnPath,
        Done,
    };
    QList<State> states(m_entries.size(), Waiting);
    // the deepest first: an item is not found any more when its folder has got a new name
    QList<qsizetype> depths;
    for (const Folder &folder : m_folders) {
        depths << folder.url.path().count(QLatin1Char('/'));
    }
    QList<int> order(m_entries.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return depths.at(m_entries.at(a).folder) > depths.at(m_entries.at(b).folder);
    });
    for (const int start : std::as_const(order)) {
        if (states.at(start) != Waiting || !isChanged(start)) {
            continue;
        }
        QList<int> path;
        int next = start;
        while (next >= 0 && states.at(next) == Waiting) {
            states[next] = OnPath;
            path << next;
            next = blocker(next);
        }
        int moved = -1;
        QUrl temporary;
        if (next >= 0 && states.at(next) == OnPath) {
            moved = next;
            temporary = withName(m_folders.at(m_entries.at(moved).folder).url,
                                 QStringLiteral(".rename-%1").arg(QRandomGenerator::global()->generate64(), 16, 16, QLatin1Char('0')));
            steps << std::pair(m_items.at(moved).url(), temporary);
        }
        for (auto it = path.crbegin(); it != path.crend(); ++it) {
            steps << std::pair(*it == moved ? temporary : m_items.at(*it).url(), newUrl(*it));
            states[*it] = Done;
        }
    }
    return steps;
}

// ---- VbdRename

VbdRename::VbdRename(const KFileItemList &items, QWidget *parent)
    : m_items(items) // not a child of the widget: a tab can be closed while the job runs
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
        // KIO undoes the steps in the order they are recorded in, not backwards. That fails when a file has taken the name
        // of another one, so a job that does nothing records them, the last one first. After an error or a stop those done can be undone.
        QList<std::pair<QUrl, QUrl>> done = job->done();
        std::reverse(done.begin(), done.end());
        if (!done.isEmpty()) {
            QList<QUrl> sources;
            for (const auto &step : std::as_const(done)) {
                sources << step.first;
            }
            const auto same = [](QStringView name) {
                return name.toString();
            };
            KIO::BatchRenameJob *record = KIO::batchRenameWithFunction(QList<QUrl>(), same, KIO::HideProgressInfo);
            const QUrl folder = sources.first().adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
            KIO::FileUndoManager::self()->recordJob(KIO::FileUndoManager::BatchRename, sources, folder, record);
            for (const auto &[from, to] : std::as_const(done)) {
                Q_EMIT record->fileRenamed(from, to);
            }
        }
        finish(job, urls);
    });
}

void VbdRename::finish(KJob *job, const QList<QUrl> &urls)
{
    if (!job->error()) {
        Q_EMIT renamingFinished(urls);
    } else if (job->error() == KJob::KilledJobError) {
        // stopped by the user
    } else if (isSignalConnected(QMetaMethod::fromSignal(&VbdRename::error))) {
        Q_EMIT error(job);
    } else {
        KMessageBox::error(KJobWidgets::window(job), job->errorString());
    }
    deleteLater();
}

#include "moc_vbdrename.cpp"
