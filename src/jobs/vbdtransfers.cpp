/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdtransfers.h"

#include "dolphinmainwindow.h"
#include "global.h"
#include "vbdjobparts.h"

#include <KIO/CopyJob>
#include <KIO/DeleteJob>
#include <KIO/EmptyTrashJob>
#include <KIO/FileCopyJob>
#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenUrlJob>
#include <KInhibitionJobTracker>
#include <KJobWidgets>

#include <QApplication>
#include <QCloseEvent>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QFileInfo>
#include <QScrollArea>
#include <QScrollBar>

using namespace VbdSettings;

namespace VbdJobs
{
namespace
{
constexpr int Width = 480;
constexpr int RevealDelay = 500; // ms

QString size(qulonglong bytes)
{
    return KFormat().formatByteSize(bytes);
}

QString timeLeft(qulonglong seconds)
{
    if (seconds < 5) {
        return i18nc("@info time until the copying is done", "a few seconds left");
    }
    if (seconds < 60) {
        return i18ncp("@info time until the copying is done", "%1 second left", "%1 seconds left", (seconds + 4) / 5 * 5);
    }
    const int minutes = (seconds + 30) / 60;
    if (minutes < 60) {
        return i18ncp("@info time until the copying is done", "%1 minute left", "%1 minutes left", minutes);
    }
    return i18nc("@info time until the copying is done, hours and minutes", "%1 h %2 min left", minutes / 60, minutes % 60);
}

QString duration(qint64 milliseconds)
{
    const int seconds = qMax<qint64>(1, (milliseconds + 500) / 1000);
    if (seconds < 60) {
        return i18ncp("@info how long the copying took", "%1 second", "%1 seconds", seconds);
    }
    const int minutes = (seconds + 30) / 60;
    if (minutes < 60) {
        return i18ncp("@info how long the copying took", "%1 minute", "%1 minutes", minutes);
    }
    return i18nc("@info how long the copying took, hours and minutes", "%1 h %2 min", minutes / 60, minutes % 60);
}

/** The button "Details" of a card. It shows and hides the lower part. */
class Fold : public PlainButton
{
public:
    explicit Fold(QWidget *parent)
        : PlainButton(parent)
    {
        setText(i18nc("@action:button where a file goes and how many are left", "Details"));
        setCheckable(true);
        setFixedHeight(30);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(text()) + 44, 30);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (underMouse()) {
            VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, isDown() ? 0.14 : 0.06));
        }
        const auto flip = [this](const QRect &rect) {
            return QStyle::visualRect(layoutDirection(), this->rect(), rect);
        };
        painter.setPen(VbdMenu::tint(this, 0.85));
        painter.drawText(flip(rect().adjusted(8, 0, -28, 0)), Qt::AlignCenter, text());
        paintIcon(&painter,
                  QIcon::fromTheme(isChecked() ? QStringLiteral("go-up-symbolic") : QStringLiteral("go-down-symbolic")),
                  flip(QRect(width() - 24, 7, 16, 16)).topLeft(),
                  VbdMenu::tint(this, 0.7));
        paintRing(&painter, rect(), 6);
    }
};
}

Transfer::Transfer(KJob *job)
    : job(job)
{
    m_clock.start();
    // This makes a deep copy. The jobs of KIO go through their list with an iterator, and QList shares its data between
    // copies. With a usual copy the job would get new data at its next step, and the iterator would point to the old one
    const auto deepCopy = [](const QList<QUrl> &urls) {
        return QList<QUrl>(urls.cbegin(), urls.cend());
    };
    if (auto *copy = qobject_cast<KIO::CopyJob *>(job)) {
        sources = deepCopy(copy->srcUrls());
        destination = copy->destUrl();
        kind = copy->operationMode() == KIO::CopyJob::Link ? Link : copy->operationMode() == KIO::CopyJob::Copy ? Copy : Move;
        if (kind == Move && destination.scheme() == QLatin1String("trash")) {
            kind = Trash;
        }
    } else if (auto *file = qobject_cast<KIO::FileCopyJob *>(job)) {
        sources = {file->srcUrl()};
        destination = file->destUrl();
        kind = Copy;
    } else if (auto *remove = qobject_cast<KIO::DeleteJob *>(job)) {
        sources = deepCopy(remove->urls());
        kind = Delete;
    } else if (qobject_cast<KIO::EmptyTrashJob *>(job)) {
        kind = EmptyTrash;
    }
}

QString Transfer::title(bool now) const
{
    const int count = sources.size();
    const QString name = count ? fileName(sources.constFirst()) : QString();
    if (count == 1) {
        switch (kind) {
        case Copy:
            return now ? i18nc("@info %1 is a file", "Copying %1", name) : i18nc("@info %1 is a file", "Copied %1", name);
        case Move:
            return now ? i18nc("@info %1 is a file", "Moving %1", name) : i18nc("@info %1 is a file", "Moved %1", name);
        case Link:
            return now ? i18nc("@info %1 is a file", "Linking %1", name) : i18nc("@info %1 is a file", "Linked %1", name);
        case Trash:
            return now ? i18nc("@info %1 is a file", "Moving %1 to the trash", name) : i18nc("@info %1 is a file", "Moved %1 to the trash", name);
        case Delete:
            return now ? i18nc("@info %1 is a file", "Deleting %1", name) : i18nc("@info %1 is a file", "Deleted %1", name);
        default:
            break;
        }
    } else if (count > 1) {
        switch (kind) {
        case Copy:
            return now ? i18ncp("@info", "Copying %1 item", "Copying %1 items", count) : i18ncp("@info", "Copied %1 item", "Copied %1 items", count);
        case Move:
            return now ? i18ncp("@info", "Moving %1 item", "Moving %1 items", count) : i18ncp("@info", "Moved %1 item", "Moved %1 items", count);
        case Link:
            return now ? i18ncp("@info", "Linking %1 item", "Linking %1 items", count) : i18ncp("@info", "Linked %1 item", "Linked %1 items", count);
        case Trash:
            return now ? i18ncp("@info", "Moving %1 item to the trash", "Moving %1 items to the trash", count)
                       : i18ncp("@info", "Moved %1 item to the trash", "Moved %1 items to the trash", count);
        case Delete:
            return now ? i18ncp("@info", "Deleting %1 item", "Deleting %1 items", count) : i18ncp("@info", "Deleted %1 item", "Deleted %1 items", count);
        default:
            break;
        }
    }
    if (kind == EmptyTrash) {
        return now ? i18nc("@info", "Emptying the trash") : i18nc("@info", "The trash is empty");
    }
    return caption.isEmpty() ? i18nc("@info", "Working") : caption;
}

QString Transfer::verb() const
{
    switch (kind) {
    case Copy:
        return i18nc("@title:window", "Copying");
    case Move:
    case Trash:
        return i18nc("@title:window", "Moving");
    case Link:
        return i18nc("@title:window", "Linking");
    case Delete:
    case EmptyTrash:
        return i18nc("@title:window", "Deleting");
    default:
        return caption.isEmpty() ? i18nc("@title:window", "Working") : caption;
    }
}

QUrl Transfer::folder() const
{
    if (!destination.isValid() || m_folder.isValid()) {
        return m_folder;
    }
    // Find it out only once. The disk may be slow, and the answer may change: when a folder is copied under a new name, the
    // destination does not exist at first, and later it is a folder
    const bool isFolder = destination.isLocalFile() ? QFileInfo(destination.toLocalFile()).isDir() : qobject_cast<KIO::FileCopyJob *>(job.data()) == nullptr;
    m_folder = isFolder ? destination : parentFolder(destination);
    return m_folder;
}

bool Transfer::hasDestination() const
{
    return kind == Copy || kind == Move || kind == Link;
}

QString Transfer::route() const
{
    if (kind == Other) {
        return sourceText;
    }
    if (sources.isEmpty()) {
        return {};
    }
    // The results of a search can be from different folders
    const QUrl from = parentFolder(sources.constFirst());
    const bool together = std::all_of(sources.cbegin(), sources.cend(), [&from](const QUrl &url) {
        return parentFolder(url) == from;
    });
    if (!hasDestination()) {
        return together ? i18nc("@info the folder the files are taken from", "from %1", folderName(from)) : QString();
    }
    return together ? i18nc("@info the folders the files are copied from and to", "from %1 to %2", folderName(from), folderName(folder()))
                    : i18nc("@info the folder the files are copied to", "to %1", folderName(folder()));
}

QString Transfer::routeWithPaths() const
{
    if (kind == Other) {
        return destinationText.isEmpty() ? sourceText : sourceText + QLatin1Char('\n') + destinationText;
    }
    if (sources.isEmpty()) {
        return {};
    }
    const QString from = fullPath(parentFolder(sources.constFirst()));
    return destination.isValid() && kind != Trash ? from + QLatin1Char('\n') + fullPath(folder()) : from;
}

QString Transfer::counts() const
{
    const auto part = [this](KJob::Unit unit, const QString &one, const QString &of) {
        return total[unit] > 1 ? of : total[unit] == 1 ? one : QString();
    };
    const QLocale locale;
    const auto number = [&locale](qulonglong value) {
        return locale.toString(value);
    };
    QStringList parts{
        part(KJob::Items, i18nc("@info", "1 item"), i18nc("@info how many are done", "%1 of %2 items", number(done[KJob::Items]), number(total[KJob::Items]))),
        part(KJob::Files, i18nc("@info", "1 file"), i18nc("@info how many are done", "%1 of %2 files", number(done[KJob::Files]), number(total[KJob::Files]))),
        part(KJob::Directories,
             i18nc("@info", "1 folder"),
             i18nc("@info how many are done", "%1 of %2 folders", number(done[KJob::Directories]), number(total[KJob::Directories]))),
    };
    parts.removeAll(QString());
    return parts.join(QLatin1String(", "));
}

QString Transfer::amount() const
{
    QStringList parts;
    const qulonglong all = total[KJob::Bytes], ready = done[KJob::Bytes];
    if (finished) {
        if (!error.isEmpty()) {
            return error;
        }
        const qulonglong bytes = qMax(all, ready);
        return bytes ? i18nc("@info a size and a time", "%1 in %2", size(bytes), duration(elapsed)) : i18nc("@info", "Done in %1", duration(elapsed));
    }
    if (paused) {
        parts << i18nc("@info the copying is stopped for a while", "Paused");
    }
    if (all) {
        parts << i18nc("@info how much is copied", "%1 of %2", size(qMin(ready, all)), size(all));
    } else if (ready) {
        parts << size(ready);
    } else if (const QString text = counts(); !text.isEmpty()) {
        parts << text;
    }
    if (parts.isEmpty()) {
        return i18nc("@info", "Getting ready…");
    }
    const qulonglong pace = speed ? speed : ready ? 0 : reportedSpeed; // some jobs only report the speed, not the bytes
    if (!paused && pace) {
        parts << i18nc("@info speed", "%1/s", size(pace));
        if (all > ready && elapsed > 1500) {
            parts << timeLeft((all - ready) / pace);
        }
    } else if (!paused && all > ready && ready && m_samples.size() > 1 && m_samples.back().first - m_samples.front().first > 3000) {
        parts << i18nc("@info nothing has been copied for some seconds", "waiting for the disk or the network");
    }
    return parts.join(QStringLiteral(" · "));
}

QList<QUrl> Transfer::results() const
{
    QList<QUrl> urls;
    if (!hasDestination()) {
        return urls;
    }
    const QUrl target = folder();
    for (const QUrl &source : sources) {
        QUrl url = target == destination ? target.adjusted(QUrl::StripTrailingSlash) : destination;
        if (target == destination) {
            url.setPath(url.path() + QLatin1Char('/') + source.adjusted(QUrl::StripTrailingSlash).fileName());
        }
        if (!url.isLocalFile() || QFileInfo::exists(url.toLocalFile())) { // it is not there if it got another name
            urls << url;
        }
        if (urls.size() == 100) { // enough to select
            break;
        }
    }
    return urls;
}

void Transfer::measure()
{
    const qint64 passed = m_clock.restart();
    if (finished || paused) {
        return;
    }
    elapsed += passed;
    // The speed is an average of the last five seconds
    m_samples.emplace_back(elapsed, done[KJob::Bytes]);
    while (m_samples.size() > 2 && elapsed - m_samples.front().first > 5000) {
        m_samples.pop_front();
    }
    const qint64 time = elapsed - m_samples.front().first;
    const qulonglong before = m_samples.front().second;
    speed = time > 700 && done[KJob::Bytes] > before ? (done[KJob::Bytes] - before) * 1000 / time : 0;
}

void Transfer::forgetSpeed()
{
    m_clock.restart();
    m_samples.clear();
    speed = 0;
}

/** Shows one job in the window. */
class TransferCard : public Card
{
public:
    TransferCard(const std::shared_ptr<Transfer> &transfer, TransferWindow *window)
        : Card(window)
        , transfer(transfer)
        , m_window(window)
    {
        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(2, 12, 2, 12);
        outer->setSpacing(0);
        auto *layout = new QVBoxLayout;
        layout->setContentsMargins(12, 0, 12, 0);
        layout->setSpacing(0);
        outer->addLayout(layout);
        m_name = new Line(this);
        m_name->setFont(pixelFont(this, 13, QFont::DemiBold));
        layout->addWidget(m_name);
        m_route = new Line(this, Qt::ElideMiddle, 0.7);
        layout->addWidget(m_route);
        layout->addSpacing(10);
        m_bar = new Progress(this);
        layout->addWidget(m_bar);
        layout->addSpacing(8);
        m_amount = new Line(this, Qt::ElideRight, 0.7);
        m_amount->setFont(withEqualDigits(m_amount->font()));
        layout->addWidget(m_amount);

        addDetails(layout);
        auto *keep = new Toggle(this);
        keep->setChecked(transfer->keepOpen);
        QObject::connect(keep, &QAbstractButton::toggled, this, [this](bool on) {
            this->transfer->keepOpen = on;
        });
        m_keep = new Row(i18nc("@option", "Keep this window open when it is done"), {}, keep);
        outer->addSpacing(6);
        outer->addWidget(m_keep);
        outer->addSpacing(4);
        addButtons(outer);
        refresh();
    }

    void refresh()
    {
        const Transfer &t = *transfer;
        const bool ok = t.finished && t.error.isEmpty();
        m_name->setText(t.title(!ok));
        m_route->setText(t.route(), t.routeWithPaths());
        m_route->setVisible(!m_route->text().isEmpty());
        m_bar->setProgress(ok ? 100 : t.percent, t.paused || (t.finished && !ok));
        m_bar->setAccessibleName(t.title(!ok));
        m_amount->setText(t.amount());

        refreshDetails();
        refreshButtons();
    }

    const std::shared_ptr<Transfer> transfer;

private:
    /** The rows "Now", "From", "To" and so on. */
    void addDetails(QVBoxLayout *layout)
    {
        m_details = new QWidget(this);
        auto *details = new QVBoxLayout(m_details);
        details->setContentsMargins(0, 10, 0, 0);
        details->setSpacing(0);
        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(16);
        grid->setVerticalSpacing(4);
        grid->setColumnStretch(1, 1);
        const auto add = [this, grid](const QString &title) {
            auto *caption = new Line(m_details, Qt::ElideRight, 0.7);
            caption->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            caption->setText(title);
            auto *value = new Line(m_details);
            const int row = grid->rowCount();
            grid->addWidget(caption, row, 0);
            grid->addWidget(value, row, 1);
            return std::pair{caption, value};
        };
        m_current = add(i18nc("@label the file that is being copied now", "Now"));
        m_from = add(i18nc("@label the folder the files are taken from", "From"));
        m_to = add(i18nc("@label the folder the files are copied to", "To"));
        m_counts = add(i18nc("@label how many files are copied", "Done"));
        m_info = add(i18nc("@label a message of the job", "Note"));
        details->addLayout(grid);
        layout->addWidget(m_details);
    }

    void addButtons(QVBoxLayout *layout)
    {
        auto *buttons = new QHBoxLayout;
        buttons->setContentsMargins(4, 0, 12, 0); // so that the word "Details" begins where the text above does
        buttons->setSpacing(6);
        m_fold = new Fold(this);
        m_fold->setChecked(transfer->details);
        QObject::connect(m_fold, &QAbstractButton::toggled, this, [this](bool on) {
            transfer->details = on;
            m_details->setVisible(on);
            m_window->refresh();
        });
        buttons->addWidget(m_fold);
        const auto add = [this, buttons](const QString &text, auto slot) {
            auto *button = new Button(text, Button::Quiet, this);
            QObject::connect(button, &QAbstractButton::clicked, this, slot);
            buttons->addWidget(button);
            return button;
        };
        m_openFile = add(i18nc("@action:button", "Open file"), &TransferCard::openFile);
        m_openFolder = add(i18nc("@action:button", "Open folder"), &TransferCard::openFolder);
        buttons->addStretch(1);
        m_pause = add({}, [this] {
            Q_EMIT m_window->pauseRequested(transfer->job, !transfer->paused);
        });
        m_stop = add({}, [this] {
            transfer->keepOpen = false;
            if (!transfer->finished && transfer->job) {
                Q_EMIT m_window->stopRequested(transfer->job);
            } else {
                m_window->remove(transfer.get());
            }
        });
        layout->addLayout(buttons);
    }

    void refreshDetails()
    {
        const Transfer &t = *transfer;
        const auto show = [](const std::pair<Line *, Line *> &line, const QString &text, const QString &whole = {}) {
            line.second->setText(text, whole);
            line.first->setVisible(!text.isEmpty());
            line.second->setVisible(!text.isEmpty());
        };
        const QUrl now = t.finished || t.kind == Transfer::Other ? QUrl() : QUrl::fromUserInput(t.sourceText);
        show(m_current, now.isEmpty() ? QString() : fileName(now), t.sourceText);
        const QUrl from = t.sources.isEmpty() ? QUrl() : parentFolder(t.sources.constFirst());
        show(m_from, t.kind == Transfer::Other ? t.sourceText : from.isEmpty() ? QString() : shortPath(from), from.isEmpty() ? t.sourceText : fullPath(from));
        const QUrl to = t.hasDestination() ? t.folder() : QUrl();
        show(m_to, t.kind == Transfer::Other ? t.destinationText : to.isEmpty() ? QString() : shortPath(to), to.isEmpty() ? t.destinationText : fullPath(to));
        show(m_counts, t.counts());
        show(m_info, t.info);
        m_keep->setVisible(t.details && !t.finished);
        m_details->setVisible(t.details && !t.finished);
    }

    void refreshButtons()
    {
        const Transfer &t = *transfer;
        const KJob *job = t.job;
        m_fold->setVisible(!t.finished);
        const auto results = t.finished && t.error.isEmpty() && t.hasDestination() && t.sources.size() == 1 ? t.results() : QList<QUrl>();
        m_openFile->setVisible(!results.isEmpty());
        if (!results.isEmpty()) {
            m_openFile->setPlainText(QFileInfo(results.constFirst().toLocalFile()).isDir() ? i18nc("@action:button opens the copied folder itself", "Open")
                                                                                           : i18nc("@action:button", "Open file"));
        }
        m_openFolder->setVisible(t.hasDestination() && (t.finished || t.details));
        m_pause->setVisible(!t.finished && job && job->capabilities().testFlag(KJob::Suspendable));
        m_pause->setPlainText(t.paused ? i18nc("@action:button goes on with the copying", "Resume") : i18nc("@action:button", "Pause"));
        m_stop->setVisible(t.finished || (job && job->capabilities().testFlag(KJob::Killable)));
        m_stop->setPlainText(t.finished ? i18nc("@action:button", "Close") : i18nc("@action:button", "Cancel"));
        if (t.finished && !m_finishShown) {
            m_finishShown = true;
            m_stop->setFocus();
        }
    }

    void openFile()
    {
        const auto results = transfer->results();
        if (!results.isEmpty()) {
            auto *job = new KIO::OpenUrlJob(results.constFirst());
            job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, m_window->host()));
            job->start();
        }
    }

    void openFolder()
    {
        const auto results = transfer->finished ? transfer->results() : QList<QUrl>();
        const QList<QUrl> folder{transfer->folder()};
        auto *main = qobject_cast<DolphinMainWindow *>(m_window->host());
        if (!main) {
            Dolphin::openNewWindow(results.isEmpty() ? folder : results,
                                   m_window,
                                   results.isEmpty() ? Dolphin::OpenNewWindowFlag::None : Dolphin::OpenNewWindowFlag::Select);
        } else if (results.isEmpty()) {
            main->openDirectories(folder, false);
        } else {
            main->openFiles(results, false);
        }
        if (transfer->finished) {
            m_window->remove(transfer.get());
        }
    }

    TransferWindow *m_window;
    Line *m_name, *m_route, *m_amount;
    Progress *m_bar;
    QWidget *m_details;
    // The title and the value of each row
    std::pair<Line *, Line *> m_current, m_from, m_to, m_counts, m_info;
    Row *m_keep;
    Fold *m_fold;
    Button *m_openFile, *m_openFolder, *m_pause, *m_stop;
    bool m_finishShown = false; // m_stop is "Close" now and no longer "Cancel"
};

/** The small button in the corner of the main window. It takes the place of TransferWindow when the user hides that. */
class TransferPill : public PlainButton
{
public:
    explicit TransferPill(QWidget *host)
        : PlainButton(host)
    {
        setFixedHeight(26);
        setToolTip(i18nc("@info:tooltip", "Show how the work goes"));
    }

    void set(const QString &text, int percent)
    {
        m_percent = percent;
        setText(text);
        setFont(withEqualDigits(font()));
        resize(fontMetrics().horizontalAdvance(text) + 28, height());
        const QRect place(parentWidget()->width() - width() - 6, parentWidget()->height() - height() - 4, width(), height());
        move(QStyle::visualRect(layoutDirection(), parentWidget()->rect(), place).topLeft());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor base = palette().color(QPalette::Window);
        VbdMenu::plate(&painter,
                       rect(),
                       6,
                       isDark(this) ? base.lighter(underMouse() ? 190 : 150) : base.darker(underMouse() ? 110 : 103),
                       VbdMenu::tint(this, 0.18));
        painter.setPen(VbdMenu::tint(this, 1));
        painter.drawText(rect().adjusted(0, 0, 0, -2), Qt::AlignCenter, text());
        const QRect line(8, height() - 5, width() - 16, 2);
        VbdMenu::plate(&painter, line, 1, VbdMenu::tint(this, 0.15));
        if (m_percent > 0) {
            const QRect ready(line.x(), line.y(), line.width() * m_percent / 100, line.height());
            VbdMenu::plate(&painter,
                           QStyle::visualRect(layoutDirection(), rect(), ready),
                           1,
                           VbdMenu::styleColor("BorderFocus", palette().color(QPalette::Highlight)));
        }
        paintRing(&painter, rect(), 6);
    }

private:
    int m_percent = -1;
};

TransferWindow::TransferWindow(QWidget *host)
    : QWidget(nullptr, Qt::Dialog)
    , m_host(host)
{
    // This window has no parent, because the copying goes on after the main window is closed
    setAttribute(Qt::WA_ShowWithoutActivating);
    auto *layout = bareLayout<QVBoxLayout>(this);
    layout->setSizeConstraint(QLayout::SetFixedSize);

    auto *header = new Header(this);
    header->setFixedHeight(42);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(22, 0, 6, 0);
    m_title = new QLabel(header);
    m_title->setFont(withEqualDigits(pixelFont(this, 15, QFont::DemiBold)));
    headerLayout->addWidget(m_title, 1);
    if (hasOwnHeader()) {
        m_hide = new HideButton(header);
        m_hide->setAccessibleName(i18nc("@action:button puts the window away, the copying goes on", "Hide"));
        m_hide->setToolTip(i18nc("@info:tooltip", "Hide. The work goes on"));
        connect(m_hide, &QAbstractButton::clicked, this, &QWidget::close);
        headerLayout->addWidget(m_hide);
    }
    layout->addWidget(header);

    m_area = createScrollArea(this);
    m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_area->setFixedWidth(fittingWidth(host, Width));
    m_content = new QWidget;
    m_list = new QVBoxLayout(m_content);
    m_list->setContentsMargins(8, 0, 8, 8);
    m_list->setSpacing(6);
    m_list->setAlignment(Qt::AlignTop);
    m_area->setWidget(m_content);
    m_content->setAutoFillBackground(false);
    layout->addWidget(m_area);

    m_reveal.setSingleShot(true);
    connect(&m_reveal, &QTimer::timeout, this, &TransferWindow::reveal);
    if (host) {
        host->installEventFilter(this);
        connect(host, &QObject::destroyed, this, [this] {
            m_putAway = false;
            m_holds = 0; // the questions have been closed together with the main window
            if (!isEmpty()) {
                m_reveal.start(0);
            }
        });
    }
}

TransferWindow::~TransferWindow()
{
    delete m_pill;
}

QWidget *TransferWindow::host() const
{
    return m_host;
}

QWidget *TransferWindow::pill() const
{
    return m_pill;
}

bool TransferWindow::isEmpty() const
{
    return m_cards.isEmpty();
}

void TransferWindow::add(const std::shared_ptr<Transfer> &transfer)
{
    auto *card = new TransferCard(transfer, this);
    m_cards << card;
    m_list->addWidget(card);
    card->show(); // a hidden card would not count when fit() measures the layout
    refresh();
    reveal();
}

void TransferWindow::remove(const Transfer *transfer)
{
    const auto card = std::find_if(m_cards.begin(), m_cards.end(), [transfer](const TransferCard *card) {
        return card->transfer.get() == transfer;
    });
    if (card == m_cards.end()) {
        return;
    }
    (*card)->hide();
    (*card)->deleteLater(); // not at once: a click on one of its buttons may have brought us here
    m_list->removeWidget(*card);
    m_cards.erase(card);
    if (isEmpty()) {
        m_reveal.stop();
        hide();
        m_putAway = false;
        delete m_pill;
    } else {
        refresh();
    }
}

int TransferWindow::percent() const
{
    int sum = 0;
    for (const TransferCard *card : m_cards) {
        const Transfer &transfer = *card->transfer;
        if (!transfer.finished && transfer.percent < 0) {
            return -1;
        }
        sum += transfer.finished ? 100 : transfer.percent;
    }
    return m_cards.isEmpty() ? -1 : sum / m_cards.size();
}

void TransferWindow::refresh()
{
    if (isEmpty()) {
        return;
    }
    for (TransferCard *card : std::as_const(m_cards)) {
        card->refresh();
    }
    const auto all = [this](bool Transfer::*state) {
        return std::all_of(m_cards.cbegin(), m_cards.cend(), [state](const TransferCard *card) {
            return card->transfer.get()->*state || card->transfer->finished;
        });
    };
    const bool finished = all(&Transfer::finished), paused = all(&Transfer::paused);
    const bool failed = finished && std::any_of(m_cards.cbegin(), m_cards.cend(), [](const TransferCard *card) {
                            return !card->transfer->error.isEmpty();
                        });
    const int ready = percent();
    const QString state = failed ? i18nc("@title the copying has stopped because of an error", "Not finished")
        : finished               ? i18nc("@title the copying is over", "Done")
        : paused                 ? i18nc("@title the copying is stopped for a while", "Paused")
        : ready < 0              ? i18nc("@title the size of the work is not known yet", "Working…")
                                 : i18nc("@title", "%1% done", ready);
    if (m_title->text() != state) {
        m_title->setText(state);
    }
    const QString verb = m_cards.size() == 1 ? m_cards.constFirst()->transfer->verb()
                                             : i18ncp("@title:window copying, moving and so on", "%1 operation", "%1 operations", m_cards.size());
    const QString title = markedTitle(i18nc("@title:window what is done and how far it is", "%1: %2", verb, state));
    if (windowTitle() != title) {
        setWindowTitle(title);
    }
    fit();
    if (m_pill) {
        m_pill->set(i18nc("@action:button what is done and how far it is", "%1: %2", verb, state), ready);
    }
}

void TransferWindow::fit()
{
    m_content->layout()->activate();
    const QScreen *screen = m_host ? m_host->screen() : this->screen();
    const int limit = qMin(460, screen->availableGeometry().height() - 90);
    const int height = m_list->sizeHint().height();
    m_area->setFixedHeight(qMin(height, limit));
    // When there is a scroll bar it takes a part of the margin
    m_list->setContentsMargins(8, 0, height > limit ? 2 : 8, 8);
}

void TransferWindow::reveal()
{
    if (isEmpty() || isVisible() || m_holds > 0) {
        return;
    }
    if (m_putAway) {
        showPill();
        return;
    }
    // Showing the window now would cover a question or close an open menu, so try again a little later
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget()) {
        m_reveal.start(300);
        return;
    }
    winId();
    windowHandle()->setTransientParent(m_host ? m_host->windowHandle() : nullptr);
    const bool hostWasActive = m_host && m_host->isActiveWindow();
    refresh();
    show();
    if (hostWasActive) {
        m_giveBack.start();
    }
}

void TransferWindow::hold(bool on)
{
    m_holds = qMax(0, m_holds + (on ? 1 : -1));
    if (m_holds > 0) {
        m_reveal.stop();
        hide();
        if (m_pill) {
            m_pill->hide();
        }
    } else if (!isEmpty()) {
        // Not at once, because the next question may follow right away
        m_reveal.start(RevealDelay);
    }
}

void TransferWindow::showPill()
{
    if (!m_host) {
        return;
    }
    if (!m_pill) {
        m_pill = new TransferPill(m_host);
        connect(m_pill, &QAbstractButton::clicked, this, [this] {
            m_putAway = false;
            m_pill->deleteLater();
            m_pill->hide();
            m_pill = nullptr;
            reveal();
            activateWindow();
        });
    }
    refresh();
    m_pill->show();
    m_pill->raise();
}

void TransferWindow::closeEvent(QCloseEvent *event)
{
    const auto cards = m_cards;
    for (const TransferCard *card : cards) {
        if (card->transfer->finished) {
            remove(card->transfer.get());
        }
    }
    if (!isEmpty()) {
        if (!m_host) {
            // There is no main window for the small button, and something has to show that the work goes on
            event->ignore();
            showMinimized();
            return;
        }
        m_putAway = true;
        m_reveal.start(0);
    }
    QWidget::closeEvent(event);
}

bool TransferWindow::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_host && event->type() == QEvent::Resize && m_pill) {
        refresh();
    }
    return QWidget::eventFilter(object, event);
}

void TransferWindow::changeEvent(QEvent *event)
{
    // The compositor makes a new window active, but the user is still working in the list of files, so the main window has to
    // become active again. That is only possible after this window has become active. If a mouse button is pressed or some
    // time has passed, the user has chosen this window, and it stays active.
    if (event->type() == QEvent::ActivationChange && isActiveWindow() && m_host && m_giveBack.isValid()) {
        const bool byItself = m_giveBack.elapsed() < 1000 && QGuiApplication::mouseButtons() == Qt::NoButton;
        m_giveBack.invalidate();
        if (byItself) {
            QTimer::singleShot(0, m_host, [host = m_host] {
                host->activateWindow();
            });
        }
    }
    if (event->type() == QEvent::ApplicationPaletteChange) {
        m_content->update();
    }
    QWidget::changeEvent(event);
}

static QPointer<Tracker> s_tracker;

Tracker::Tracker(KJobTrackerInterface *plasma, QObject *parent)
    : KJobTrackerInterface(parent)
    , m_plasma(plasma)
{
    s_tracker = this;
    m_tick.setInterval(200);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        if (m_transfers.isEmpty()) { // the windows are refreshed for the last time
            m_tick.stop();
        }
        for (const auto &transfer : std::as_const(m_transfers)) {
            transfer->measure();
        }
        for (const auto &window : std::as_const(m_windows)) {
            if (window) {
                window->refresh();
            }
        }
    });
}

Tracker::~Tracker()
{
    delete m_inhibition;
    for (const auto &window : std::as_const(m_windows)) {
        delete window;
    }
}

Tracker *Tracker::self()
{
    return s_tracker;
}

QWidget *Tracker::hostOf(KJob *job)
{
    QWidget *widget = job ? KJobWidgets::window(job) : nullptr;
    if (!widget) {
        widget = QApplication::activeWindow();
    }
    while (widget && widget->parentWidget()) {
        widget = widget->parentWidget();
    }
    if (auto *window = qobject_cast<TransferWindow *>(widget)) {
        widget = window->host();
    }
    if (!widget || !widget->isVisible()) {
        const auto windows = QApplication::topLevelWidgets();
        for (QWidget *window : windows) {
            if (window->isVisible() && qobject_cast<DolphinMainWindow *>(window)) {
                return window;
            }
        }
        return nullptr;
    }
    return widget;
}

/** Asks Plasma whether it shows the progress of jobs itself, in the same way as KDynamicJobTracker does. */
bool Tracker::plasmaShowsJobs()
{
    if (!m_plasma) {
        return false;
    }
    if (m_plasmaState >= 0) {
        return m_plasmaState;
    }
    const QString service = QStringLiteral("org.kde.kuiserver"), path = QStringLiteral("/JobViewServer");
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return false;
    }
    if (!m_watching) {
        m_watching = true;
        auto *watcher = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &Tracker::forgetPlasma);
        bus.connect(service, path, service, QStringLiteral("requiresJobTrackerChanged"), this, SLOT(forgetPlasma()));
    }
    const QDBusMessage reply = bus.call(QDBusMessage::createMethodCall(service, path, service, QStringLiteral("requiresJobTracker")));
    m_plasmaState = reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty() && !reply.arguments().constFirst().toBool();
    return m_plasmaState;
}

void Tracker::forgetPlasma()
{
    m_plasmaState = -1;
}

void Tracker::registerJob(KJob *job)
{
    if (m_transfers.contains(job)) {
        return;
    }
    if (plasmaShowsJobs()) {
        m_plasma->registerJob(job);
        return;
    }
    m_transfers.insert(job, std::make_shared<Transfer>(job));
    KJobTrackerInterface::registerJob(job);
    if (!job->property("kio_no_inhibit_suspend").toBool()) { // keeps the computer from going to sleep
        if (!m_inhibition) {
            m_inhibition = new KInhibitionJobTracker;
        }
        m_inhibition->registerJob(job);
    }
    if (!m_tick.isActive()) {
        m_tick.start();
    }
    QTimer::singleShot(RevealDelay, job, [this, job] {
        present(job);
    });
}

void Tracker::present(KJob *job)
{
    const auto transfer = m_transfers.value(job);
    if (!transfer) {
        return;
    }
    // The job is almost done. Wait a little, so that the window does not appear only for a moment
    if (transfer->percent >= 70 && !transfer->paused && transfer->elapsed < 2000) {
        QTimer::singleShot(300, job, [this, job] {
            present(job);
        });
        return;
    }
    windowFor(hostOf(job))->add(transfer);
}

TransferWindow *Tracker::windowFor(QWidget *host)
{
    m_windows.removeAll(nullptr);
    for (const auto &window : std::as_const(m_windows)) {
        if (window->host() == host) {
            return window;
        }
    }
    auto *window = new TransferWindow(host);
    connect(window, &TransferWindow::stopRequested, this, [](KJob *job) {
        job->kill(KJob::EmitResult);
    });
    connect(window, &TransferWindow::pauseRequested, this, [](KJob *job, bool on) {
        if (job) {
            on ? job->suspend() : job->resume();
        }
    });
    for (int i = m_holds.value(host); i > 0; --i) {
        window->hold(true);
    }
    m_windows << window;
    return window;
}

void Tracker::hold(QWidget *host, bool on)
{
    int &count = m_holds[host];
    count += on ? 1 : -1;
    if (count <= 0) {
        m_holds.remove(host);
    }
    for (const auto &window : std::as_const(m_windows)) {
        if (window && window->host() == host) {
            window->hold(on);
        }
    }
    if (!on) {
        for (const auto &transfer : std::as_const(m_transfers)) {
            transfer->forgetSpeed();
        }
    }
}

void Tracker::unregisterJob(KJob *job)
{
    const auto transfer = m_transfers.take(job);
    if (!transfer) {
        return;
    }
    KJobTrackerInterface::unregisterJob(job);
    if (m_inhibition) {
        m_inhibition->unregisterJob(job);
    }
    transfer->measure();
    transfer->finished = true;
    if (job->error()) {
        transfer->error = job->error() == KJob::KilledJobError || job->error() == KIO::ERR_USER_CANCELED
            ? i18nc("@info the copying was stopped by the user", "Cancelled")
            : job->errorString().simplified();
    }
    for (const auto &window : std::as_const(m_windows)) {
        if (window) {
            if (!transfer->keepOpen) {
                window->remove(transfer.get());
            }
            window->refresh();
        }
    }
}

void Tracker::suspended(KJob *job)
{
    if (const auto transfer = m_transfers.value(job)) {
        transfer->measure();
        transfer->paused = true;
    }
}

void Tracker::resumed(KJob *job)
{
    if (const auto transfer = m_transfers.value(job)) {
        transfer->paused = false;
        transfer->forgetSpeed();
    }
}

void Tracker::description(KJob *job, const QString &title, const std::pair<QString, QString> &field1, const std::pair<QString, QString> &field2)
{
    if (const auto transfer = m_transfers.value(job)) {
        transfer->caption = title;
        transfer->sourceText = field1.second;
        transfer->destinationText = field2.second;
    }
}

void Tracker::infoMessage(KJob *job, const QString &message)
{
    if (const auto transfer = m_transfers.value(job)) {
        transfer->info = message;
    }
}

void Tracker::totalAmount(KJob *job, KJob::Unit unit, qulonglong amount)
{
    if (const auto transfer = m_transfers.value(job); transfer && unit < KJob::UnitsCount) {
        transfer->total[unit] = amount;
    }
}

void Tracker::processedAmount(KJob *job, KJob::Unit unit, qulonglong amount)
{
    if (const auto transfer = m_transfers.value(job); transfer && unit < KJob::UnitsCount) {
        transfer->done[unit] = amount;
    }
}

void Tracker::percent(KJob *job, unsigned long percent)
{
    if (const auto transfer = m_transfers.value(job)) {
        transfer->percent = qMin(100ul, percent);
    }
}

void Tracker::speed(KJob *job, unsigned long value)
{
    if (const auto transfer = m_transfers.value(job)) {
        transfer->reportedSpeed = value;
    }
}
}

#include "moc_vbdtransfers.cpp"
