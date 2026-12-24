/*
 * SPDX-FileCopyrightText: 2006 Peter Penz <peter.penz@gmx.at>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef DOLPHINSETTINGSDIALOG_H
#define DOLPHINSETTINGSDIALOG_H

#include <KActionCollection>

#include <QDialog>
#include <QIcon>
#include <QTimer>
#include <QVariant>

#include <functional>

class ConfirmationsSettingsPage;
class ContentDisplayTab;
class ContextMenuSettingsPage;
class FoldersTabsSettingsPage;
class GeneralViewSettingsPage;
class PanelSettingsPage;
class PreviewsSettingsPage;
class QAbstractButton;
class QAbstractItemModel;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QScrollArea;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QUrl;
class QVBoxLayout;
class ServiceModel;
class SettingsPageBase;
class StatusAndLocationBarsSettingsPage;
class TrashSettingsPage;
class ViewSettingsTab;
namespace VbdSettings
{
class Row;
}

/**
 * @brief Settings window of Dolphin.
 *
 * VBD: The pages of Dolphin's own window are still used, but they are invisible. They load, check and save the settings.
 * This window has pages of its own with rows. A row shows a control of Dolphin's page or changes it, and every change is
 * saved at once. In the code a "source" is a page of Dolphin.
 */
class DolphinSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit DolphinSettingsDialog(const QUrl &url, QWidget *parent = nullptr, KActionCollection *actions = {});
    ~DolphinSettingsDialog() override;

    void showTrash();

Q_SIGNALS:
    void settingsChanged();

protected:
    void closeEvent(QCloseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;
    void done(int result) override;

private:
    friend class VbdSettingsTest;

    /**
     * The value of one control on a page of Dolphin.
     *
     * Dolphin can only reset all settings of its page, but we may show them on several pages. With the values our page is
     * reset alone, see restoreDefaults().
     */
    struct Value {
        SettingsPageBase *source; // null when no page of Dolphin has this setting
        int page; // our page
        QObject *control;
        std::function<QVariant()> get;
        std::function<void(const QVariant &)> set;
    };

    struct Page {
        QString title;
        QScrollArea *area;
        QVBoxLayout *layout; // of the whole page
        std::function<void()> load; // fills in a long list when the page is needed for the first time, empty after that
    };

    /** Where addRow() and the like put the next row. */
    struct Position {
        int page = -1;
        QVBoxLayout *layout = nullptr;
        QString section;
        std::function<void()> reveal; // see Row
    };

    QWidget *createHeader();
    void addSearchResults();

    void addPages(const QUrl &url, KActionCollection *actions);
    void addWindowsPage(FoldersTabsSettingsPage *folders);
    QWidget *createStartupFolderField(FoldersTabsSettingsPage *folders);
    void addOpeningPage(GeneralViewSettingsPage *general, ConfirmationsSettingsPage *confirmations);
    void addBarsPage(StatusAndLocationBarsSettingsPage *bars, PanelSettingsPage *panels, FoldersTabsSettingsPage *folders);
    void addNamesPage(ContentDisplayTab *content, GeneralViewSettingsPage *general);
    void addViewsPage(GeneralViewSettingsPage *general, const QUrl &url);
    void addViewRows(ViewSettingsTab *tab);
    void addPreviewsPage();
    void addServicesPage();
    void addConfirmationsPage(ConfirmationsSettingsPage *confirmations);
    void addTrashPage();
    /** Adds the rows to \a layout as soon as KIO has created its controls. Looks for them \a attempts times more. */
    void fillTrash(TrashSettingsPage *trash, QVBoxLayout *layout, int attempts);
    void addFeedbackPage();
    void showFeedbackDetails(QComboBox *telemetry, QComboBox *surveys);
    void addResetButton(int page);

    void fillServices();
    void reloadServices();
    void fillPreviews();

    /** Saves the settings of a page of Dolphin after every change. */
    template<typename T>
    T *addSource(T *page);
    /** A title in the list of pages. */
    void addGroup(const QString &title);
    /** Returns the index of the new page. The next rows go there. */
    int addPage(const QString &title, const QString &iconName);
    void addSection(const QString &title);
    /** Adds the button "More options". The next rows of this page are hidden until it is pressed. */
    void addMoreOptions();

    /** \a keywords are found by the search but not shown. */
    VbdSettings::Row *addRow(const QString &title, const QString &hint, QWidget *control, const QString &keywords = {}, const QIcon &icon = {});
    /** A switch for \a box. The box itself stays on its invisible page. */
    VbdSettings::Row *addToggle(SettingsPageBase *source, QCheckBox *box, const QString &title, const QString &hint = {});
    /** One control for several radio buttons. \a names are the texts for \a options, in the same order. */
    VbdSettings::Row *
    addChoice(SettingsPageBase *source, const QList<QAbstractButton *> &options, const QStringList &names, const QString &title, const QString &hint = {});
    /** Moves \a box from its invisible page into a row. So do the next two. */
    VbdSettings::Row *addCombo(SettingsPageBase *source, QComboBox *box, const QString &title, const QString &hint = {});
    VbdSettings::Row *addNumber(SettingsPageBase *source, QSpinBox *box, const QString &title, const QString &hint = {});
    VbdSettings::Row *addIconSize(SettingsPageBase *source, QSlider *slider, const QString &title);
    /** A switch for the line \a index of a list. */
    VbdSettings::Row *addService(SettingsPageBase *source, QAbstractItemModel *model, int index, const QIcon &icon);

    void addValue(SettingsPageBase *source, QObject *control, const std::function<QVariant()> &get, const std::function<void(const QVariant &)> &set);
    void addValue(SettingsPageBase *source, QLineEdit *field);
    void addValue(SettingsPageBase *source, QComboBox *box);

    void loadPage(Page &page);
    void showPage(int index);
    void showRow(VbdSettings::Row *row);
    void search(const QString &text);
    /** The visible rows that have all \a words. Those with the words in the title come first. */
    QList<VbdSettings::Row *> findRows(const QStringList &words) const;
    /** Whether \a key has a special meaning in the search field. */
    bool searchKeyPressed(int key);

    void resetPage(int index);
    /** Resets the settings of \a source that are on our page \a index, and no others. */
    void restoreDefaults(SettingsPageBase *source, int index);
    /** Saves \a source in a moment, together with other changes. */
    void scheduleApply(SettingsPageBase *source);
    void apply();

    QWidget *m_sources; // the parent of Dolphin's pages, invisible
    QLineEdit *m_search;
    QLabel *m_title;
    QButtonGroup *m_nav;
    QVBoxLayout *m_navLayout;
    QStackedWidget *m_stack;
    QWidget *m_results;
    QVBoxLayout *m_resultsLayout;

    QList<Page> m_pages;
    QList<VbdSettings::Row *> m_rows;
    QList<Value> m_values;
    QList<SettingsPageBase *> m_changed;
    QTimer m_applyTimer;
    bool m_resetting = false; // the changes are saved at the end, all at once
    bool m_leavingSearch = false;
    Position m_next;

    ContextMenuSettingsPage *m_services = nullptr;
    PreviewsSettingsPage *m_previews = nullptr;
    QVBoxLayout *m_servicesLayout = nullptr;
    QVBoxLayout *m_previewsLayout = nullptr;
    int m_servicesPage = -1;
    int m_previewsPage = -1;
    int m_trashPage = -1;
};

#endif
