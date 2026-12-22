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

namespace VbdSettings
{
class LineButton;
class Row;
class Toggle;
}

/**
 * VBD: the "Open with" window instead of KOpenWithDialog. The apps for this type of file come first,
 * then all the others by name. A command, the terminal and Discover are under "More options".
 */
class VbdOpenWithDialog : public QDialog
{
    Q_OBJECT

public:
    /** \a mimeType may be empty, then it is taken from the files. */
    VbdOpenWithDialog(const QList<QUrl> &urls, const QString &mimeType, QWidget *parent = nullptr);
    ~VbdOpenWithDialog() override;

    /** What has been chosen, after the window was accepted. */
    KService::Ptr service() const;

    void accept() override;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class VbdOpenWithTest;

    QWidget *createOptions();
    void fill();
    void addApps(const QString &title, const KService::List &apps);
    void step(int by);
    void slotCurrentChanged();
    void updateButton();
    KService::Ptr currentApp() const;
    QString command() const;

    KService::List m_suggested, m_others;
    QString m_mimeType;
    QString m_extension; // of a file of no known type: a type is made for it when the choice is to be remembered
    KService::Ptr m_service;
    bool m_terminalTouched = false;

    QLineEdit *m_search;
    QListWidget *m_list;
    QWidget *m_nothing;
    VbdSettings::Toggle *m_remember = nullptr;
    VbdSettings::LineButton *m_more = nullptr;
    QWidget *m_options = nullptr;
    KHistoryComboBox *m_command = nullptr;
    KUrlRequester *m_requester = nullptr;
    VbdSettings::Toggle *m_terminal = nullptr;
    VbdSettings::Toggle *m_keepOpen = nullptr;
    VbdSettings::Row *m_keepOpenRow = nullptr;
    QPushButton *m_open;
};

/** Shows the window above whenever KIO asks for an app: "Other Application…", a file nothing opens, a link. */
class VbdOpenWithHandler : public KIO::OpenWithHandlerInterface
{
    Q_OBJECT

public:
    using KIO::OpenWithHandlerInterface::OpenWithHandlerInterface;

    void promptUserForApplication(KJob *job, const QList<QUrl> &urls, const QString &mimeType) override;

    /**
     * Every delegate made by KIO::createDefaultJobUiDelegate() gets this handler. The factory that is set at
     * the moment keeps making the delegates, so another factory of ours has to be set before this call.
     */
    static void install();
};

#endif
