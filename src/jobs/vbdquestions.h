/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: the questions KIO asks about files: a name that is taken, an error in the middle, deleting.
#include <KIO/WidgetsAskUserActionHandler>

#include <QDialog>
#include <QPointer>

#include <functional>

class QAbstractButton;
class QLabel;
class QLineEdit;
class QVBoxLayout;
class QHBoxLayout;
class VbdJobsTest;

namespace VbdJobs
{
class Button;

/** Replaces the windows of KIO in the whole program. */
void install();

/** Calls answered() exactly once, also when the window is destroyed: the job waits for it. */
class Question : public QDialog
{
    Q_OBJECT
public:
    Question(QWidget *host, KJob *job, const QString &windowTitle, int width);
    ~Question() override;

    std::function<void(int)> answered;

    void done(int result) override;

protected:
    void setTitle(const QString &before, const QString &name = {}, const QUrl &url = {});
    void addText(const QString &text, bool strong = false);
    /** The result of the dialog when the button is pressed. */
    Button *addButton(const QString &text, int tone, std::function<void()> action);
    void present(QWidget *focus);

    QWidget *m_host;
    int m_width;
    QVBoxLayout *m_body, *m_rows; // the rows are wider by their own margins
    QHBoxLayout *m_foot;
    QLabel *m_title;

private:
    bool m_waiting = true, m_holding = false;
};

/** What stands in the way and what comes instead of it. */
struct Conflict {
    struct Side {
        QUrl url;
        KIO::filesize_t size = KIO::filesize_t(-1);
        QDateTime modified;
    };
    Side source, destination;
    KIO::RenameDialog_Options options;
};

class ConflictDialog : public Question
{
    Q_OBJECT
public:
    ConflictDialog(QWidget *host, KJob *job, const Conflict &conflict);
    QUrl newUrl() const;

private:
    friend class ::VbdJobsTest;
    void answer(KIO::RenameDialog_Result one, KIO::RenameDialog_Result all);
    void sync();
    bool forAll() const;

    const Conflict m_conflict;
    QLineEdit *m_name = nullptr;
    QAbstractButton *m_all = nullptr;
    Button *m_keepBoth = nullptr, *m_older = nullptr;
    QWidget *m_nameLine = nullptr;
    QLabel *m_nameHint = nullptr;
    QUrl m_suggested;
};

class SkipDialog : public Question
{
    Q_OBJECT
public:
    SkipDialog(QWidget *host, KJob *job, KIO::SkipDialog_Options options, const QString &error);
};

class DeleteDialog : public Question
{
    Q_OBJECT
public:
    using Type = KIO::AskUserActionInterface::DeletionType;
    DeleteDialog(QWidget *host, const QList<QUrl> &urls, Type type, bool canBeSilenced);
    bool dontAskAgain() const;

private:
    QAbstractButton *m_silence = nullptr;
};

class AskHandler : public KIO::WidgetsAskUserActionHandler
{
    Q_OBJECT
public:
    using WidgetsAskUserActionHandler::WidgetsAskUserActionHandler;

    void askUserRename(KJob *job,
                       const QString &title,
                       const QUrl &src,
                       const QUrl &dest,
                       KIO::RenameDialog_Options options,
                       KIO::filesize_t sizeSrc,
                       KIO::filesize_t sizeDest,
                       const QDateTime &ctimeSrc,
                       const QDateTime &ctimeDest,
                       const QDateTime &mtimeSrc,
                       const QDateTime &mtimeDest) override;
    void askUserSkip(KJob *job, KIO::SkipDialog_Options options, const QString &errorText) override;
    void askUserDelete(const QList<QUrl> &urls, DeletionType deletionType, ConfirmationType confirmationType, QWidget *parent) override;
};
}
