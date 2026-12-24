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
 * The pages of KIO and of its plugins stay in the dialog, but invisible: they read, check and save, and the rows
 * shown here lead to their controls. A page that is not known, or has changed since, is shown as it is.
 */
class VbdProperties : public QWidget
{
    Q_OBJECT

public:
    /** From now on every KPropertiesDialog of the program looks like this. */
    static void install(QApplication *app);

    /** The smaller windows that KIO opens from this one. */
    static void dressChild(QObject *dialog);

    explicit VbdProperties(KPropertiesDialog *dialog);
    ~VbdProperties() override;

    /** What the user has changed and not saved yet. */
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
        KPageWidgetItem *raw = nullptr; // the page is shown as it is
    };

    /** The controls of the page "Permissions", they have no names. */
    struct Access {
        QComboBox *who[3] = {};
        QCheckBox *extra = nullptr; // may be run as a program, or: only the owner deletes
        QCheckBox *recursive = nullptr;
        QPushButton *advanced = nullptr;
        QWidget *user = nullptr, *group = nullptr; // a label, a field or a list
    };

    enum class Bar {
        Hidden,
        Edited,
        AskRecursive,
        AskClose,
        Saving
    };

    void addPages();
    void addHeader(QVBoxLayout *layout);
    void addBar(QVBoxLayout *layout);
    Section &section(const QString &id, const QString &title, const QString &iconName);
    void addRaw(KPageWidgetItem *item, const QString &title, const QString &iconName);
    void syncRaw();

    void fillGeneral(QWidget *page);
    void fillSize(QVBoxLayout *layout);
    void fillDisk(QVBoxLayout *layout);
    void fillOpenWith();
    bool readAccess(QWidget *page);
    void fillAccess(QWidget *page);
    void fillAccessRows();
    void fillChecksums(QWidget *page);
    void fillApplication(QWidget *page);
    void fillLink(QWidget *page);

    void countSize();
    void showSize(bool finished);
    void showSubtitle();
    void loadPicture();
    void changeIcon(const QString &icon);
    void setFolderIcon(const QString &icon);

    /** Whether the choices for the owner, the group and everyone else are all "No access". Always false when a folder is among the items. */
    bool nobodyMayView() const;
    QString accessState() const;
    QString accessSummary() const;
    bool willRecurse() const;
    void setBar(Bar bar);
    void updateBar();
    void apply();
    /** Whether KIO should change the access now and has not started yet. */
    bool isAccessPending() const;
    void finishSaving();
    void stopSaving();
    bool askClose();
    void dressAccessDialog(QDialog *dialog);
    void dressProgramDialog(QDialog *dialog);

    KPropertiesDialog *const m_dialog;
    const KFileItemList m_items;
    const bool m_isNew; // "Create new": a template is about to be copied
    KPropertiesDialogPlugin *m_filePlugin = nullptr, *m_accessPlugin = nullptr;
    QSet<const KPropertiesDialogPlugin *> m_touched;

    QButtonGroup *m_nav;
    QVBoxLayout *m_navLayout;
    QStackedWidget *m_stack;
    QList<Section> m_sections;

    // the header
    QAbstractButton *m_icon = nullptr;
    QLabel *m_subtitle = nullptr;
    class NameField;
    NameField *m_name = nullptr;
    QString m_oldName, m_summary, m_sizeText;

    // general
    QLineEdit *m_sourceName = nullptr;
    QLineEdit *m_linkTarget = nullptr;
    QString m_oldLinkTarget;
    QWidget *m_sourceIcon = nullptr;
    bool m_iconChanged = false;
    bool m_hasFolders = false;
    QWidget *m_navCard = nullptr;
    QHBoxLayout *m_sizeLine = nullptr;
    QLineEdit *m_checksum = nullptr;
    QLabel *m_checksumResult = nullptr;
    bool m_isBroken = false; ///< a link without its target
    QComboBox *m_openWith = nullptr;
    QPushButton *m_fileType = nullptr;
    QPointer<KIO::DirectorySizeJob> m_sizeJob;
    std::function<void(const QString &, const QString &, const QString &)> m_writeSize;
    VbdSettings::FootButton *m_sizeButton = nullptr;

    // access
    Access m_access;
    QString m_oldAccess;
    bool m_advancedChanged = false;
    class AccessWatch;
    std::unique_ptr<AccessWatch> m_watch; ///< only while KIO may start to change the access
    bool m_accessStarted = false; ///< KIO has started to change the access
    QWidget *m_accessRows = nullptr;

    // the bar at the bottom
    QWidget *m_bar = nullptr;
    QLabel *m_barText = nullptr;
    VbdSettings::FootButton *m_barBack = nullptr;
    QPushButton *m_barSave = nullptr;
    QAbstractButton *m_barDanger = nullptr;
    Bar m_barState = Bar::Hidden;
    bool m_closing = false;
    QUrl m_savedUrl;
};
