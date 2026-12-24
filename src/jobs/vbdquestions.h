/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: the questions that KIO asks while it works with files: what to do when a name is taken or when something goes wrong,
// and whether to delete.
#include "vbdjobparts.h"

#include <KIO/WidgetsAskUserActionHandler>

#include <KService>

#include <QDialog>
#include <QPointer>

#include <functional>

class QAbstractButton;
class QLabel;
class QLineEdit;
class QHBoxLayout;
class QVBoxLayout;
class VbdJobsTest;

namespace VbdJobs
{
/** Makes the whole program use our windows instead of those of KIO. */
void install();

/**
 * A window with a question about files.
 *
 * It calls answered() exactly once, also when it is destroyed without an answer, because the job waits for it.
 */
class Question : public QDialog
{
    Q_OBJECT
public:
    /** The window closes when \a job ends before the answer. */
    Question(QWidget *host, KJob *job, const QString &windowTitle, int width);
    ~Question() override;

    /** Gets the result of the dialog. */
    std::function<void(int)> answered;

    void done(int result) override;

protected:
    /** \a name takes the place of "%1" in \a before. The tooltip shows \a url. */
    void setTitle(const QString &before, const QString &name = {}, const QUrl &url = {});
    void addText(const QString &text, bool strong = false);
    /** Adds a button after the others. \a action has to call done() or reject(). */
    Button *addButton(const QString &text, Button::Tone tone, std::function<void()> action);
    /** Shows the window. If \a focus is a button, Enter presses it. */
    void present(QWidget *focus);

    QWidget *m_host; // the window that the question stands above
    int m_width;
    QVBoxLayout *m_body;
    QVBoxLayout *m_rows; // for a Row. It has margins of its own, so this layout is wider than m_body
    QHBoxLayout *m_foot; // the buttons
    QLabel *m_title;

private:
    bool m_waiting = true; // answered() has not been called yet
    bool m_holding = false; // the window with the progress is hidden, see Tracker::hold()
};

/** Two files with one name: the source comes from somewhere else, the destination is already there. */
struct Conflict {
    struct Side {
        QUrl url;
        KIO::filesize_t size = KIO::filesize_t(-1);
        QDateTime modified;
    };
    Side source, destination;
    KIO::RenameDialog_Options options;
};

/** Asks what to do when there already is a file with this name. */
class ConflictDialog : public Question
{
    Q_OBJECT
public:
    ConflictDialog(QWidget *host, KJob *job, const Conflict &conflict);
    /** Where the file goes if both are kept. */
    QUrl newUrl() const;

private:
    friend class ::VbdJobsTest;
    void showTitle();
    void addComparison();
    void addCompareButton(const KService::Ptr &program);
    void addNameField();
    QWidget *addButtons();
    /** Closes the window with \a one, or with \a all if the answer is meant for all files. */
    void answer(KIO::RenameDialog_Result one, KIO::RenameDialog_Result all);
    /** Shows and enables the controls that make sense for the name and the choice "for all". */
    void updateControls();
    bool forAll() const;

    const Conflict m_conflict;
    // What the options of KIO say
    const bool m_many;
    const bool m_itself; // the source and the destination are the same file
    const bool m_canResume;
    const bool m_canOverwrite;
    const bool m_canRename;
    const bool m_toFolder; // the destination is a folder
    const bool m_isMove;

    QLineEdit *m_name = nullptr;
    QLabel *m_nameHint = nullptr;
    QUrl m_suggested; // a free name
    QAbstractButton *m_all = nullptr;
    Button *m_keepBoth = nullptr;
    Button *m_older = nullptr;
    Button *m_compare = nullptr;
};

/** Tells about an error with one file and asks whether to go on. */
class SkipDialog : public Question
{
    Q_OBJECT
public:
    SkipDialog(QWidget *host, KJob *job, KIO::SkipDialog_Options options, const QString &error);
};

/** Asks before files are moved to the trash or deleted. */
class DeleteDialog : public Question
{
    Q_OBJECT
public:
    using Type = KIO::AskUserActionInterface::DeletionType;
    /** \a canBeSilenced adds the switch "Do not ask again". */
    DeleteDialog(QWidget *host, const QList<QUrl> &urls, Type type, bool canBeSilenced);
    bool dontAskAgain() const;

private:
    void addFile(const QUrl &url);
    void addFiles(const QList<QUrl> &urls);

    QAbstractButton *m_silence = nullptr;
};

/** KIO calls it when it has a question. Each question opens one of the windows above. */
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
