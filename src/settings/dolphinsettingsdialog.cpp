/*
 * SPDX-FileCopyrightText: 2006 Peter Penz <peter.penz@gmx.at>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "dolphinsettingsdialog.h"

#include "config-dolphin.h"
#include "contextmenu/contextmenusettingspage.h"
#include "dolphin_generalsettings.h"
#include "interface/confirmationssettingspage.h"
#include "interface/folderstabssettingspage.h"
#include "interface/panelsettingspage.h"
#include "interface/previewssettingspage.h"
#include "interface/statusandlocationbarssettingspage.h"
#include "servicemodel.h"
#include "trash/trashsettingspage.h"
#include "vbdsettingsrows.h"
#include "viewmodes/contentdisplaytab.h"
#include "viewmodes/dolphinfontrequester.h"
#include "viewmodes/generalviewsettingspage.h"
#include "viewmodes/viewsettingstab.h"
#include "views/viewproperties.h"
#include "views/zoomlevelinfo.h"
#if HAVE_KUSERFEEDBACK
#include "userfeedback/dolphinfeedbackprovider.h"
#include <KUserFeedback/FeedbackConfigWidget>
#endif

#include <KAuthorized>
#include <KCModule>
#include <KIO/PreviewJob>
#include <KLocalizedString>
#include <KProtocolInfo>
#include <KWindowConfig>

#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QWindow>

using namespace VbdSettings;

DolphinSettingsDialog::DolphinSettingsDialog(const QUrl &url, QWidget *parent, KActionCollection *actions)
    : QDialog(parent)
    , m_sources(new QWidget(this))
    , m_nav(new QButtonGroup(this))
{
    m_sources->hide();
    m_applyTimer.setSingleShot(true);
    m_applyTimer.setInterval(200);
    connect(&m_applyTimer, &QTimer::timeout, this, &DolphinSettingsDialog::apply);

    const bool ownHeader = hasOwnHeader();
    setWindowTitle(markedTitle(i18nc("@title:window", "Settings")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *header = new Header(this);
    header->setFixedHeight(46);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(8, 0, 6, 0);
    headerLayout->setSpacing(0);
    m_search = new QLineEdit(header);
    m_search->setPlaceholderText(i18nc("@info:placeholder", "Search settings"));
    m_search->setAccessibleName(m_search->placeholderText());
    m_search->setClearButtonEnabled(true);
    m_search->addAction(QIcon::fromTheme(QStringLiteral("search")), QLineEdit::LeadingPosition);
    m_search->setFixedWidth(SidebarWidth);
    m_search->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, &DolphinSettingsDialog::search);
    headerLayout->addWidget(m_search);
    headerLayout->addSpacing(28);
    m_title = new QLabel(header);
    m_title->setFont(pixelFont(this, 15, QFont::DemiBold));
    headerLayout->addWidget(m_title, 1);
    if (ownHeader) {
        auto *close = new CloseButton(header);
        close->setAccessibleName(i18nc("@action:button", "Close"));
        connect(close, &QAbstractButton::clicked, this, &QWidget::close);
        headerLayout->addWidget(close);
    }
    layout->addWidget(header);

    auto *body = new QHBoxLayout;
    body->setContentsMargins(8, 0, 0, 8);
    body->setSpacing(0);
    auto *card = new Card(this);
    card->setFixedWidth(SidebarWidth);
    m_navLayout = new QVBoxLayout(card);
    m_navLayout->setContentsMargins(4, 4, 4, 4);
    m_navLayout->setSpacing(0);
    body->addWidget(card);
    m_stack = new QStackedWidget(this);
    body->addWidget(m_stack, 1);
    layout->addLayout(body, 1);

    addPages(url, actions);
    m_navLayout->addStretch(1);

    // the last page of the stack lists what has been found
    auto *found = new QScrollArea(m_stack);
    found->setFrameShape(QFrame::NoFrame);
    found->setWidgetResizable(true);
    found->viewport()->setAutoFillBackground(false);
    m_results = new QWidget;
    m_results->setAutoFillBackground(false);
    m_results->setMaximumWidth(ContentWidth + 32);
    m_resultsLayout = new QVBoxLayout(m_results);
    m_resultsLayout->setContentsMargins(16, 0, 16, 16);
    m_resultsLayout->setSpacing(0);
    m_resultsLayout->setAlignment(Qt::AlignTop);
    found->setWidget(m_results);
    m_stack->addWidget(found);

    connect(m_nav, &QButtonGroup::idClicked, this, [this](int index) {
        showPage(index);
    });
    showPage(0);
    m_nav->button(0)->setFocus(Qt::MouseFocusReason);

    setMinimumSize(620, 420);
    resize(860, 640);
    create();
    const KConfigGroup dialogConfig(KSharedConfig::openStateConfig(), QStringLiteral("SettingsWindow"));
    KWindowConfig::restoreWindowSize(windowHandle(), dialogConfig);
    resize(windowHandle()->size());
}

DolphinSettingsDialog::~DolphinSettingsDialog()
{
    KConfigGroup dialogConfig(KSharedConfig::openStateConfig(), QStringLiteral("SettingsWindow"));
    KWindowConfig::saveWindowSize(windowHandle(), dialogConfig);
}

void DolphinSettingsDialog::addPages(const QUrl &url, KActionCollection *actions)
{
    auto *folders = source(new FoldersTabsSettingsPage(m_sources));
    auto *bars = source(new StatusAndLocationBarsSettingsPage(m_sources, folders));
    auto *panels = source(new PanelSettingsPage(m_sources));
    auto *confirmations = source(new ConfirmationsSettingsPage(m_sources));
    auto *general = source(new GeneralViewSettingsPage(url, m_sources));
    auto *content = source(new ContentDisplayTab(m_sources));
    m_previews = source(new PreviewsSettingsPage(m_sources));
    m_services = source(new ContextMenuSettingsPage(m_sources,
                                                    actions,
                                                    {QStringLiteral("add_to_places"),
                                                     QStringLiteral("sort"),
                                                     QStringLiteral("view_mode"),
                                                     QStringLiteral("open_in_new_tab"),
                                                     QStringLiteral("open_in_new_window"),
                                                     QStringLiteral("open_in_split_view"),
                                                     QStringLiteral("copy_location"),
                                                     QStringLiteral("duplicate"),
                                                     QStringLiteral("open_terminal_here"),
                                                     QStringLiteral("copy_to_inactive_split_view"),
                                                     QStringLiteral("move_to_inactive_split_view")}));

    group(i18nc("@title:group of settings pages", "Boring Files"));

    // ---- Windows and tabs
    page(i18nc("@title settings page", "Windows & tabs"), QStringLiteral("window-new"));
    section(i18nc("@title:group", "Startup"));
    choice(folders,
           {folders->m_rememberOpenedTabsRadioButton, folders->m_homeUrlRadioButton},
           {i18nc("@option what opens on startup", "Last session"), i18nc("@option what opens on startup", "Folder")},
           i18nc("@label", "Open Boring Files with"));
    {
        // The path is checked on disk, so it is taken when it is complete and not at every letter.
        auto *field = new QWidget;
        auto *line = new QHBoxLayout(field);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(6);
        auto *path = new QLineEdit(field);
        path->setPlaceholderText(folders->m_homeUrl->placeholderText());
        path->setAccessibleName(i18nc("@label:textbox", "Startup folder"));
        const auto fill = [path](const QString &text) {
            if (path->text() != text) {
                path->setText(text);
                path->setCursorPosition(0); // the beginning of a long path is seen
            }
        };
        fill(folders->m_homeUrl->text());
        path->setMinimumWidth(200);
        connect(path, &QLineEdit::editingFinished, folders, [path, folders] {
            folders->m_homeUrl->setText(path->text());
        });
        connect(folders->m_homeUrl, &QLineEdit::textChanged, path, fill);
        line->addWidget(path, 1);
        auto *more = new QPushButton(i18nc("@action:button choose a folder", "Choose"), field);
        auto *menu = new QMenu(more);
        menu->addAction(QIcon::fromTheme(QStringLiteral("document-open-folder")), i18nc("@action:inmenu", "Choose Folder…"), folders, [folders] {
            folders->selectHomeUrl();
        });
        menu->addAction(QIcon::fromTheme(QStringLiteral("go-next")), i18nc("@action:inmenu", "Use Current Folder"), folders, [folders] {
            folders->useCurrentLocation();
        });
        menu->addAction(QIcon::fromTheme(QStringLiteral("go-home")), i18nc("@action:inmenu", "Use Home Folder"), folders, [folders] {
            folders->useDefaultLocation();
        });
        more->setMenu(menu);
        line->addWidget(more);
        auto *place = row(i18nc("@label:textbox", "Startup folder"), {}, field, QStringLiteral("home location path"));
        m_values << Value{folders,
                          place->page,
                          folders->m_homeUrl,
                          [folders] {
                              return folders->m_homeUrl->text();
                          },
                          [folders](const QVariant &value) {
                              folders->m_homeUrl->setText(value.toString());
                          }};
        const auto update = [place, folders] {
            place->setOff(!folders->m_homeUrlRadioButton->isChecked());
        };
        connect(folders->m_homeUrlRadioButton, &QAbstractButton::toggled, place, update);
        update();
    }
    toggle(folders, folders->m_splitView, i18nc("@option:check", "Start with two panes"));

    section(i18nc("@title:group", "Tabs"));
    toggle(folders,
           folders->m_openExternallyCalledFolderInNewTab,
           i18nc("@option:check", "Keep everything in one window"),
           i18nc("@info", "Folders opened from other programs become tabs"));
    toggle(folders, folders->m_alwaysShowTabBar, i18nc("@option:check", "Show the tab bar even with one tab"));
    toggle(folders, folders->m_showCloseButtonOnTabs, i18nc("@option:check", "Close button on tabs"));
    choice(folders,
           {folders->m_tabStyleAutoWidth, folders->m_tabStyleFixed, folders->m_tabStyleFullWidth},
           {i18nc("@option tab width", "Fit the name"), i18nc("@option tab width", "All equal"), i18nc("@option tab width", "Fill the bar")},
           i18nc("@label", "Tab width"));
    choice(folders,
           {folders->m_openNewTabAfterCurrentTab, folders->m_openNewTabAfterLastTab},
           {i18nc("@option where a new tab opens", "Next to current"), i18nc("@option where a new tab opens", "At the end")},
           i18nc("@label", "New tabs open"));

    advanced();
    combo(folders, folders->m_closeSplitComboBox, i18nc("@label:listbox", "When split view is turned off"));
    toggle(folders,
           folders->m_showFullPathInTitlebar,
           i18nc("@option:check", "Full path in the window title"),
           i18nc("@info", "Seen on the taskbar and in the window switcher"));

    // ---- Opening and editing
    page(i18nc("@title settings page", "Opening files"), QStringLiteral("document-open"));
    section(i18nc("@title:group", "Opening"));
    combo(confirmations,
          confirmations->m_confirmScriptExecution,
          i18nc("@label:listbox", "Opening a script"),
          i18nc("@info", "A file that is both a text and a program"));
    toggle(general, general->m_openArchivesAsFolder, i18nc("@option:check", "Open archives like folders"), i18nc("@info", "Look inside without unpacking"));
    toggle(general,
           general->m_autoExpandFolders,
           i18nc("@option:check", "Open folders while dragging"),
           i18nc("@info", "Hold the files over a folder to go into it"));
    section(i18nc("@title:group", "In the list of files"));
    toggle(general,
           general->m_renameInline,
           i18nc("@option:check", "Rename right in the list"),
           i18nc("@info", "Several files at once are always renamed in a separate window"));
    toggle(general, general->m_showSelectionToggle, i18nc("@option:check", "Selection mark when pointing at a file"));
#if HAVE_BALOO
    toggle(general, general->m_showToolTips, i18nc("@option:check", "Details when pointing at a file"));
#endif
    section(i18nc("@title:group", "Empty space"));
    combo(general, general->m_doubleClickViewComboBox, i18nc("@label:listbox", "Double-click on empty space"));
    {
        QLineEdit *command = general->m_doubleClickViewCustomAction;
        auto *line = row(i18nc("@label:textbox", "Command"), general->m_doubleClickViewCustomActionInfo->text(), command);
        m_values << Value{general,
                          line->page,
                          command,
                          [command] {
                              return command->text();
                          },
                          [command](const QVariant &value) {
                              command->setText(value.toString());
                          }};
        const auto update = [line, general] {
            // the page shows and hides the field itself, the row follows
            line->setOff(general->m_doubleClickViewComboBox->currentIndex() != 1);
        };
        connect(general->m_doubleClickViewComboBox, &QComboBox::currentIndexChanged, line, update);
        update();
    }

    // ---- Bars and panels
    page(i18nc("@title settings page", "Bars & panels"), QStringLiteral("sidebar-show-symbolic"));
    section(i18nc("@title:group", "Address bar"));
    toggle(bars, bars->m_showFullPath, i18nc("@option:check", "Show the full path"), i18nc("@info", "From the root of the disk, not from Home"));
    toggle(bars, bars->m_editableUrl, i18nc("@option:check", "Always a text field"), i18nc("@info", "Otherwise a click on the empty part starts typing"));
    section(i18nc("@title:group", "Other bars"));
    choice(bars,
           {bars->m_showStatusBarFullWidth, bars->m_showStatusBarSmall, bars->m_disableStatusBar},
           {i18nc("@option status bar", "Full"), i18nc("@option status bar", "Small"), i18nc("@option status bar", "Off")},
           i18nc("@label", "Status bar"));
    toggle(bars, bars->m_showZoomSlider, i18nc("@option:check", "Icon size slider in the status bar"));
    toggle(folders, folders->m_filterBar, i18nc("@option:check", "Filter bar in new windows"));
#if HAVE_BALOO
    section(i18nc("@title:group", "Information panel"));
    toggle(panels, panels->m_showPreview, i18nc("@option:check", "Preview"));
    toggle(panels, panels->m_autoPlayMedia, i18nc("@option:check", "Play music and videos at once"));
    toggle(panels,
           panels->m_showHovered,
           i18nc("@option:check", "Follow the pointer"),
           i18nc("@info", "Shows the file under the pointer, not only the selected one"));
    choice(panels,
           {panels->m_dateFormatLong, panels->m_dateFormatShort},
           {i18nc("@option date format", "Long"), i18nc("@option date format", "Short")},
           i18nc("@label", "Dates"));
#endif
    section(i18nc("@title:group", "Folders panel"));
    toggle(panels,
           panels->m_limitFoldersPanelToHome,
           i18nc("@option:check", "Start from Home"),
           i18nc("@info", "Other disks appear when you leave the home folder"));

    group(i18nc("@title:group of settings pages", "Files"));

    // ---- Names and columns
    page(i18nc("@title settings page", "Names & columns"), QStringLiteral("view-list-text"));
    section(i18nc("@title:group", "Names"));
    choice(content,
           {content->m_naturalSorting, content->m_caseInsensitiveSorting, content->m_caseSensitiveSorting},
           {i18nc("@option sorting of names", "By number: 1, 2, 10"),
            i18nc("@option sorting of names", "By letter: 1, 10, 2"),
            i18nc("@option sorting of names", "By letter, capitals first")},
           i18nc("@label", "Order of names"));
    choice(content,
           {content->m_elideMiddle, content->m_elideEnding},
           {i18nc("@option long names", "Some very… name.txt"), i18nc("@option long names", "Some very long….txt")},
           i18nc("@label", "Long names"));
    toggle(general,
           general->m_hideXtrashFiles,
           i18nc("@option:check", "Hide backup copies too"),
           i18nc("@info", "Files like notes.txt~ and notes.bak disappear with the hidden ones"));
    section(i18nc("@title:group", "Columns"));
    choice(content,
           {content->m_numberOfItems, content->m_sizeOfContents, content->m_noDirectorySize},
           {i18nc("@option size of a folder", "Items"), i18nc("@option size of a folder", "Size"), i18nc("@option size of a folder", "Nothing")},
           i18nc("@label", "For folders show"));
    {
        auto *depth = number(content,
                             content->m_recursiveDirectorySizeLimit,
                             i18nc("@label:spinbox", "Count the size"),
                             i18nc("@info", "Deeper is more exact but slower"));
        const auto update = [depth, content] {
            depth->setOff(!content->m_sizeOfContents->isChecked());
        };
        connect(content->m_sizeOfContents, &QAbstractButton::toggled, depth, update);
        // the page itself does not report this option
        connect(content->m_sizeOfContents, &QAbstractButton::toggled, content, &SettingsPageBase::changed);
        update();
    }
    choice(content,
           {content->m_useRelatetiveDates, content->m_useShortDates},
           {i18nc("@option date style", "Today, yesterday"), i18nc("@option date style", "Exact")},
           i18nc("@label", "Dates"));
    advanced();
    choice(content,
           {content->m_useSymbolicPermissions, content->m_useNumericPermissions, content->m_useCombinedPermissions},
           {QStringLiteral("rwxr-xr-x"), QStringLiteral("755"), i18nc("@option permissions style", "Both")},
           i18nc("@label", "Permissions"));

    // ---- Views
    const int views = page(i18nc("@title settings page", "Views"), QStringLiteral("view-list-icons"));
    section(i18nc("@title:group", "All folders"));
    choice(general,
           {general->m_globalViewProps, general->m_localViewProps},
           {i18nc("@option view of folders", "Same for all"), i18nc("@option view of folders", "Own for each")},
           i18nc("@label", "View of folders"),
           i18nc("@info", "Its own view is remembered inside the folder"));
    toggle(general, general->m_dynamicView, i18nc("@option:check", "Icons for folders with photos and videos"));
    {
        section(i18nc("@title:group", "Look of a view"));
        const QStringList names{i18nc("@option view", "Icons"),
                                i18nc("@option view", "Compact"),
                                i18nc("@option view", "Details"),
                                i18nc("@option view", "Columns")};
        auto *modes = new Segments(names, this);
        auto *line = new QHBoxLayout;
        line->setContentsMargins(12, 4, 12, 8);
        line->addWidget(modes);
        m_layout->addLayout(line);
        QVBoxLayout *outer = m_layout;
        QList<QWidget *> tabs;
        for (int i = 0; i < 4; ++i) {
            auto *tab = source(new ViewSettingsTab(static_cast<ViewSettingsTab::Mode>(i), m_sources));
            // the size is written next to the slider
            disconnect(tab->m_defaultSizeSlider, &QSlider::valueChanged, tab, &ViewSettingsTab::slotDefaultSliderMoved);
            disconnect(tab->m_previewSizeSlider, &QSlider::valueChanged, tab, &ViewSettingsTab::slotPreviewSliderMoved);
            auto *box = new QWidget;
            m_layout = new QVBoxLayout(box);
            m_layout->setContentsMargins(0, 0, 0, 0);
            m_layout->setSpacing(0);
            outer->addWidget(box);
            tabs << box;
            m_section = names.at(i);
            m_reveal = [modes, i] {
                modes->group()->button(i)->click();
            };
            iconSize(tab, tab->m_defaultSizeSlider, i18nc("@label:slider", "Icon size"));
            iconSize(tab, tab->m_previewSizeSlider, i18nc("@label:slider", "Icon size with previews"));
            if (tab->m_mode == ViewSettingsTab::IconsMode) {
                combo(tab, tab->m_widthBox, i18nc("@label:listbox", "Width of names"));
                combo(tab, tab->m_maxLinesBox, i18nc("@label:listbox", "Lines in a name"));
                toggle(tab, tab->m_compactSpacing, i18nc("@option:check", "Closer together"), tab->m_compactSpacing->toolTip());
            } else if (tab->m_mode == ViewSettingsTab::CompactMode) {
                combo(tab, tab->m_widthBox, i18nc("@label:listbox", "Width of names"));
            } else if (tab->m_mode == ViewSettingsTab::DetailsMode) {
                toggle(tab, tab->m_expandableFolders, i18nc("@option:check", "Arrows that open a folder in place"));
                choice(tab,
                       {tab->m_entireRow, tab->m_iconAndNameOnly},
                       {i18nc("@option where a click works", "Whole row"), i18nc("@option where a click works", "Name only")},
                       i18nc("@label", "A click works on"));
            } else {
                combo(tab, tab->m_columnWidthBox, i18nc("@label:listbox", "Width of columns"));
            }
            DolphinFontRequester *font = tab->m_fontRequester;
            row(i18nc("@label:listbox", "Font"), {}, font, QStringLiteral("label"));
            m_values << Value{tab,
                              views,
                              font,
                              [font] {
                                  return QVariantList{font->mode(), font->customFont()};
                              },
                              [font](const QVariant &value) {
                                  font->setCustomFont(value.toList().at(1).value<QFont>());
                                  font->setMode(static_cast<DolphinFontRequester::Mode>(value.toList().at(0).toInt()));
                              }};
            tab->m_fontWarningLabel->setContentsMargins(12, 0, 12, 6);
            m_layout->addWidget(tab->m_fontWarningLabel);
        }
        m_layout = outer;
        m_reveal = {};
        const auto show = [tabs](int index) {
            for (int i = 0; i < tabs.size(); ++i) {
                tabs.at(i)->setVisible(i == index);
            }
        };
        connect(modes->group(), &QButtonGroup::idToggled, this, [show](int index, bool on) {
            if (on) {
                show(index);
            }
        });
        const auto mode = ViewProperties(url).viewMode();
        modes->group()
            ->button(mode == DolphinView::DetailsView       ? 2
                         : mode == DolphinView::CompactView ? 1
                         : mode == DolphinView::ColumnsView ? 3
                                                            : 0)
            ->setChecked(true);
        show(modes->group()->checkedId());
    }

    // ---- Previews
    m_previewsPage = page(i18nc("@title settings page", "Previews"), QStringLiteral("view-preview"));
    section(i18nc("@title:group", "Where"));
    number(m_previews, m_previews->m_localFileSizeBox, i18nc("@label:spinbox", "On this computer"));
    number(m_previews, m_previews->m_remoteFileSizeBox, i18nc("@label:spinbox", "On the network"), i18nc("@info", "Every preview has to be downloaded"));
    toggle(m_previews, m_previews->m_enableRemoteFolderThumbnail, i18nc("@option:check", "Folders on the network"));
    m_previewsLayout = new QVBoxLayout;
    m_layout->addLayout(m_previewsLayout);
    m_pages.last().load = [this] {
        fillPreviews();
    };

    group(i18nc("@title:group of settings pages", "Actions"));

    // ---- Context menu
    m_servicesPage = page(i18nc("@title settings page", "Right-click menu"), QStringLiteral("open-menu"));
    {
        auto *line = new QHBoxLayout;
        line->setContentsMargins(12, 12, 12, 0);
        line->setSpacing(8);
        const auto buttons = m_services->findChildren<QPushButton *>();
        for (QPushButton *button : buttons) {
            line->addWidget(button);
        }
        line->addStretch(1);
        m_layout->addLayout(line);
    }
    m_servicesLayout = new QVBoxLayout;
    m_layout->addLayout(m_servicesLayout);
    m_pages.last().load = [this] {
        fillServices();
    };

    // ---- Confirmations
    page(i18nc("@title settings page", "Confirmations"), QStringLiteral("help-contents"));
    section(i18nc("@title:group", "Ask before"));
    toggle(confirmations, confirmations->m_confirmDelete, i18nc("@option:check ask before", "Deleting forever"));
    toggle(confirmations, confirmations->m_confirmEmptyTrash, i18nc("@option:check ask before", "Emptying the trash"));
    toggle(confirmations,
           confirmations->m_confirmMoveToTrash,
           i18nc("@option:check ask before", "Moving to the trash"),
           i18nc("@info", "Files can be restored from there"));
    toggle(confirmations,
           confirmations->m_confirmRenameFileType,
           i18nc("@option:check ask before", "Changing the type of a file"),
           i18nc("@info", "When the new name ends differently: .jpg, .png"));
    toggle(confirmations,
           confirmations->m_confirmHide,
           i18nc("@option:check ask before", "Hiding a file"),
           i18nc("@info", "When the new name starts with a dot"));
    section(i18nc("@title:group", "Ask in Boring Files before"));
    toggle(confirmations, confirmations->m_confirmClosingMultipleTabs, i18nc("@option:check ask before", "Closing a window with several tabs"));
#if HAVE_TERMINAL
    toggle(confirmations,
           confirmations->m_confirmClosingTerminalRunningProgram,
           i18nc("@option:check ask before", "Closing a terminal where a program is running"));
#endif
    toggle(confirmations, confirmations->m_confirmOpenManyFolders, i18nc("@option:check ask before", "Opening many folders at once"));
    toggle(confirmations, confirmations->m_confirmOpenManyTerminals, i18nc("@option:check ask before", "Opening many terminals at once"));
    {
        auto *admin = toggle(confirmations, confirmations->m_confirmRisksOfActingAsAdmin, i18nc("@option:check ask before", "Acting as an administrator"));
        admin->setOff(!KProtocolInfo::isKnownProtocol(QStringLiteral("admin")));
    }

    addTrashPage();
    addFeedbackPage();

    for (int i = 0; i < m_pages.size(); ++i) {
        auto *reset = new QPushButton(i18nc("@action:button", "Reset this page"));
        reset->setFlat(true);
        connect(reset, &QPushButton::clicked, this, [this, i] {
            resetPage(i);
        });
        auto *line = new QHBoxLayout;
        line->setContentsMargins(4, 20, 12, 0);
        line->addWidget(reset);
        line->addStretch(1);
        m_pages.at(i).layout->addLayout(line);
        m_pages.at(i).layout->addStretch(1);
    }
}

void DolphinSettingsDialog::addTrashPage()
{
#ifndef Q_OS_WIN
    if (!KAuthorized::authorizeControlModule(QStringLiteral("kcmtrash.desktop"))) {
        return;
    }
    auto *trash = source(new TrashSettingsPage(m_sources));
    m_trashPage = page(i18nc("@title settings page", "Trash"), QStringLiteral("edit-delete"));

    auto *place = new QVBoxLayout;
    m_layout->addLayout(place);
    fillTrash(trash, place, 40);
#endif
}

void DolphinSettingsDialog::fillTrash(TrashSettingsPage *trash, QVBoxLayout *place, int attempts)
{
    // The page belongs to KIO and has no names for its controls: the kinds of them tell which is which.
    // They do not exist yet when the page has just been made.
    QWidget *widget = trash->m_kcm ? trash->m_kcm->widget() : nullptr;
    if (!widget) {
        return;
    }
    const auto boxes = widget->findChildren<QCheckBox *>();
    auto *days = widget->findChild<QSpinBox *>();
    auto *percent = widget->findChild<QDoubleSpinBox *>();
    auto *full = widget->findChild<QComboBox *>();
    const bool known = boxes.size() == 2 && days && percent && full;
    if (!known && attempts > 0) {
        QTimer::singleShot(50, trash, [=, this] {
            fillTrash(trash, place, attempts - 1);
        });
        return;
    }
    QVBoxLayout *outer = std::exchange(m_layout, place);
    m_section.clear();
    m_reveal = {};
    const int first = m_rows.size(), firstValue = m_values.size();
    if (!known) { // another version of KIO
        place->addWidget(widget);
        m_layout = outer;
        return;
    }
    // each check box stands in one line with its number
    QCheckBox *byAge = boxes.at(0), *bySize = boxes.at(1);
    section(i18nc("@title:group", "Cleaning"));
    if (auto *disks = widget->findChild<QListWidget *>(); disks && disks->count() > 1) {
        auto *box = new QComboBox;
        for (int i = 0; i < disks->count(); ++i) {
            box->addItem(disks->item(i)->text());
        }
        box->setCurrentIndex(disks->currentRow());
        connect(box, &QComboBox::currentIndexChanged, disks, [disks](int index) {
            disks->setCurrentRow(index);
        });
        row(i18nc("@label:listbox", "Disk"), i18nc("@info", "Every disk has a trash of its own"), box);
    }
    toggle(trash, byAge, i18nc("@option:check", "Delete old files by themselves"));
    auto *age = number(trash, days, i18nc("@label:spinbox", "Older than"));
    toggle(trash, bySize, i18nc("@option:check", "Limit the size"));
    auto *size = row(i18nc("@label:spinbox", "Part of the disk"), {}, percent);
    m_values << Value{trash,
                      m_trashPage,
                      percent,
                      [percent] {
                          return percent->value();
                      },
                      [percent](const QVariant &value) {
                          percent->setValue(value.toDouble());
                      }};
    auto *action = combo(trash, full, i18nc("@label:listbox", "When the trash is full"));
    const auto update = [=] {
        age->setOff(!byAge->isChecked());
        size->setOff(!bySize->isChecked());
        action->setOff(!bySize->isChecked());
    };
    connect(byAge, &QAbstractButton::toggled, age, update);
    connect(bySize, &QAbstractButton::toggled, age, update);
    update();
    // by now the last page is another one
    for (int i = first; i < m_rows.size(); ++i) {
        m_rows.at(i)->page = m_trashPage;
    }
    for (int i = firstValue; i < m_values.size(); ++i) {
        m_values[i].page = m_trashPage;
    }
    m_layout = outer;
}

void DolphinSettingsDialog::addFeedbackPage()
{
#if HAVE_KUSERFEEDBACK
    auto *provider = DolphinFeedbackProvider::instance();
    if (!provider->isEnabled()) {
        return;
    }
    using Provider = KUserFeedback::Provider;
    page(i18nc("@title settings page", "Privacy"), QStringLiteral("object-locked"));
    section(i18nc("@title:group", "Help the developers of Dolphin"));

    auto *data = new QComboBox;
    data->addItem(i18nc("@option what is sent", "Nothing"), Provider::NoTelemetry);
    data->addItem(i18nc("@option what is sent", "About the system"), Provider::BasicSystemInformation);
    data->addItem(i18nc("@option what is sent", "And how often it is used"), Provider::BasicUsageStatistics);
    data->addItem(i18nc("@option what is sent", "And system details"), Provider::DetailedSystemInformation);
    data->addItem(i18nc("@option what is sent", "And what is used"), Provider::DetailedUsageStatistics);
    data->setCurrentIndex(data->findData(provider->telemetryMode()));
    connect(data, &QComboBox::currentIndexChanged, this, [data, provider] {
        provider->setTelemetryMode(static_cast<Provider::TelemetryMode>(data->currentData().toInt()));
    });
    row(i18nc("@label:listbox", "Send"), i18nc("@info", "Without names, files and addresses"), data, QStringLiteral("telemetry statistics feedback"));

    auto *surveys = new QComboBox;
    surveys->addItem(i18nc("@option surveys", "Never"), -1);
    surveys->addItem(i18nc("@option surveys", "Now and then"), 90);
    surveys->addItem(i18nc("@option surveys", "Always"), 0);
    surveys->setCurrentIndex(qMax(0, surveys->findData(provider->surveyInterval())));
    connect(surveys, &QComboBox::currentIndexChanged, this, [surveys, provider] {
        provider->setSurveyInterval(surveys->currentData().toInt());
    });
    row(i18nc("@label:listbox", "Take part in surveys"), {}, surveys);

    const int index = m_pages.size() - 1;
    m_values << Value{nullptr,
                      index,
                      data,
                      [data] {
                          return data->currentIndex();
                      },
                      [data](const QVariant &value) {
                          data->setCurrentIndex(value.toInt());
                      }};
    m_values << Value{nullptr,
                      index,
                      surveys,
                      [surveys] {
                          return surveys->currentIndex();
                      },
                      [surveys](const QVariant &value) {
                          surveys->setCurrentIndex(value.toInt());
                      }};

    auto *details = new QPushButton(i18nc("@action:button", "Show…"));
    connect(details, &QPushButton::clicked, this, [this, provider, data, surveys] {
        auto *dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(i18nc("@title:window", "What Is Sent"));
        auto *layout = new QVBoxLayout(dialog);
        auto *widget = new KUserFeedback::FeedbackConfigWidget(dialog);
        widget->setFeedbackProvider(provider);
        layout->addWidget(widget);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
        connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
        layout->addWidget(buttons);
        connect(widget, &KUserFeedback::FeedbackConfigWidget::configurationChanged, this, [widget, data, surveys] {
            data->setCurrentIndex(data->findData(widget->telemetryMode()));
            surveys->setCurrentIndex(qMax(0, surveys->findData(widget->surveyInterval())));
        });
        dialog->resize(560, 480);
        dialog->open();
    });
    row(i18nc("@label", "What exactly is sent"), {}, details);
#endif
}

void DolphinSettingsDialog::fillServices()
{
    if (!m_services->m_initialized) {
        QShowEvent event;
        m_services->showEvent(&event); // reads the lists
    }
    ServiceModel *model = m_services->m_serviceModel;
    QList<int> own, added, versions;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QString id = model->index(i, 0).data(ServiceModel::DesktopEntryNameRole).toString();
        if (id == QLatin1String("_delete") || id == QLatin1String("_copy_to_move_to") || m_services->m_actionIds.contains(id)) {
            own << i;
        } else {
            (id.startsWith(QLatin1String("_version_control_")) ? versions : added) << i;
        }
    }
    QVBoxLayout *outer = m_layout;
    m_layout = m_servicesLayout;
    const QList<std::pair<QString, QList<int>>> groups{{i18nc("@title:group", "Of Boring Files"), own},
                                                       {i18nc("@title:group", "Added by programs"), added},
                                                       {i18nc("@title:group", "Version control"), versions}};
    for (auto [title, indexes] : groups) {
        if (indexes.isEmpty()) {
            continue;
        }
        std::sort(indexes.begin(), indexes.end(), [model](int a, int b) {
            return model->index(a, 0).data().toString().localeAwareCompare(model->index(b, 0).data().toString()) < 0;
        });
        section(title);
        for (int i : std::as_const(indexes)) {
            service(m_services, model, i, model->index(i, 0).data(Qt::DecorationRole).value<QIcon>())->page = m_servicesPage;
        }
    }
    m_layout = outer;
    // "Download" replaces the list
    const auto refill = [this] {
        if (m_pages.at(m_servicesPage).load) {
            return;
        }
        m_pages[m_servicesPage].load = [this] {
            fillServices();
        };
        QTimer::singleShot(0, this, [this] {
            disconnect(m_services->m_serviceModel, nullptr, this, nullptr);
            m_values.removeIf([this](const Value &value) {
                return value.page == m_servicesPage;
            });
            m_rows.removeIf([this](const Row *row) {
                return row->page == m_servicesPage;
            });
            while (QLayoutItem *item = m_servicesLayout->takeAt(0)) {
                delete item->widget();
                delete item;
            }
            m_services->m_serviceModel->clear();
            m_services->m_initialized = false;
            showPage(m_servicesPage);
        });
    };
    connect(model, &QAbstractItemModel::modelReset, this, refill);
    connect(model, &QAbstractItemModel::rowsRemoved, this, refill);
    connect(model, &QAbstractItemModel::rowsInserted, this, refill);
}

void DolphinSettingsDialog::fillPreviews()
{
    QShowEvent event;
    m_previews->showEvent(&event); // reads the list
    QAbstractItemModel *model = m_previews->m_listView->model();
    static const QStringList everyday{QStringLiteral("imagethumbnail"),
                                      QStringLiteral("jpegthumbnail"),
                                      QStringLiteral("svgthumbnail"),
                                      QStringLiteral("ffmpegthumbs"),
                                      QStringLiteral("audiothumbnail"),
                                      QStringLiteral("gsthumbnail"),
                                      QStringLiteral("opendocumentthumbnail"),
                                      QStringLiteral("textthumbnail"),
                                      QStringLiteral("directorythumbnail")};
    QList<int> first, rest;
    for (int i = 0; i < model->rowCount(); ++i) {
        (everyday.contains(model->index(i, 0).data(Qt::UserRole).toString()) ? first : rest) << i;
    }
    QVBoxLayout *outer = m_layout;
    m_layout = m_previewsLayout;
    section(i18nc("@title:group", "What"));
    for (int i : std::as_const(first)) {
        service(m_previews, model, i, {})->page = m_previewsPage;
    }
    if (!rest.isEmpty()) {
        section(i18nc("@title:group", "Rare kinds of files"));
        for (int i : std::as_const(rest)) {
            service(m_previews, model, i, {})->page = m_previewsPage;
        }
    }
    m_layout = outer;
}

template<typename T>
T *DolphinSettingsDialog::source(T *page)
{
    connect(page, &SettingsPageBase::changed, this, [this, page] {
        changed(page);
    });
    return page;
}

void DolphinSettingsDialog::group(const QString &title)
{
    auto *label = new Caption(title, 11, this);
    label->setFont(pixelFont(this, 11, QFont::DemiBold));
    label->setContentsMargins(12, m_pages.isEmpty() ? 6 : 12, 12, 4);
    m_navLayout->addWidget(label);
}

int DolphinSettingsDialog::page(const QString &title, const QString &iconName)
{
    const int index = m_pages.size();
    auto *button = new NavButton(title, iconName, this);
    m_nav->addButton(button, index);
    m_navLayout->addWidget(button);

    auto *area = new QScrollArea(m_stack);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setWidgetResizable(true);
    area->viewport()->setAutoFillBackground(false);
    auto *content = new QWidget;
    content->setAutoFillBackground(false);
    content->setMaximumWidth(ContentWidth + 32);
    m_layout = new QVBoxLayout(content);
    m_layout->setContentsMargins(16, 0, 16, 16);
    m_layout->setSpacing(0);
    area->setWidget(content);
    m_stack->addWidget(area);
    // the scroll bar takes a part of the margin, so nothing moves from page to page
    connect(area->verticalScrollBar(), &QScrollBar::rangeChanged, m_layout, [area, layout = m_layout](int, int maximum) {
        layout->setContentsMargins(16, 0, maximum > 0 ? qMax(0, 16 - area->verticalScrollBar()->sizeHint().width()) : 16, 16);
    });
    m_pages << Page{title, area, m_layout, {}};
    m_section.clear();
    m_reveal = {};
    return index;
}

void DolphinSettingsDialog::section(const QString &title)
{
    auto *label = new QLabel(title);
    label->setFont(pixelFont(this, 13, QFont::DemiBold));
    label->setContentsMargins(12, m_layout->isEmpty() && m_layout != m_servicesLayout && m_layout != m_previewsLayout ? 6 : 20, 12, 4);
    m_layout->addWidget(label);
    m_section = title;
}

void DolphinSettingsDialog::advanced()
{
    auto *button = new LineButton(i18nc("@action:button", "More options"), {}, nullptr);
    button->centered = true;
    button->setCheckable(true);
    auto *line = new QHBoxLayout;
    line->setContentsMargins(12, 20, 12, 8);
    line->addWidget(button);
    m_layout->addLayout(line);
    auto *box = new QWidget;
    box->hide();
    m_layout->addWidget(box);
    QScrollArea *area = m_pages.last().area;
    connect(button, &QAbstractButton::toggled, box, [button, box, area](bool on) {
        button->setText(on ? i18nc("@action:button", "Fewer options") : i18nc("@action:button", "More options"));
        box->setVisible(on);
        if (on) {
            QTimer::singleShot(30, area, [area, box] { // the page grows first
                area->ensureVisible(0, box->geometry().bottom(), 0, 8);
            });
        }
    });
    m_layout = new QVBoxLayout(box);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    m_section = i18nc("@action:button", "More options");
    m_reveal = [button] {
        button->setChecked(true);
    };
}

Row *DolphinSettingsDialog::row(const QString &title, const QString &hint, QWidget *control, const QString &keywords, const QIcon &icon)
{
    auto *row = new Row(title, hint, control, icon);
    row->keywords = keywords;
    row->section = m_section;
    row->page = m_pages.size() - 1;
    row->reveal = m_reveal;
    m_layout->addWidget(row);
    if (control) {
        control->show(); // the page it came from may have been hiding it
    }
    m_rows << row;
    return row;
}

Row *DolphinSettingsDialog::toggle(SettingsPageBase *source, QCheckBox *box, const QString &title, const QString &hint)
{
    auto *control = new Toggle(nullptr);
    Row *line = row(title, hint, control, KLocalizedString::removeAcceleratorMarker(box->text()));
    if (hint.isEmpty()) {
        line->setToolTip(box->toolTip());
    }
    control->setChecked(box->isChecked());
    line->setEnabled(box->isEnabledTo(box->parentWidget()));
    connect(control, &QAbstractButton::clicked, box, [control, box](bool on) {
        if (box->isChecked() != on) {
            box->click();
        }
        control->setChecked(box->isChecked());
    });
    connect(box, &QAbstractButton::toggled, control, &QAbstractButton::setChecked);
    box->setProperty("_vbd_row", QVariant::fromValue<QObject *>(line));
    box->installEventFilter(this);
    m_values << Value{source,
                      line->page,
                      box,
                      [box] {
                          return box->isChecked();
                      },
                      [box](const QVariant &value) {
                          box->setChecked(value.toBool());
                      }};
    return line;
}

Row *DolphinSettingsDialog::choice(SettingsPageBase *source,
                                   const QList<QAbstractButton *> &options,
                                   const QStringList &names,
                                   const QString &title,
                                   const QString &hint)
{
    const auto current = [options] {
        for (int i = 0; i < options.size(); ++i) {
            if (options.at(i)->isChecked()) {
                return i;
            }
        }
        return 0;
    };
    const auto choose = [options](int index) {
        if (!options.at(index)->isChecked()) {
            options.at(index)->click(); // some pages listen to clicks only
        }
    };
    QString keywords;
    int length = 0;
    for (const QAbstractButton *option : options) {
        keywords += KLocalizedString::removeAcceleratorMarker(option->text()) + QLatin1Char(' ');
    }
    for (const QString &name : names) {
        length += name.size();
    }

    QWidget *control;
    std::function<void()> sync;
    if (length <= 34) {
        auto *segments = new Segments(names, this);
        connect(segments->group(), &QButtonGroup::idClicked, source, choose);
        sync = [segments, current] {
            segments->group()->button(current())->setChecked(true);
        };
        control = segments;
    } else {
        auto *box = new QComboBox;
        box->addItems(names);
        connect(box, &QComboBox::activated, source, choose);
        sync = [box, current] {
            box->setCurrentIndex(current());
        };
        control = box;
    }
    sync();
    for (const QAbstractButton *option : options) {
        connect(option, &QAbstractButton::toggled, control, [sync](bool on) {
            if (on) {
                sync();
            }
        });
    }
    Row *line = row(title, hint, control, keywords + names.join(QLatin1Char(' ')));
    for (QAbstractButton *option : options) {
        m_values << Value{source,
                          line->page,
                          option,
                          [option] {
                              return option->isChecked();
                          },
                          [option](const QVariant &value) {
                              if (value.toBool() && !option->isChecked()) {
                                  option->click();
                              }
                          }};
    }
    return line;
}

Row *DolphinSettingsDialog::combo(SettingsPageBase *source, QComboBox *box, const QString &title, const QString &hint)
{
    QString keywords;
    for (int i = 0; i < box->count(); ++i) {
        keywords += box->itemText(i) + QLatin1Char(' ');
    }
    Row *line = row(title, hint, box, keywords);
    m_values << Value{source,
                      line->page,
                      box,
                      [box] {
                          return box->currentIndex();
                      },
                      [box](const QVariant &value) {
                          box->setCurrentIndex(value.toInt());
                      }};
    return line;
}

Row *DolphinSettingsDialog::number(SettingsPageBase *source, QSpinBox *box, const QString &title, const QString &hint)
{
    Row *line = row(title, hint, box, box->specialValueText());
    m_values << Value{source,
                      line->page,
                      box,
                      [box] {
                          return box->value();
                      },
                      [box](const QVariant &value) {
                          box->setValue(value.toInt());
                      }};
    return line;
}

Row *DolphinSettingsDialog::iconSize(SettingsPageBase *source, QSlider *slider, const QString &title)
{
    auto *control = new QWidget;
    auto *layout = new QHBoxLayout(control);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    slider->setTickPosition(QSlider::NoTicks);
    slider->setAccessibleName(title);
    layout->addWidget(slider, 1);
    auto *label = new Caption({}, 12, control);
    label->setWordWrap(false);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setFixedWidth(label->fontMetrics().horizontalAdvance(QStringLiteral("256 px")) + 2);
    layout->addWidget(label);
    const auto update = [label](int level) {
        label->setText(i18nc("@label size of an icon in pixels", "%1 px", ZoomLevelInfo::iconSizeForZoomLevel(level)));
    };
    connect(slider, &QSlider::valueChanged, label, update);
    update(slider->value());
    Row *line = row(title, {}, control, slider->accessibleName());
    m_values << Value{source,
                      line->page,
                      slider,
                      [slider] {
                          return slider->value();
                      },
                      [slider](const QVariant &value) {
                          slider->setValue(value.toInt());
                      }};
    return line;
}

Row *DolphinSettingsDialog::service(SettingsPageBase *source, QAbstractItemModel *model, int index, const QIcon &icon)
{
    const QPersistentModelIndex item(model->index(index, 0));
    auto *control = new Toggle(nullptr);
    Row *line = row(item.data().toString(), {}, control, item.data(Qt::UserRole).toString(), icon);
    const auto checked = [item] {
        return item.data(Qt::CheckStateRole).value<Qt::CheckState>() == Qt::Checked;
    };
    control->setChecked(checked());
    connect(control, &QAbstractButton::clicked, model, [this, source, model, item](bool on) {
        model->setData(item, on ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
        changed(source);
    });
    connect(model, &QAbstractItemModel::dataChanged, control, [control, checked] {
        control->setChecked(checked());
    });
    m_values << Value{source, source == m_services ? m_servicesPage : m_previewsPage, control, checked, [model, item](const QVariant &value) {
                          model->setData(item, value.toBool() ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
                      }};
    return line;
}

void DolphinSettingsDialog::showTrash()
{
    if (m_trashPage >= 0) {
        showPage(m_trashPage);
    }
}

void DolphinSettingsDialog::showPage(int index)
{
    if (const auto load = std::exchange(m_pages[index].load, nullptr)) {
        load();
    }
    if (!m_search->text().isEmpty()) {
        m_leavingSearch = true;
        m_search->clear();
        m_leavingSearch = false;
    }
    m_nav->setExclusive(true);
    m_nav->button(index)->setChecked(true);
    m_title->setText(m_pages.at(index).title);
    m_stack->setCurrentIndex(index);
}

void DolphinSettingsDialog::showRow(Row *row)
{
    showPage(row->page);
    if (row->reveal) {
        row->reveal();
    }
    // the page gets its size first
    QTimer::singleShot(0, row, [this, row] {
        m_pages.at(row->page).area->ensureWidgetVisible(row, 0, 80);
        row->flash();
    });
}

void DolphinSettingsDialog::search(const QString &text)
{
    if (m_leavingSearch) {
        return;
    }
    const QStringList words = text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty()) {
        showPage(qMax(0, m_nav->checkedId()));
        return;
    }
    for (Page &page : m_pages) {
        if (const auto load = std::exchange(page.load, nullptr)) {
            load();
        }
    }
    while (QLayoutItem *item = m_resultsLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    // first those that have the words in the name
    QList<Row *> named, other;
    for (Row *row : std::as_const(m_rows)) {
        if (row->off) {
            continue;
        }
        const QString all = QStringList{row->title, row->hint, row->keywords, row->section}.join(QLatin1Char('\n'));
        const auto in = [&words](const QString &text) {
            return std::all_of(words.cbegin(), words.cend(), [&text](const QString &word) {
                return text.contains(word, Qt::CaseInsensitive);
            });
        };
        if (in(row->title)) {
            named << row;
        } else if (in(all)) {
            other << row;
        }
    }
    named += other;
    for (Row *row : std::as_const(named)) {
        const QString page = m_pages.at(row->page).title;
        auto *button = new LineButton(row->title, row->section.isEmpty() ? page : page + QStringLiteral(" › ") + row->section, m_results);
        connect(
            button,
            &QAbstractButton::clicked,
            row,
            [this, row] {
                showRow(row);
            },
            Qt::QueuedConnection); // the button is deleted by it
        m_resultsLayout->addWidget(button);
        button->show();
    }
    if (named.isEmpty()) {
        auto *nothing = new Caption(i18nc("@info", "Nothing found. Try another word."), 13, m_results);
        nothing->setContentsMargins(12, 8, 12, 8);
        m_resultsLayout->addWidget(nothing);
        nothing->show();
    }
    m_title->setText(i18nc("@title", "Search"));
    m_stack->setCurrentIndex(m_stack->count() - 1);
}

void DolphinSettingsDialog::resetPage(int index)
{
    // One page of Dolphin may stand behind several of ours. What is shown elsewhere keeps its value.
    QList<SettingsPageBase *> sources;
    for (const Value &value : std::as_const(m_values)) {
        if (value.page == index && value.source && !sources.contains(value.source)) {
            sources << value.source;
        }
    }
    m_resetting = true;
    for (SettingsPageBase *source : std::as_const(sources)) {
        QList<QVariant> kept;
        for (const Value &value : std::as_const(m_values)) {
            kept << (value.source == source && value.page != index ? value.get() : QVariant());
        }
        source->restoreDefaults();
        if (source == m_previews) { // the page forgets about its list
            QAbstractItemModel *model = m_previews->m_listView->model();
            const QStringList plugins = KIO::PreviewJob::defaultPlugins();
            for (int i = 0; i < model->rowCount(); ++i) {
                const QModelIndex item = model->index(i, 0);
                model->setData(item, plugins.contains(item.data(Qt::UserRole).toString()) ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
            }
        }
        for (int i = 0; i < kept.size(); ++i) {
            if (kept.at(i).isValid()) {
                m_values.at(i).set(kept.at(i));
            }
        }
    }
    for (const Value &value : std::as_const(m_values)) {
        if (value.page == index && !value.source) {
            value.set(0);
        }
    }
    m_resetting = false;
    for (SettingsPageBase *source : std::as_const(sources)) {
        changed(source);
    }
}

void DolphinSettingsDialog::changed(SettingsPageBase *source)
{
    if (m_resetting) {
        return;
    }
    if (!m_changed.contains(source)) {
        m_changed << source;
    }
    m_applyTimer.start();
}

void DolphinSettingsDialog::apply()
{
    m_applyTimer.stop();
    if (m_changed.isEmpty()) {
        return;
    }
    const auto pages = std::exchange(m_changed, {});
    for (SettingsPageBase *page : pages) {
        page->applySettings();
    }
    // saving the trash reports a change once more
    m_changed.clear();
    m_applyTimer.stop();

    Q_EMIT settingsChanged();

    GeneralSettings *settings = GeneralSettings::self();
    if (settings->modifiedStartupSettings()) {
        // Reset the modified startup settings hint. The changed startup settings
        // have been applied already due to emitting settingsChanged().
        settings->setModifiedStartupSettings(false);
        settings->save();
    }
}

void DolphinSettingsDialog::done(int result)
{
    setFocus(); // a field that is being edited gives its text away
    apply();
    QDialog::done(result);
}

void DolphinSettingsDialog::closeEvent(QCloseEvent *event)
{
    setFocus();
    apply();
    QDialog::closeEvent(event);
}

void DolphinSettingsDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Find)) {
        m_search->setFocus(Qt::ShortcutFocusReason);
        m_search->selectAll();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        return; // QDialog would press the first button it finds
    }
    QDialog::keyPressEvent(event);
}

bool DolphinSettingsDialog::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::EnabledChange) {
        if (auto *row = qobject_cast<QWidget *>(object->property("_vbd_row").value<QObject *>())) {
            auto *box = static_cast<QWidget *>(object);
            row->setEnabled(box->isEnabledTo(box->parentWidget()));
        }
    } else if (object == m_search && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        auto *first = m_search->text().isEmpty() || !m_resultsLayout->count() ? nullptr : dynamic_cast<LineButton *>(m_resultsLayout->itemAt(0)->widget());
        if (key == Qt::Key_Escape && !m_search->text().isEmpty()) {
            m_search->clear();
            return true;
        }
        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && first) {
            first->click();
            return true;
        }
        if (key == Qt::Key_Down) {
            (first ? static_cast<QWidget *>(first) : m_nav->checkedButton())->setFocus(Qt::TabFocusReason);
            return true;
        }
    }
    return QDialog::eventFilter(object, event);
}

#include "moc_dolphinsettingsdialog.cpp"
