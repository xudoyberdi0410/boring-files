/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: the window "Properties". It is the KPropertiesDialog of KIO with new contents, so whoever opens
// one (Dolphin, the places panel, the menu "Create new", another program over D-Bus) gets this window.
#include <KFileItem>

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QWidget>

#include <functional>
#include <memory>

class KPropertiesDialog;
class KPropertiesDialogPlugin;
class KPageWidgetItem;
class QAbstractButton;
class QApplication;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDialog;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;
namespace KIO
{
class DirectorySizeJob;
}
namespace VbdSettings
{
class NavButton;
class FootButton;
}

/**
 * Fills a KPropertiesDialog with our rows.
 *
 * The pages of KIO and of its plugins stay in the dialog, but they are invisible. They read, check and save, and our rows
 * show or change their controls. In the code a "source" is such a control. A page is shown as it is when we do not know it
 * or when a newer KIO has changed it.
 */
class VbdProperties : public QWidget
{
    Q_OBJECT

public:
    /** From now on every KPropertiesDialog of the program looks like this. */
    static void install(QApplication *app);

    /** Gives our look to \a dialog if it is one of the smaller windows that KIO opens from this one. */
    static void dressChild(QObject *dialog);

    explicit VbdProperties(KPropertiesDialog *dialog);
    ~VbdProperties() override;

    /** Whether there are changes that are not saved yet. */
    bool isModified() const;
    void save();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private Q_SLOTS:
    void checkSaving();

private:
    friend class VbdPropertiesTest;

    struct Section {
        QString id; // empty for a page of a plugin
        VbdSettings::NavButton *button;
        QScrollArea *area;
        QVBoxLayout *layout;
        KPageWidgetItem *raw = nullptr; // the page of KIO that is shown here as it is, see addRaw()
    };

    /** The controls of the page "Permissions". They have no object names, readAccess() finds them by their places. */
    struct Access {
        QComboBox *who[3] = {}; // the owner, the group, everyone else
        QCheckBox *extra = nullptr; // the right to run a file, or the sticky bit of a folder
        QCheckBox *recursive = nullptr;
        QPushButton *advanced = nullptr;
        // Each is a label, a field or a list
        QWidget *user = nullptr;
        QWidget *group = nullptr;
    };

    /** What the bar at the bottom says. */
    enum class Bar {
        Hidden,
        Edited, // there is something to save
        AskRecursive, // whether to change everything inside the folder
        AskClose, // whether to save before closing
        Saving
    };

    void connectPlugins();
    /** Finds out what the items are and how to call them in the header. */
    void readItems();
    QString nameOfItem() const;
    void addHeader(QVBoxLayout *layout);
    void addBar(QVBoxLayout *layout);
    void showFirstSection();

    void addPages();
    Section &addSection(const QString &id, const QString &title, const QString &iconName);
    /** Shows a page that we do not know as it is. */
    void addRaw(KPageWidgetItem *item, const QString &title, const QString &iconName);
    /** Shows the pages that have been added since, hides those that are gone. */
    void syncRaw();

    // The page "General" is made of these. \a page is the page of KIO
    void fillGeneral(QWidget *page);
    void connectName(QWidget *page);
    void connectIcon(QWidget *page);
    void addTypeRows(QVBoxLayout *layout, QWidget *page);
    void addLocationRow(QVBoxLayout *layout);
    void addLinkTargetRow(QVBoxLayout *layout, QWidget *page);
    void addOpenWithRow(QVBoxLayout *layout, QWidget *page);
    void addSizeRows(QVBoxLayout *layout, QWidget *page);
    void addDateRows(QVBoxLayout *layout);
    void addExtraRows(QVBoxLayout *layout);
    void fillSize(QVBoxLayout *layout);
    void fillDisk(QVBoxLayout *layout);
    void fillOpenWith();

    /** Finds the controls for m_access. Returns false if \a page looks different from what we know. */
    bool readAccess(QWidget *page);
    void fillAccess();
    /** Creates the rows of the page "Access" anew, at the start and after the detailed access has been changed. */
    void fillAccessRows();
    void addAccessHint(QVBoxLayout *layout, bool onlyLinks, bool detailed);
    void addAccessChoices(QVBoxLayout *layout);
    void addExtraToggle(QVBoxLayout *layout);
    void addOwnerRows(QVBoxLayout *layout);
    void addRecursiveToggle(QVBoxLayout *layout);

    void fillChecksums(QWidget *page);
    void updateChecksumColor();
    void fillApplication(QWidget *page);
    void fillLink(QWidget *page);

    void countSize();
    /** Shows what m_sizeJob has counted. When it is not \a finished the size is a part of the real one. */
    void showSize(bool finished);
    /** The size when there are no folders, so that nothing has to be counted. */
    void showFileSize();
    void setSizeButton(const QString &text);
    void showSubtitle();
    void loadPicture();
    /** Saves \a icon for a folder at once, for a .desktop file together with the other changes. */
    void changeIcon(const QString &icon);
    void setFolderIcon(const QString &icon);
    void showIcon(const QString &icon);

    /** Whether the choices for the owner, the group and everyone else are all "No access". Always false when a folder is among the items. */
    bool nobodyMayView() const;
    /** Everything that is set on the page "Access". It is only made to be compared with m_oldAccess. */
    QString accessState() const;
    /** The access in words, for the question before changing everything inside. */
    QString accessSummary() const;
    bool willRecurse() const;
    void setBar(Bar bar);
    void updateBar();
    /** Lets KIO save, without a question. save() asks first if it has to. */
    void apply();
    /** Whether KIO should change the access now and has not started yet. */
    bool isAccessPending() const;
    void finishSaving();
    /** Lets the user change something and try again, after saving has failed. */
    void stopSaving();
    /** Whether the window may close now. If not, the bar asks about the changes. */
    bool askClose();
    void dressAccessDialog(QDialog *dialog);
    void dressProgramDialog(QDialog *dialog);
    void clearOldHover(const QPointF &pointer);

    KPropertiesDialog *const m_dialog;
    const KFileItemList m_items;
    const bool m_isNew; // the file is about to be created from a template, with "Create New"
    KPropertiesDialogPlugin *m_filePlugin = nullptr; // of the page "General"
    KPropertiesDialogPlugin *m_accessPlugin = nullptr; // of the page "Permissions"
    QSet<const KPropertiesDialogPlugin *> m_touched; // these have reported a change

    // the list of pages
    QWidget *m_navCard = nullptr;
    QButtonGroup *m_nav;
    QVBoxLayout *m_navLayout;
    QStackedWidget *m_stack;
    QList<Section> m_sections;

    // the header
    QAbstractButton *m_icon = nullptr;
    QLabel *m_subtitle = nullptr;
    class NameField;
    NameField *m_name = nullptr;
    QString m_oldName;
    QString m_summary; // for example the type, the subtitle consists of it and the size
    QString m_sizeText;

    // general
    bool m_hasFolders = false; // links to folders do not count
    bool m_isBroken = false; // a link without its target
    QLineEdit *m_sourceName = nullptr; // null when the name cannot be changed
    QWidget *m_sourceIcon = nullptr;
    bool m_iconChanged = false;
    QLineEdit *m_linkTarget = nullptr;
    QString m_oldLinkTarget;
    QComboBox *m_openWith = nullptr;
    QPushButton *m_fileType = nullptr; // opens the settings of the type
    QPointer<KIO::DirectorySizeJob> m_sizeJob;
    std::function<void(const QString &size, const QString &note, const QString &content)> m_writeSize;
    VbdSettings::FootButton *m_sizeButton = nullptr; // starts and stops the counting
    QHBoxLayout *m_sizeLine = nullptr; // with m_sizeButton

    // checksums
    QLineEdit *m_checksum = nullptr;
    QLabel *m_checksumResult = nullptr;

    // access
    Access m_access;
    QString m_oldAccess;
    bool m_advancedChanged = false;
    class AccessWatch;
    std::unique_ptr<AccessWatch> m_watch; // only while KIO may start to change the access
    bool m_accessStarted = false; // KIO has started to change the access
    QWidget *m_accessRows = nullptr;

    // the bar at the bottom
    QWidget *m_bar = nullptr;
    QLabel *m_barText = nullptr;
    VbdSettings::FootButton *m_barBack = nullptr;
    QPushButton *m_barSave = nullptr;
    QAbstractButton *m_barDanger = nullptr;
    Bar m_barState = Bar::Hidden;
    bool m_closing = false; // the user has decided not to save
    QUrl m_savedUrl; // before the last try to save
};
