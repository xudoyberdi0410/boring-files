/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: the window that shows how copying, moving and deleting goes, instead of KWidgetJobTracker.
// One window for all the work of one main window.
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

/** What is known about one job. Outlives the job when its card stays open. */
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

    /** \a now is false after the work is done: "Copied" instead of "Copying" */
    QString title(bool now) const;
    /** The same in one word, for the title of the window. */
    QString verb() const;
    /** "from Downloads to Documents" */
    QString route() const;
    QString routeWithPaths() const;
    /** "412 MB of 1.2 GB · 85 MB/s · 10 seconds left" */
    QString amount() const;
    /** "120 of 350 files, 3 of 10 folders" */
    QString counts() const;
    /** What the job has made, to open or to select it. */
    QList<QUrl> results() const;
    QUrl folder() const;
    void measure();
    void forgetSpeed();

    QPointer<KJob> job;
    Kind kind = Other;
    QList<QUrl> sources;
    QUrl destination;
    QString caption, sourceText, destinationText, info, error;
    std::array<qulonglong, 4> total{}, done{}; // KJob::Unit
    int percent = -1;
    qulonglong reportedSpeed = 0, speed = 0;
    bool paused = false, finished = false, keepOpen = false, details = false;
    qint64 elapsed = 0; // without the pauses

private:
    QElapsedTimer m_clock;
    mutable QUrl m_folder;
    std::deque<std::pair<qint64, qulonglong>> m_samples;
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

    /** The window steps aside while a question about the files waits for the answer. */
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
    void reveal();
    void fit();
    void showPill();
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
    QElapsedTimer m_giveBack; // since the window has appeared over the one a person works in
    int m_holds = 0;
    bool m_putAway = false; // by the user
};

class Tracker : public KJobTrackerInterface
{
    Q_OBJECT
public:
    /** \a plasma shows the jobs when a desktop shell is ready to do it */
    explicit Tracker(KJobTrackerInterface *plasma, QObject *parent = nullptr);
    ~Tracker() override;

    static Tracker *self();
    static QWidget *hostOf(KJob *job);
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
    void present(KJob *job);
    TransferWindow *windowFor(QWidget *host);

    KJobTrackerInterface *m_plasma;
    KInhibitionJobTracker *m_inhibition = nullptr;
    QHash<KJob *, std::shared_ptr<Transfer>> m_transfers;
    QList<QPointer<TransferWindow>> m_windows;
    QHash<QWidget *, int> m_holds;
    QTimer m_tick;
    int m_plasmaState = -1; // not asked yet
    bool m_watching = false;
};
}
