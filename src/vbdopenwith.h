/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDOPENWITH_H
#define VBDOPENWITH_H

#include <KIO/OpenWithHandlerInterface>
#include <KService>

#include <QDialog>
#include <QUrl>

class KHistoryComboBox;
class KUrlRequester;
class QLineEdit;
class QListWidget;
class QPushButton;
class QVBoxLayout;

namespace VbdSettings
{
class Row;
class Toggle;
}

/**
 * VBD: the window "Open With", replaces KOpenWithDialog.
 *
 * The apps for this type of file come first, then all the others by name. Under "More options" the user can enter a command,
 * run it in a terminal or look for more apps in Discover.
 */
class VbdOpenWithDialog : public QDialog
{
    Q_OBJECT

public:
    /** If \a mimeType is empty it is found out from the files. Without \a urls the window only sets the app for the type. */
    VbdOpenWithDialog(const QList<QUrl> &urls, const QString &mimeType, QWidget *parent = nullptr);
    ~VbdOpenWithDialog() override;

    /** The app that was chosen. It is null if the user has entered a command. */
    KService::Ptr service() const;

    void accept() override;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class VbdOpenWithTest;

    void findType(const QList<QUrl> &urls);
    void findApps();
    void addHeader(QVBoxLayout *layout, const QList<QUrl> &urls);
    void addList(QVBoxLayout *layout);
    void addRows(QVBoxLayout *layout, bool onlyChoose);
    /** What is under "More options". Returns null if there is nothing to show. */
    QWidget *createOptions();
    /** Shows all apps or those that fit the search. */
    void fill();
    int rowToSelect(const KService::Ptr &previous) const;
    void addApps(const QString &title, const KService::List &apps);
    /** Moves the selection by \a by apps, up if it is negative. */
    void step(int by);
    void slotCurrentChanged();
    void updateButton();
    KService::Ptr currentApp() const;
    /** The command that the user has entered, empty if an app is selected. */
    QString command() const;

    KService::List m_suggested; // the apps for this type
    KService::List m_others;
    QString m_mimeType;
    QString m_extension; // only for a file of an unknown type, see createType()
    KService::Ptr m_service;
    bool m_terminalTouched = false; // the user has decided about the terminal, so the app must not change it

    QLineEdit *m_search;
    QListWidget *m_list;
    QWidget *m_nothing;
    VbdSettings::Toggle *m_remember = nullptr;
    KHistoryComboBox *m_command = nullptr;
    KUrlRequester *m_requester = nullptr;
    VbdSettings::Toggle *m_terminal = nullptr;
    VbdSettings::Toggle *m_keepOpen = nullptr;
    VbdSettings::Row *m_keepOpenRow = nullptr;
    QPushButton *m_open;
};

/** Shows the window above when KIO needs an app, for example for "Other Application…" or for a file that no app can open. */
class VbdOpenWithHandler : public KIO::OpenWithHandlerInterface
{
    Q_OBJECT

public:
    using KIO::OpenWithHandlerInterface::OpenWithHandlerInterface;

    void promptUserForApplication(KJob *job, const QList<QUrl> &urls, const QString &mimeType) override;

    /**
     * Gives this handler to every delegate that KIO::createDefaultJobUiDelegate() creates.
     *
     * The current factory still creates the delegates, so a factory of our own has to be set before this call.
     */
    static void install();
};

#endif
