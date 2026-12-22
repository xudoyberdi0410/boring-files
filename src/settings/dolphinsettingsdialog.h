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

class ContextMenuSettingsPage;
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
class TrashSettingsPage;
namespace VbdSettings
{
class Row;
}

/**
 * @brief Settings window of Dolphin.
 *
 * VBD: the pages of Dolphin are still here, but invisible. They load, check and save the settings, and
 * the rows of this window show their controls. A change is applied at once.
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

    /** One setting. Lets a page be reset without touching the settings that Dolphin keeps together with it. */
    struct Value {
        SettingsPageBase *source;
        int page;
        QObject *control;
        std::function<QVariant()> get;
        std::function<void(const QVariant &)> set;
    };

    struct Page {
        QString title;
        QScrollArea *area;
        QVBoxLayout *layout; // of the whole page
        std::function<void()> load; // long lists are read when they are needed
    };

    void addPages(const QUrl &url, KActionCollection *actions);
    void addTrashPage();
    void fillTrash(TrashSettingsPage *trash, QVBoxLayout *place, int attempts);
    void addFeedbackPage();
    void fillServices();
    void fillPreviews();

    template<typename T>
    T *source(T *page);
    void group(const QString &title);
    int page(const QString &title, const QString &iconName);
    void section(const QString &title);
    /** The rows that follow are hidden until "More options" is pressed. */
    void advanced();

    VbdSettings::Row *row(const QString &title, const QString &hint, QWidget *control, const QString &keywords = {}, const QIcon &icon = {});
    VbdSettings::Row *toggle(SettingsPageBase *source, QCheckBox *box, const QString &title, const QString &hint = {});
    VbdSettings::Row *
    choice(SettingsPageBase *source, const QList<QAbstractButton *> &options, const QStringList &names, const QString &title, const QString &hint = {});
    VbdSettings::Row *combo(SettingsPageBase *source, QComboBox *box, const QString &title, const QString &hint = {});
    VbdSettings::Row *number(SettingsPageBase *source, QSpinBox *box, const QString &title, const QString &hint = {});
    VbdSettings::Row *iconSize(SettingsPageBase *source, QSlider *slider, const QString &title);
    VbdSettings::Row *service(SettingsPageBase *source, QAbstractItemModel *model, int index, const QIcon &icon);

    void showPage(int index);
    void showRow(VbdSettings::Row *row);
    void search(const QString &text);
    void resetPage(int index);
    void changed(SettingsPageBase *source);
    void apply();

    QWidget *m_sources; // the invisible pages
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
    bool m_resetting = false, m_leavingSearch = false;
    int m_trashPage = -1;

    // where the next row goes
    QVBoxLayout *m_layout = nullptr;
    QString m_section;
    std::function<void()> m_reveal;

    ContextMenuSettingsPage *m_services = nullptr;
    PreviewsSettingsPage *m_previews = nullptr;
    QVBoxLayout *m_servicesLayout = nullptr;
    QVBoxLayout *m_previewsLayout = nullptr;
    int m_servicesPage = -1, m_previewsPage = -1;
};

#endif
