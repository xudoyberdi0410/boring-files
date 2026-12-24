/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: the window that shows the progress of copying, moving and deleting. It replaces the one of KWidgetJobTracker.
// Each main window has one such window for all its jobs.
#include <KJobTrackerInterface>

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QWidget>

#include <array>
#include <deque>
#include <memory>

class KInhibitionJobTracker;
class QAbstractButton;
class QLabel;
class QScrollArea;
class QVBoxLayout;

class VbdJobsTest;

namespace VbdJobs
{
class TransferCard;
class TransferPill;

/** What is known about one job. It exists longer than the job if its card stays open. */
struct Transfer {
    enum Kind {
        Copy,
        Move,
        Link,
        Trash,
        Delete,
        EmptyTrash,
        Other,
    };

    explicit Transfer(KJob *job);

    /** "Copying report.pdf", or "Copied report.pdf" when \a now is false. */
    QString title(bool now) const;
    /** The same in one word, for the title of the window. */
    QString verb() const;
    /** "from Downloads to Documents" */
    QString route() const;
    /** The full paths, for the tooltip. */
    QString routeWithPaths() const;
    /** "412 MB of 1.2 GB · 85 MB/s · 10 seconds left", or how it has ended. */
    QString amount() const;
    /** "120 of 350 files, 3 of 10 folders" */
    QString counts() const;
    /** What the job has made, to open or to select it. */
    QList<QUrl> results() const;
    /** Whether the files go to a folder. The trash does not count. */
    bool hasDestination() const;
    /** The folder that the files go to. */
    QUrl folder() const;
    /** Updates the time and the speed. It has to be called often. */
    void measure();
    /** Starts to measure the speed anew, after the job has been waiting. */
    void forgetSpeed();

    QPointer<KJob> job;
    Kind kind = Other;
    QList<QUrl> sources;
    QUrl destination;
    // What the job says about itself
    QString caption;
    QString sourceText;
    QString destinationText;
    QString info;
    QString error;
    // The index is a KJob::Unit
    std::array<qulonglong, 4> total{};
    std::array<qulonglong, 4> done{};
    int percent = -1; // not known yet
    qulonglong reportedSpeed = 0; // by the job
    qulonglong speed = 0; // measured by us
    qint64 elapsed = 0; // ms, without the pauses
    bool paused = false;
    bool finished = false;
    // What the user has set in the card
    bool keepOpen = false;
    bool details = false;

private:
    QElapsedTimer m_clock; // since the last measure()
    mutable QUrl m_folder; // see folder()
    std::deque<std::pair<qint64, qulonglong>> m_samples; // the elapsed time and the bytes that were done then
};

class TransferWindow : public QWidget
{
    Q_OBJECT
public:
    explicit TransferWindow(QWidget *host);
    ~TransferWindow() override;

    void add(const std::shared_ptr<Transfer> &transfer);
    void remove(const Transfer *transfer);
    void refresh();
    bool isEmpty() const;
    QWidget *pill() const;
    QWidget *host() const;

    /** Hides the window while a question about the files is open. */
    void hold(bool on);

Q_SIGNALS:
    void stopRequested(KJob *job);
    void pauseRequested(KJob *job, bool on);

protected:
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    friend class ::VbdJobsTest;
    /** Shows the window, or the small button if the user has hidden the window. */
    void reveal();
    /** Makes the window as high as its cards, up to a limit. */
    void fit();
    void showPill();
    /** Of all jobs together, -1 if it is not known. */
    int percent() const;

    QPointer<QWidget> m_host;
    QList<TransferCard *> m_cards;
    QPointer<TransferPill> m_pill;
    QLabel *m_title;
    QAbstractButton *m_hide = nullptr;
    QScrollArea *m_area;
    QWidget *m_content;
    QVBoxLayout *m_list;
    QTimer m_reveal;
    QElapsedTimer m_giveBack; // runs since the window has appeared while the main one was active, see changeEvent()
    int m_holds = 0; // the number of open questions
    bool m_putAway = false; // hidden by the user
};

/** KIO tells it about every job. It gives the job to Plasma or shows it in a TransferWindow. */
class Tracker : public KJobTrackerInterface
{
    Q_OBJECT
public:
    /** \a plasma shows the jobs if the desktop can do it. */
    explicit Tracker(KJobTrackerInterface *plasma, QObject *parent = nullptr);
    ~Tracker() override;

    static Tracker *self();
    /** The main window that \a job belongs to. */
    static QWidget *hostOf(KJob *job);
    /** Hides the progress for \a host while a question is open. Each call with true needs one with false. */
    void hold(QWidget *host, bool on);

public Q_SLOTS:
    void registerJob(KJob *job) override;
    void unregisterJob(KJob *job) override;

protected Q_SLOTS:
    void suspended(KJob *job) override;
    void resumed(KJob *job) override;
    void description(KJob *job, const QString &title, const std::pair<QString, QString> &field1, const std::pair<QString, QString> &field2) override;
    void infoMessage(KJob *job, const QString &message) override;
    void totalAmount(KJob *job, KJob::Unit unit, qulonglong amount) override;
    void processedAmount(KJob *job, KJob::Unit unit, qulonglong amount) override;
    void percent(KJob *job, unsigned long percent) override;
    void speed(KJob *job, unsigned long value) override;

private Q_SLOTS:
    void forgetPlasma();

private:
    friend class ::VbdJobsTest;
    bool plasmaShowsJobs();
    /** Shows \a job in a window if it is still running. */
    void present(KJob *job);
    TransferWindow *windowFor(QWidget *host);

    KJobTrackerInterface *m_plasma;
    KInhibitionJobTracker *m_inhibition = nullptr;
    QHash<KJob *, std::shared_ptr<Transfer>> m_transfers;
    QList<QPointer<TransferWindow>> m_windows;
    QHash<QWidget *, int> m_holds; // the number of open questions for each main window
    QTimer m_tick; // refreshes the windows
    int m_plasmaState = -1; // the answer of Plasma, -1 if it has not been asked yet
    bool m_watching = false; // whether forgetPlasma() is called when the answer may have changed
};
}
