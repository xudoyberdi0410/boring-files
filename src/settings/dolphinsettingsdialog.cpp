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
#include "vbdwindowsize.h"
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

namespace
{
/** The property of a check box of Dolphin with the row that shows it. */
constexpr char RowProperty[] = "_vbd_row";

/** Hides \a row while \a option is not chosen. */
void showOnlyWith(QAbstractButton *option, Row *row)
{
    const auto update = [option, row] {
        row->setOff(!option->isChecked());
    };
    QObject::connect(option, &QAbstractButton::toggled, row, update);
    update();
}

/** Puts an empty page into \a area and returns its layout. */
QVBoxLayout *createPageLayout(QScrollArea *area)
{
    auto *content = new QWidget;
    content->setMaximumWidth(ContentWidth + 32);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(16, 0, 16, 16);
    layout->setSpacing(0);
    area->setWidget(content);
    return layout;
}
}

DolphinSettingsDialog::DolphinSettingsDialog(const QUrl &url, QWidget *parent, KActionCollection *actions)
    : QDialog(parent)
    , m_sources(new QWidget(this))
    , m_nav(new QButtonGroup(this))
{
    m_sources->hide();
    m_applyTimer.setSingleShot(true);
    m_applyTimer.setInterval(200);
    connect(&m_applyTimer, &QTimer::timeout, this, &DolphinSettingsDialog::apply);

    setWindowTitle(markedTitle(i18nc("@title:window", "Settings")));

    auto *layout = bareLayout<QVBoxLayout>(this);
    layout->addWidget(createHeader());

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
    addSearchResults();

    connect(m_nav, &QButtonGroup::idClicked, this, &DolphinSettingsDialog::showPage);
    showPage(0);
    m_nav->button(0)->setFocus(Qt::MouseFocusReason);

    setMinimumSize(620, 420);
    resize(860, 640);
    create();
    restoreWindowSize(this, QStringLiteral("SettingsWindow"));
}

DolphinSettingsDialog::~DolphinSettingsDialog()
{
    saveWindowSize(this, QStringLiteral("SettingsWindow"));
}

QWidget *DolphinSettingsDialog::createHeader()
{
    auto *header = new Header(this);
    header->setFixedHeight(46);
    auto *layout = new QHBoxLayout(header);
    layout->setContentsMargins(8, 0, 6, 0);
    layout->setSpacing(0);
    m_search = createSearchField(i18nc("@info:placeholder", "Search settings"), header);
    m_search->setFixedWidth(SidebarWidth);
    m_search->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, &DolphinSettingsDialog::search);
    layout->addWidget(m_search);
    layout->addSpacing(28);
    m_title = new QLabel(header);
    m_title->setFont(pixelFont(this, 15, QFont::DemiBold));
    layout->addWidget(m_title, 1);
    addCloseButton(layout, this, &QWidget::close);
    return header;
}

/** The last page of m_stack. It has no name in the list on the left and is not in m_pages. */
void DolphinSettingsDialog::addSearchResults()
{
    auto *area = createScrollArea(m_stack);
    m_resultsLayout = createPageLayout(area);
    m_resultsLayout->setAlignment(Qt::AlignTop);
    m_results = area->widget();
    m_stack->addWidget(area);
}

// ---- The pages

void DolphinSettingsDialog::addPages(const QUrl &url, KActionCollection *actions)
{
    // These actions of the right-click menu can be switched off
    static const QStringList menuActions{QStringLiteral("add_to_places"),
                                         QStringLiteral("sort"),
                                         QStringLiteral("view_mode"),
                                         QStringLiteral("open_in_new_tab"),
                                         QStringLiteral("open_in_new_window"),
                                         QStringLiteral("open_in_split_view"),
                                         QStringLiteral("copy_location"),
                                         QStringLiteral("duplicate"),
                                         QStringLiteral("open_terminal_here"),
                                         QStringLiteral("copy_to_inactive_split_view"),
                                         QStringLiteral("move_to_inactive_split_view")};

    auto *folders = addSource(new FoldersTabsSettingsPage(m_sources));
    auto *bars = addSource(new StatusAndLocationBarsSettingsPage(m_sources, folders));
    auto *panels = addSource(new PanelSettingsPage(m_sources));
    auto *confirmations = addSource(new ConfirmationsSettingsPage(m_sources));
    auto *general = addSource(new GeneralViewSettingsPage(url, m_sources));
    auto *content = addSource(new ContentDisplayTab(m_sources));
    m_previews = addSource(new PreviewsSettingsPage(m_sources));
    m_services = addSource(new ContextMenuSettingsPage(m_sources, actions, menuActions));

    addGroup(i18nc("@title:group of settings pages", "Boring Files"));
    addWindowsPage(folders);
    addOpeningPage(general, confirmations);
    addBarsPage(bars, panels, folders);

    addGroup(i18nc("@title:group of settings pages", "Files"));
    addNamesPage(content, general);
    addViewsPage(general, url);
    addPreviewsPage();

    addGroup(i18nc("@title:group of settings pages", "Actions"));
    addServicesPage();
    addConfirmationsPage(confirmations);
    addTrashPage();
    addFeedbackPage();

    for (int i = 0; i < m_pages.size(); ++i) {
        addResetButton(i);
    }
}

void DolphinSettingsDialog::addWindowsPage(FoldersTabsSettingsPage *folders)
{
    addPage(i18nc("@title settings page", "Windows & tabs"), QStringLiteral("window-new"));
    addSection(i18nc("@title:group", "Startup"));
    addChoice(folders,
              {folders->m_rememberOpenedTabsRadioButton, folders->m_homeUrlRadioButton},
              {i18nc("@option what opens on startup", "Last session"), i18nc("@option what opens on startup", "Folder")},
              i18nc("@label", "Open Boring Files with"));
    QWidget *folderField = createStartupFolderField(folders);
    Row *folderRow = addRow(i18nc("@label:textbox", "Startup folder"), {}, folderField, QStringLiteral("home location path"));
    addValue(folders, folders->m_homeUrl);
    showOnlyWith(folders->m_homeUrlRadioButton, folderRow);
    addToggle(folders, folders->m_splitView, i18nc("@option:check", "Start with two panes"));

    addSection(i18nc("@title:group", "Tabs"));
    addToggle(folders,
              folders->m_openExternallyCalledFolderInNewTab,
              i18nc("@option:check", "Keep everything in one window"),
              i18nc("@info", "Folders opened from other programs become tabs"));
    addToggle(folders, folders->m_alwaysShowTabBar, i18nc("@option:check", "Show the tab bar even with one tab"));
    addToggle(folders, folders->m_showCloseButtonOnTabs, i18nc("@option:check", "Close button on tabs"));
    addChoice(folders,
              {folders->m_tabStyleAutoWidth, folders->m_tabStyleFixed, folders->m_tabStyleFullWidth},
              {i18nc("@option tab width", "Fit the name"), i18nc("@option tab width", "All equal"), i18nc("@option tab width", "Fill the bar")},
              i18nc("@label", "Tab width"));
    addChoice(folders,
              {folders->m_openNewTabAfterCurrentTab, folders->m_openNewTabAfterLastTab},
              {i18nc("@option where a new tab opens", "Next to current"), i18nc("@option where a new tab opens", "At the end")},
              i18nc("@label", "New tabs open"));

    addMoreOptions();
    addCombo(folders, folders->m_closeSplitComboBox, i18nc("@label:listbox", "When split view is turned off"));
    addToggle(folders,
              folders->m_showFullPathInTitlebar,
              i18nc("@option:check", "Full path in the window title"),
              i18nc("@info", "Seen on the taskbar and in the window switcher"));
}

/**
 * A text field with a menu for the folder that opens on startup.
 *
 * It is not the field of Dolphin's page itself. A new text there is checked on the disk, and that should happen when the
 * path is complete and not after every letter.
 */
QWidget *DolphinSettingsDialog::createStartupFolderField(FoldersTabsSettingsPage *folders)
{
    auto *field = new QWidget;
    auto *line = new QHBoxLayout(field);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(6);

    auto *path = new QLineEdit(field);
    path->setPlaceholderText(folders->m_homeUrl->placeholderText());
    path->setAccessibleName(i18nc("@label:textbox", "Startup folder"));
    path->setMinimumWidth(200);
    const auto setPath = [path](const QString &text) {
        if (path->text() != text) {
            path->setText(text);
            path->setCursorPosition(0); // shows the beginning of a long path, not the end
        }
    };
    setPath(folders->m_homeUrl->text());
    connect(path, &QLineEdit::editingFinished, folders, [path, folders] {
        folders->m_homeUrl->setText(path->text());
    });
    connect(folders->m_homeUrl, &QLineEdit::textChanged, path, setPath);
    line->addWidget(path, 1);

    auto *button = new QPushButton(i18nc("@action:button choose a folder", "Choose"), field);
    auto *menu = new QMenu(button);
    menu->addAction(QIcon::fromTheme(QStringLiteral("document-open-folder")),
                    i18nc("@action:inmenu", "Choose Folder…"),
                    folders,
                    &FoldersTabsSettingsPage::selectHomeUrl);
    menu->addAction(QIcon::fromTheme(QStringLiteral("go-next")),
                    i18nc("@action:inmenu", "Use Current Folder"),
                    folders,
                    &FoldersTabsSettingsPage::useCurrentLocation);
    menu->addAction(QIcon::fromTheme(QStringLiteral("go-home")),
                    i18nc("@action:inmenu", "Use Home Folder"),
                    folders,
                    &FoldersTabsSettingsPage::useDefaultLocation);
    button->setMenu(menu);
    line->addWidget(button);
    return field;
}

void DolphinSettingsDialog::addOpeningPage(GeneralViewSettingsPage *general, ConfirmationsSettingsPage *confirmations)
{
    addPage(i18nc("@title settings page", "Opening files"), QStringLiteral("document-open"));
    addSection(i18nc("@title:group", "Opening"));
    addCombo(confirmations,
             confirmations->m_confirmScriptExecution,
             i18nc("@label:listbox", "Opening a script"),
             i18nc("@info", "A file that is both a text and a program"));
    addToggle(general, general->m_openArchivesAsFolder, i18nc("@option:check", "Open archives like folders"), i18nc("@info", "Look inside without unpacking"));
    addToggle(general,
              general->m_autoExpandFolders,
              i18nc("@option:check", "Open folders while dragging"),
              i18nc("@info", "Hold the files over a folder to go into it"));

    addSection(i18nc("@title:group", "In the list of files"));
    addToggle(general,
              general->m_renameInline,
              i18nc("@option:check", "Rename right in the list"),
              i18nc("@info", "Several files at once are always renamed in a separate window"));
    addToggle(general, general->m_showSelectionToggle, i18nc("@option:check", "Selection mark when pointing at a file"));
#if HAVE_BALOO
    addToggle(general, general->m_showToolTips, i18nc("@option:check", "Details when pointing at a file"));
#endif

    addSection(i18nc("@title:group", "Empty space"));
    addCombo(general, general->m_doubleClickViewComboBox, i18nc("@label:listbox", "Double-click on empty space"));
    QLineEdit *command = general->m_doubleClickViewCustomAction;
    Row *commandRow = addRow(i18nc("@label:textbox", "Command"), general->m_doubleClickViewCustomActionInfo->text(), command);
    addValue(general, command);
    // Dolphin's page shows the field only for a command of the user, so the row has to be hidden in the same cases
    const auto updateCommand = [commandRow, general] {
        constexpr int customCommand = 1;
        commandRow->setOff(general->m_doubleClickViewComboBox->currentIndex() != customCommand);
    };
    connect(general->m_doubleClickViewComboBox, &QComboBox::currentIndexChanged, commandRow, updateCommand);
    updateCommand();
}

void DolphinSettingsDialog::addBarsPage(StatusAndLocationBarsSettingsPage *bars, PanelSettingsPage *panels, FoldersTabsSettingsPage *folders)
{
    addPage(i18nc("@title settings page", "Bars & panels"), QStringLiteral("sidebar-show-symbolic"));
    addSection(i18nc("@title:group", "Address bar"));
    addToggle(bars, bars->m_showFullPath, i18nc("@option:check", "Show the full path"), i18nc("@info", "From the root of the disk, not from Home"));
    addToggle(bars, bars->m_editableUrl, i18nc("@option:check", "Always a text field"), i18nc("@info", "Otherwise a click on the empty part starts typing"));

    addSection(i18nc("@title:group", "Other bars"));
    addChoice(bars,
              {bars->m_showStatusBarFullWidth, bars->m_showStatusBarSmall, bars->m_disableStatusBar},
              {i18nc("@option status bar", "Full"), i18nc("@option status bar", "Small"), i18nc("@option status bar", "Off")},
              i18nc("@label", "Status bar"));
    addToggle(bars, bars->m_showZoomSlider, i18nc("@option:check", "Icon size slider in the status bar"));
    addToggle(folders, folders->m_filterBar, i18nc("@option:check", "Filter bar in new windows"));

#if HAVE_BALOO
    addSection(i18nc("@title:group", "Information panel"));
    addToggle(panels, panels->m_showPreview, i18nc("@option:check", "Preview"));
    addToggle(panels, panels->m_autoPlayMedia, i18nc("@option:check", "Play music and videos at once"));
    addToggle(panels,
              panels->m_showHovered,
              i18nc("@option:check", "Follow the pointer"),
              i18nc("@info", "Shows the file under the pointer, not only the selected one"));
    addChoice(panels,
              {panels->m_dateFormatLong, panels->m_dateFormatShort},
              {i18nc("@option date format", "Long"), i18nc("@option date format", "Short")},
              i18nc("@label", "Dates"));
#endif

    addSection(i18nc("@title:group", "Folders panel"));
    addToggle(panels,
              panels->m_limitFoldersPanelToHome,
              i18nc("@option:check", "Start from Home"),
              i18nc("@info", "Other disks appear when you leave the home folder"));
}

void DolphinSettingsDialog::addNamesPage(ContentDisplayTab *content, GeneralViewSettingsPage *general)
{
    addPage(i18nc("@title settings page", "Names & columns"), QStringLiteral("view-list-text"));
    addSection(i18nc("@title:group", "Names"));
    addChoice(content,
              {content->m_naturalSorting, content->m_caseInsensitiveSorting, content->m_caseSensitiveSorting},
              {i18nc("@option sorting of names", "By number: 1, 2, 10"),
               i18nc("@option sorting of names", "By letter: 1, 10, 2"),
               i18nc("@option sorting of names", "By letter, capitals first")},
              i18nc("@label", "Order of names"));
    addChoice(content,
              {content->m_elideMiddle, content->m_elideEnding},
              {i18nc("@option long names", "Some very… name.txt"), i18nc("@option long names", "Some very long….txt")},
              i18nc("@label", "Long names"));
    addToggle(general,
              general->m_hideXtrashFiles,
              i18nc("@option:check", "Hide backup copies too"),
              i18nc("@info", "Files like notes.txt~ and notes.bak disappear with the hidden ones"));

    addSection(i18nc("@title:group", "Columns"));
    addChoice(content,
              {content->m_numberOfItems, content->m_sizeOfContents, content->m_noDirectorySize},
              {i18nc("@option size of a folder", "Items"), i18nc("@option size of a folder", "Size"), i18nc("@option size of a folder", "Nothing")},
              i18nc("@label", "For folders show"));
    Row *depthRow = addNumber(content,
                              content->m_recursiveDirectorySizeLimit,
                              i18nc("@label:spinbox", "Count the size"),
                              i18nc("@info", "Deeper is more exact but slower"));
    showOnlyWith(content->m_sizeOfContents, depthRow);
    // Dolphin's page does not report a change of this option, and it would not be saved
    connect(content->m_sizeOfContents, &QAbstractButton::toggled, content, &SettingsPageBase::changed);
    addChoice(content,
              {content->m_useRelatetiveDates, content->m_useShortDates},
              {i18nc("@option date style", "Today, yesterday"), i18nc("@option date style", "Exact")},
              i18nc("@label", "Dates"));

    addMoreOptions();
    addChoice(content,
              {content->m_useSymbolicPermissions, content->m_useNumericPermissions, content->m_useCombinedPermissions},
              {QStringLiteral("rwxr-xr-x"), QStringLiteral("755"), i18nc("@option permissions style", "Both")},
              i18nc("@label", "Permissions"));
}

void DolphinSettingsDialog::addViewsPage(GeneralViewSettingsPage *general, const QUrl &url)
{
    addPage(i18nc("@title settings page", "Views"), QStringLiteral("view-list-icons"));
    addSection(i18nc("@title:group", "All folders"));
    addChoice(general,
              {general->m_globalViewProps, general->m_localViewProps},
              {i18nc("@option view of folders", "Same for all"), i18nc("@option view of folders", "Own for each")},
              i18nc("@label", "View of folders"),
              i18nc("@info", "Its own view is remembered inside the folder"));
    addToggle(general, general->m_dynamicView, i18nc("@option:check", "Icons for folders with photos and videos"));

    addSection(i18nc("@title:group", "Look of a view"));
    // The same order as in ViewSettingsTab::Mode
    const QStringList names{i18nc("@option view", "Icons"),
                            i18nc("@option view", "Compact"),
                            i18nc("@option view", "Details"),
                            i18nc("@option view", "Columns")};
    auto *modes = new Segments(names, this);
    auto *line = new QHBoxLayout;
    line->setContentsMargins(12, 4, 12, 8);
    line->addWidget(modes);
    m_next.layout->addLayout(line);

    // All views have their rows on the page, but only those of the chosen one are visible
    const Position pageEnd = m_next;
    for (int i = 0; i < names.size(); ++i) {
        auto *box = new QWidget;
        pageEnd.layout->addWidget(box);
        QAbstractButton *button = modes->group()->button(i);
        m_next.layout = bareLayout<QVBoxLayout>(box);
        m_next.section = names.at(i);
        m_next.reveal = [button] {
            button->click();
        };
        addViewRows(addSource(new ViewSettingsTab(static_cast<ViewSettingsTab::Mode>(i), m_sources)));
        box->hide();
        connect(button, &QAbstractButton::toggled, box, &QWidget::setVisible);
    }
    m_next = pageEnd;

    // The view that is open now comes first
    ViewSettingsTab::Mode mode = ViewSettingsTab::IconsMode;
    switch (ViewProperties(url).viewMode()) {
    case DolphinView::IconsView:
        break;
    case DolphinView::CompactView:
        mode = ViewSettingsTab::CompactMode;
        break;
    case DolphinView::DetailsView:
        mode = ViewSettingsTab::DetailsMode;
        break;
    case DolphinView::ColumnsView:
        mode = ViewSettingsTab::ColumnsViewMode;
        break;
    }
    modes->group()->button(mode)->setChecked(true);
}

void DolphinSettingsDialog::addViewRows(ViewSettingsTab *tab)
{
    // Dolphin's page shows the size in a tooltip while the slider moves. Here it is written next to the slider
    disconnect(tab->m_defaultSizeSlider, &QSlider::valueChanged, tab, &ViewSettingsTab::slotDefaultSliderMoved);
    disconnect(tab->m_previewSizeSlider, &QSlider::valueChanged, tab, &ViewSettingsTab::slotPreviewSliderMoved);
    addIconSize(tab, tab->m_defaultSizeSlider, i18nc("@label:slider", "Icon size"));
    addIconSize(tab, tab->m_previewSizeSlider, i18nc("@label:slider", "Icon size with previews"));

    switch (tab->m_mode) {
    case ViewSettingsTab::IconsMode:
        addCombo(tab, tab->m_widthBox, i18nc("@label:listbox", "Width of names"));
        addCombo(tab, tab->m_maxLinesBox, i18nc("@label:listbox", "Lines in a name"));
        addToggle(tab, tab->m_compactSpacing, i18nc("@option:check", "Closer together"), tab->m_compactSpacing->toolTip());
        break;
    case ViewSettingsTab::CompactMode:
        addCombo(tab, tab->m_widthBox, i18nc("@label:listbox", "Width of names"));
        break;
    case ViewSettingsTab::DetailsMode:
        addToggle(tab, tab->m_expandableFolders, i18nc("@option:check", "Arrows that open a folder in place"));
        addChoice(tab,
                  {tab->m_entireRow, tab->m_iconAndNameOnly},
                  {i18nc("@option where a click works", "Whole row"), i18nc("@option where a click works", "Name only")},
                  i18nc("@label", "A click works on"));
        break;
    case ViewSettingsTab::ColumnsViewMode:
        addCombo(tab, tab->m_columnWidthBox, i18nc("@label:listbox", "Width of columns"));
        break;
    }

    DolphinFontRequester *font = tab->m_fontRequester;
    addRow(i18nc("@label:listbox", "Font"), {}, font, QStringLiteral("label"));
    addValue(
        tab,
        font,
        [font] {
            return QVariantList{font->mode(), font->customFont()};
        },
        [font](const QVariant &value) {
            font->setCustomFont(value.toList().at(1).value<QFont>());
            font->setMode(static_cast<DolphinFontRequester::Mode>(value.toList().at(0).toInt()));
        });
    tab->m_fontWarningLabel->setContentsMargins(12, 0, 12, 6);
    m_next.layout->addWidget(tab->m_fontWarningLabel);
}

void DolphinSettingsDialog::addPreviewsPage()
{
    m_previewsPage = addPage(i18nc("@title settings page", "Previews"), QStringLiteral("view-preview"));
    addSection(i18nc("@title:group", "Where"));
    addNumber(m_previews, m_previews->m_localFileSizeBox, i18nc("@label:spinbox", "On this computer"));
    addNumber(m_previews, m_previews->m_remoteFileSizeBox, i18nc("@label:spinbox", "On the network"), i18nc("@info", "Every preview has to be downloaded"));
    addToggle(m_previews, m_previews->m_enableRemoteFolderThumbnail, i18nc("@option:check", "Folders on the network"));
    m_previewsLayout = new QVBoxLayout;
    m_next.layout->addLayout(m_previewsLayout);
    m_pages.last().load = [this] {
        fillPreviews();
    };
}

/** The page for the right-click menu. */
void DolphinSettingsDialog::addServicesPage()
{
    m_servicesPage = addPage(i18nc("@title settings page", "Right-click menu"), QStringLiteral("open-menu"));
    auto *line = new QHBoxLayout;
    line->setContentsMargins(12, 12, 12, 0);
    line->setSpacing(8);
    const auto buttons = m_services->findChildren<QPushButton *>();
    for (QPushButton *button : buttons) {
        line->addWidget(button);
    }
    line->addStretch(1);
    m_next.layout->addLayout(line);
    m_servicesLayout = new QVBoxLayout;
    m_next.layout->addLayout(m_servicesLayout);
    m_pages.last().load = [this] {
        fillServices();
    };
}

void DolphinSettingsDialog::addConfirmationsPage(ConfirmationsSettingsPage *confirmations)
{
    addPage(i18nc("@title settings page", "Confirmations"), QStringLiteral("help-contents"));
    addSection(i18nc("@title:group", "Ask before"));
    addToggle(confirmations, confirmations->m_confirmDelete, i18nc("@option:check ask before", "Deleting forever"));
    addToggle(confirmations, confirmations->m_confirmEmptyTrash, i18nc("@option:check ask before", "Emptying the trash"));
    addToggle(confirmations,
              confirmations->m_confirmMoveToTrash,
              i18nc("@option:check ask before", "Moving to the trash"),
              i18nc("@info", "Files can be restored from there"));
    addToggle(confirmations,
              confirmations->m_confirmRenameFileType,
              i18nc("@option:check ask before", "Changing the type of a file"),
              i18nc("@info", "When the new name ends differently: .jpg, .png"));
    addToggle(confirmations,
              confirmations->m_confirmHide,
              i18nc("@option:check ask before", "Hiding a file"),
              i18nc("@info", "When the new name starts with a dot"));

    addSection(i18nc("@title:group", "Ask in Boring Files before"));
    addToggle(confirmations, confirmations->m_confirmClosingMultipleTabs, i18nc("@option:check ask before", "Closing a window with several tabs"));
#if HAVE_TERMINAL
    addToggle(confirmations,
              confirmations->m_confirmClosingTerminalRunningProgram,
              i18nc("@option:check ask before", "Closing a terminal where a program is running"));
#endif
    addToggle(confirmations, confirmations->m_confirmOpenManyFolders, i18nc("@option:check ask before", "Opening many folders at once"));
    addToggle(confirmations, confirmations->m_confirmOpenManyTerminals, i18nc("@option:check ask before", "Opening many terminals at once"));
    Row *adminRow = addToggle(confirmations, confirmations->m_confirmRisksOfActingAsAdmin, i18nc("@option:check ask before", "Acting as an administrator"));
    adminRow->setOff(!KProtocolInfo::isKnownProtocol(QStringLiteral("admin")));
}

void DolphinSettingsDialog::addTrashPage()
{
#ifndef Q_OS_WIN
    if (!KAuthorized::authorizeControlModule(QStringLiteral("kcmtrash.desktop"))) {
        return;
    }
    auto *trash = addSource(new TrashSettingsPage(m_sources));
    m_trashPage = addPage(i18nc("@title settings page", "Trash"), QStringLiteral("edit-delete"));

    auto *layout = new QVBoxLayout;
    m_next.layout->addLayout(layout);
    fillTrash(trash, layout, 40);
#endif
}

void DolphinSettingsDialog::fillTrash(TrashSettingsPage *trash, QVBoxLayout *layout, int attempts)
{
    QWidget *kioPage = trash->m_kcm ? trash->m_kcm->widget() : nullptr;
    if (!kioPage) {
        return;
    }
    // The page belongs to KIO and its controls have no names, so they are told apart by their classes
    const auto checkBoxes = kioPage->findChildren<QCheckBox *>();
    auto *days = kioPage->findChild<QSpinBox *>();
    auto *percent = kioPage->findChild<QDoubleSpinBox *>();
    auto *whenFull = kioPage->findChild<QComboBox *>();
    const bool complete = checkBoxes.size() == 2 && days && percent && whenFull;
    if (!complete && attempts > 0) { // KIO creates the controls a moment after the page
        QTimer::singleShot(50, trash, [this, trash, layout, attempts] {
            fillTrash(trash, layout, attempts - 1);
        });
        return;
    }
    if (!complete) { // the page looks different in this version of KIO, so it is shown as it is
        layout->addWidget(kioPage);
        return;
    }

    const Position before = std::exchange(m_next, Position{m_trashPage, layout, {}, {}});
    addSection(i18nc("@title:group", "Cleaning"));
    if (auto *disks = kioPage->findChild<QListWidget *>(); disks && disks->count() > 1) {
        auto *box = new QComboBox;
        for (int i = 0; i < disks->count(); ++i) {
            box->addItem(disks->item(i)->text());
        }
        box->setCurrentIndex(disks->currentRow());
        connect(box, &QComboBox::currentIndexChanged, disks, [disks](int index) {
            disks->setCurrentRow(index);
        });
        addRow(i18nc("@label:listbox", "Disk"), i18nc("@info", "Every disk has a trash of its own"), box);
    }
    // On the page of KIO each of the two check boxes is in one line with its number
    QCheckBox *cleanByAge = checkBoxes.at(0);
    QCheckBox *limitSize = checkBoxes.at(1);
    addToggle(trash, cleanByAge, i18nc("@option:check", "Delete old files by themselves"));
    showOnlyWith(cleanByAge, addNumber(trash, days, i18nc("@label:spinbox", "Older than")));
    addToggle(trash, limitSize, i18nc("@option:check", "Limit the size"));
    showOnlyWith(limitSize, addRow(i18nc("@label:spinbox", "Part of the disk"), {}, percent));
    addValue(
        trash,
        percent,
        [percent] {
            return percent->value();
        },
        [percent](const QVariant &value) {
            percent->setValue(value.toDouble());
        });
    showOnlyWith(limitSize, addCombo(trash, whenFull, i18nc("@label:listbox", "When the trash is full")));
    m_next = before;
}

void DolphinSettingsDialog::addFeedbackPage()
{
#if HAVE_KUSERFEEDBACK
    auto *provider = DolphinFeedbackProvider::instance();
    if (!provider->isEnabled()) {
        return;
    }
    using Provider = KUserFeedback::Provider;
    addPage(i18nc("@title settings page", "Privacy"), QStringLiteral("object-locked"));
    addSection(i18nc("@title:group", "Help the developers of Dolphin"));

    auto *telemetry = new QComboBox;
    telemetry->addItem(i18nc("@option what is sent", "Nothing"), Provider::NoTelemetry);
    telemetry->addItem(i18nc("@option what is sent", "About the system"), Provider::BasicSystemInformation);
    telemetry->addItem(i18nc("@option what is sent", "And how often it is used"), Provider::BasicUsageStatistics);
    telemetry->addItem(i18nc("@option what is sent", "And system details"), Provider::DetailedSystemInformation);
    telemetry->addItem(i18nc("@option what is sent", "And what is used"), Provider::DetailedUsageStatistics);
    telemetry->setCurrentIndex(telemetry->findData(provider->telemetryMode()));
    connect(telemetry, &QComboBox::currentIndexChanged, this, [telemetry, provider] {
        provider->setTelemetryMode(static_cast<Provider::TelemetryMode>(telemetry->currentData().toInt()));
    });
    addRow(i18nc("@label:listbox", "Send"), i18nc("@info", "Without names, files and addresses"), telemetry, QStringLiteral("telemetry statistics feedback"));
    addValue(nullptr, telemetry);

    auto *surveys = new QComboBox; // with the days between two surveys
    surveys->addItem(i18nc("@option surveys", "Never"), -1);
    surveys->addItem(i18nc("@option surveys", "Now and then"), 90);
    surveys->addItem(i18nc("@option surveys", "Always"), 0);
    surveys->setCurrentIndex(qMax(0, surveys->findData(provider->surveyInterval())));
    connect(surveys, &QComboBox::currentIndexChanged, this, [surveys, provider] {
        provider->setSurveyInterval(surveys->currentData().toInt());
    });
    addRow(i18nc("@label:listbox", "Take part in surveys"), {}, surveys);
    addValue(nullptr, surveys);

    auto *details = new QPushButton(i18nc("@action:button", "Show…"));
    connect(details, &QPushButton::clicked, this, [this, telemetry, surveys] {
        showFeedbackDetails(telemetry, surveys);
    });
    addRow(i18nc("@label", "What exactly is sent"), {}, details);
#endif
}

/** Opens the window of KUserFeedback with everything that is sent. What is chosen there is taken over by the two boxes. */
void DolphinSettingsDialog::showFeedbackDetails(QComboBox *telemetry, QComboBox *surveys)
{
#if HAVE_KUSERFEEDBACK
    auto *dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(i18nc("@title:window", "What Is Sent"));
    auto *layout = new QVBoxLayout(dialog);
    auto *widget = new KUserFeedback::FeedbackConfigWidget(dialog);
    widget->setFeedbackProvider(DolphinFeedbackProvider::instance());
    layout->addWidget(widget);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    layout->addWidget(buttons);
    connect(widget, &KUserFeedback::FeedbackConfigWidget::configurationChanged, this, [widget, telemetry, surveys] {
        telemetry->setCurrentIndex(telemetry->findData(widget->telemetryMode()));
        surveys->setCurrentIndex(qMax(0, surveys->findData(widget->surveyInterval())));
    });
    dialog->resize(560, 480);
    dialog->open();
#else
    Q_UNUSED(telemetry)
    Q_UNUSED(surveys)
#endif
}

void DolphinSettingsDialog::addResetButton(int page)
{
    auto *button = new QPushButton(i18nc("@action:button", "Reset this page"));
    button->setFlat(true);
    connect(button, &QPushButton::clicked, this, [this, page] {
        resetPage(page);
    });
    auto *line = new QHBoxLayout;
    line->setContentsMargins(4, 20, 12, 0);
    line->addWidget(button);
    line->addStretch(1);
    m_pages.at(page).layout->addLayout(line);
    m_pages.at(page).layout->addStretch(1);
}

// ---- The two long lists

void DolphinSettingsDialog::fillServices()
{
    if (!m_services->m_initialized) {
        QShowEvent event;
        m_services->showEvent(&event); // Dolphin's page reads the list when it is shown
    }
    ServiceModel *model = m_services->m_serviceModel;
    QList<int> own, addedByPrograms, versionControl;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QString id = model->index(i, 0).data(ServiceModel::DesktopEntryNameRole).toString();
        if (id == QLatin1String("_delete") || id == QLatin1String("_copy_to_move_to") || m_services->m_actionIds.contains(id)) {
            own << i;
        } else if (id.startsWith(QLatin1String("_version_control_"))) {
            versionControl << i;
        } else {
            addedByPrograms << i;
        }
    }

    const Position before = std::exchange(m_next, Position{m_servicesPage, m_servicesLayout, {}, {}});
    const auto addServices = [this, model](const QString &title, QList<int> indexes) {
        if (indexes.isEmpty()) {
            return;
        }
        std::sort(indexes.begin(), indexes.end(), [model](int a, int b) {
            return model->index(a, 0).data().toString().localeAwareCompare(model->index(b, 0).data().toString()) < 0;
        });
        addSection(title);
        for (const int i : std::as_const(indexes)) {
            addService(m_services, model, i, model->index(i, 0).data(Qt::DecorationRole).value<QIcon>());
        }
    };
    addServices(i18nc("@title:group", "Of Boring Files"), own);
    addServices(i18nc("@title:group", "Added by programs"), addedByPrograms);
    addServices(i18nc("@title:group", "Version control"), versionControl);
    m_next = before;

    // The button "Download Services…" changes the list
    connect(model, &QAbstractItemModel::modelReset, this, &DolphinSettingsDialog::reloadServices);
    connect(model, &QAbstractItemModel::rowsRemoved, this, &DolphinSettingsDialog::reloadServices);
    connect(model, &QAbstractItemModel::rowsInserted, this, &DolphinSettingsDialog::reloadServices);
}

/** Creates the rows of the right-click menu anew. The model reports every line it changes, but this is done once for all. */
void DolphinSettingsDialog::reloadServices()
{
    if (m_pages.at(m_servicesPage).load) {
        return; // already waits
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
        clearLayout(m_servicesLayout);
        m_services->m_serviceModel->clear();
        m_services->m_initialized = false;
        showPage(m_servicesPage);
    });
}

void DolphinSettingsDialog::fillPreviews()
{
    static const QStringList commonPlugins{QStringLiteral("imagethumbnail"),
                                           QStringLiteral("jpegthumbnail"),
                                           QStringLiteral("svgthumbnail"),
                                           QStringLiteral("ffmpegthumbs"),
                                           QStringLiteral("audiothumbnail"),
                                           QStringLiteral("gsthumbnail"),
                                           QStringLiteral("opendocumentthumbnail"),
                                           QStringLiteral("textthumbnail"),
                                           QStringLiteral("directorythumbnail")};
    QShowEvent event;
    m_previews->showEvent(&event); // Dolphin's page reads the list when it is shown
    QAbstractItemModel *model = m_previews->m_listView->model();
    QList<int> common, rare;
    for (int i = 0; i < model->rowCount(); ++i) {
        const bool isCommon = commonPlugins.contains(model->index(i, 0).data(Qt::UserRole).toString());
        (isCommon ? common : rare) << i;
    }

    const Position before = std::exchange(m_next, Position{m_previewsPage, m_previewsLayout, {}, {}});
    addSection(i18nc("@title:group", "What"));
    for (const int i : std::as_const(common)) {
        addService(m_previews, model, i, {});
    }
    if (!rare.isEmpty()) {
        addSection(i18nc("@title:group", "Rare kinds of files"));
        for (const int i : std::as_const(rare)) {
            addService(m_previews, model, i, {});
        }
    }
    m_next = before;
}

// ---- The parts of a page

template<typename T>
T *DolphinSettingsDialog::addSource(T *page)
{
    connect(page, &SettingsPageBase::changed, this, [this, page] {
        scheduleApply(page);
    });
    return page;
}

void DolphinSettingsDialog::addGroup(const QString &title)
{
    auto *label = new Caption(title, 11, this);
    label->setFont(pixelFont(this, 11, QFont::DemiBold));
    label->setContentsMargins(12, m_pages.isEmpty() ? 6 : 12, 12, 4);
    m_navLayout->addWidget(label);
}

int DolphinSettingsDialog::addPage(const QString &title, const QString &iconName)
{
    const int index = m_pages.size();
    auto *button = new NavButton(title, iconName, this);
    m_nav->addButton(button, index);
    m_navLayout->addWidget(button);

    QScrollArea *area = createScrollArea(m_stack);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QVBoxLayout *layout = createPageLayout(area);
    shareMarginWithScrollBar(area, layout);
    m_stack->addWidget(area);
    m_pages << Page{title, area, layout, {}};
    m_next = Position{index, layout, {}, {}};
    return index;
}

void DolphinSettingsDialog::addSection(const QString &title)
{
    auto *label = new QLabel(title);
    label->setFont(pixelFont(this, 13, QFont::DemiBold));
    // The two long lists have a layout of their own below other things, so they never are at the top of the page
    const bool atTop = m_next.layout->isEmpty() && m_next.layout != m_servicesLayout && m_next.layout != m_previewsLayout;
    label->setContentsMargins(12, atTop ? 6 : 20, 12, 4);
    m_next.layout->addWidget(label);
    m_next.section = title;
}

void DolphinSettingsDialog::addMoreOptions()
{
    LineButton *button = createMoreButton(i18nc("@action:button", "More options"), i18nc("@action:button", "Fewer options"), nullptr);
    auto *line = new QHBoxLayout;
    line->setContentsMargins(12, 20, 12, 8);
    line->addWidget(button);
    m_next.layout->addLayout(line);
    auto *box = new QWidget;
    box->hide();
    m_next.layout->addWidget(box);
    QScrollArea *area = m_pages.at(m_next.page).area;
    connect(button, &QAbstractButton::toggled, box, [box, area](bool on) {
        box->setVisible(on);
        if (on) {
            // The page has to grow first
            QTimer::singleShot(30, area, [area, box] {
                area->ensureVisible(0, box->geometry().bottom(), 0, 8);
            });
        }
    });
    m_next.layout = bareLayout<QVBoxLayout>(box);
    m_next.section = i18nc("@action:button", "More options");
    m_next.reveal = [button] {
        button->setChecked(true);
    };
}

Row *DolphinSettingsDialog::addRow(const QString &title, const QString &hint, QWidget *control, const QString &keywords, const QIcon &icon)
{
    auto *row = new Row(title, hint, control, icon);
    row->keywords = keywords;
    row->section = m_next.section;
    row->page = m_next.page;
    row->reveal = m_next.reveal;
    m_next.layout->addWidget(row);
    if (control) {
        control->show(); // Dolphin's page may have hidden it
    }
    m_rows << row;
    return row;
}

void DolphinSettingsDialog::addValue(SettingsPageBase *source,
                                     QObject *control,
                                     const std::function<QVariant()> &get,
                                     const std::function<void(const QVariant &)> &set)
{
    m_values << Value{source, m_next.page, control, get, set};
}

void DolphinSettingsDialog::addValue(SettingsPageBase *source, QLineEdit *field)
{
    addValue(
        source,
        field,
        [field] {
            return field->text();
        },
        [field](const QVariant &value) {
            field->setText(value.toString());
        });
}

void DolphinSettingsDialog::addValue(SettingsPageBase *source, QComboBox *box)
{
    addValue(
        source,
        box,
        [box] {
            return box->currentIndex();
        },
        [box](const QVariant &value) {
            box->setCurrentIndex(value.toInt());
        });
}

Row *DolphinSettingsDialog::addToggle(SettingsPageBase *source, QCheckBox *box, const QString &title, const QString &hint)
{
    auto *control = new Toggle(nullptr);
    Row *line = addRow(title, hint, control, KLocalizedString::removeAcceleratorMarker(box->text()));
    if (hint.isEmpty()) {
        line->setToolTip(box->toolTip());
    }
    control->setChecked(box->isChecked());
    line->setEnabled(box->isEnabledTo(box->parentWidget()));
    connect(control, &QAbstractButton::clicked, box, [control, box](bool on) {
        if (box->isChecked() != on) {
            box->click();
        }
        control->setChecked(box->isChecked()); // Dolphin's page may have refused the change
    });
    connect(box, &QAbstractButton::toggled, control, &QAbstractButton::setChecked);
    // eventFilter() disables the row together with the box
    box->setProperty(RowProperty, QVariant::fromValue<QObject *>(line));
    box->installEventFilter(this);
    addValue(
        source,
        box,
        [box] {
            return box->isChecked();
        },
        [box](const QVariant &value) {
            box->setChecked(value.toBool());
        });
    return line;
}

Row *DolphinSettingsDialog::addChoice(SettingsPageBase *source,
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
            options.at(index)->click(); // and not setChecked(): some of Dolphin's pages only notice a click
        }
    };

    // Short names fit side by side, longer ones go into a list
    constexpr int maxLengthSideBySide = 34;
    QWidget *control;
    std::function<void()> sync; // shows the current option in the control
    if (names.join(QString()).size() <= maxLengthSideBySide) {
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

    QString keywords;
    for (const QAbstractButton *option : options) {
        keywords += KLocalizedString::removeAcceleratorMarker(option->text()) + QLatin1Char(' ');
    }
    Row *line = addRow(title, hint, control, keywords + names.join(QLatin1Char(' ')));
    for (QAbstractButton *option : options) {
        addValue(
            source,
            option,
            [option] {
                return option->isChecked();
            },
            [option](const QVariant &value) {
                if (value.toBool() && !option->isChecked()) {
                    option->click();
                }
            });
    }
    return line;
}

Row *DolphinSettingsDialog::addCombo(SettingsPageBase *source, QComboBox *box, const QString &title, const QString &hint)
{
    QString keywords;
    for (int i = 0; i < box->count(); ++i) {
        keywords += box->itemText(i) + QLatin1Char(' ');
    }
    Row *line = addRow(title, hint, box, keywords);
    addValue(source, box);
    return line;
}

Row *DolphinSettingsDialog::addNumber(SettingsPageBase *source, QSpinBox *box, const QString &title, const QString &hint)
{
    Row *line = addRow(title, hint, box, box->specialValueText());
    addValue(
        source,
        box,
        [box] {
            return box->value();
        },
        [box](const QVariant &value) {
            box->setValue(value.toInt());
        });
    return line;
}

Row *DolphinSettingsDialog::addIconSize(SettingsPageBase *source, QSlider *slider, const QString &title)
{
    auto *control = new QWidget;
    auto *layout = bareLayout<QHBoxLayout>(control);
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
    Row *line = addRow(title, {}, control, slider->accessibleName());
    addValue(
        source,
        slider,
        [slider] {
            return slider->value();
        },
        [slider](const QVariant &value) {
            slider->setValue(value.toInt());
        });
    return line;
}

Row *DolphinSettingsDialog::addService(SettingsPageBase *source, QAbstractItemModel *model, int index, const QIcon &icon)
{
    const QPersistentModelIndex item(model->index(index, 0));
    auto *control = new Toggle(nullptr);
    Row *line = addRow(item.data().toString(), {}, control, item.data(Qt::UserRole).toString(), icon);
    const auto isChecked = [item] {
        return item.data(Qt::CheckStateRole).value<Qt::CheckState>() == Qt::Checked;
    };
    const auto setChecked = [model, item](const QVariant &on) {
        model->setData(item, on.toBool() ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
    };
    control->setChecked(isChecked());
    connect(control, &QAbstractButton::clicked, model, [this, source, setChecked](bool on) {
        setChecked(on);
        scheduleApply(source); // Dolphin's pages do not report a change of their lists
    });
    connect(model, &QAbstractItemModel::dataChanged, control, [control, isChecked] {
        control->setChecked(isChecked());
    });
    addValue(source, control, isChecked, setChecked);
    return line;
}

// ---- Showing and searching

void DolphinSettingsDialog::showTrash()
{
    if (m_trashPage >= 0) {
        showPage(m_trashPage);
    }
}

void DolphinSettingsDialog::loadPage(Page &page)
{
    if (const auto load = std::exchange(page.load, nullptr)) {
        load();
    }
}

void DolphinSettingsDialog::showPage(int index)
{
    loadPage(m_pages[index]);
    if (!m_search->text().isEmpty()) {
        m_leavingSearch = true; // or search() would open the page that was open before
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
    // The page has to get its size first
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
        loadPage(page);
    }
    clearLayout(m_resultsLayout);
    const QList<Row *> rows = findRows(words);
    for (Row *row : rows) {
        const QString page = m_pages.at(row->page).title;
        auto *button = new LineButton(row->title, row->section.isEmpty() ? page : page + QStringLiteral(" › ") + row->section, m_results);
        // Queued, because showing the row clears the search and so deletes the button that has been clicked
        connect(
            button,
            &QAbstractButton::clicked,
            row,
            [this, row] {
                showRow(row);
            },
            Qt::QueuedConnection);
        m_resultsLayout->addWidget(button);
        button->show();
    }
    if (rows.isEmpty()) {
        auto *nothing = new Caption(i18nc("@info", "Nothing found. Try another word."), 13, m_results);
        nothing->setContentsMargins(12, 8, 12, 8);
        m_resultsLayout->addWidget(nothing);
        nothing->show();
    }
    m_title->setText(i18nc("@title", "Search"));
    m_stack->setCurrentIndex(m_stack->count() - 1);
}

QList<Row *> DolphinSettingsDialog::findRows(const QStringList &words) const
{
    const auto hasAllWords = [&words](const QString &text) {
        return std::all_of(words.cbegin(), words.cend(), [&text](const QString &word) {
            return text.contains(word, Qt::CaseInsensitive);
        });
    };
    QList<Row *> foundByTitle, foundByOther;
    for (Row *row : m_rows) {
        if (row->off) {
            continue;
        }
        if (hasAllWords(row->title)) {
            foundByTitle << row;
        } else if (hasAllWords(QStringList{row->title, row->hint, row->keywords, row->section}.join(QLatin1Char('\n')))) {
            foundByOther << row;
        }
    }
    return foundByTitle + foundByOther;
}

// ---- Saving

void DolphinSettingsDialog::resetPage(int index)
{
    QList<SettingsPageBase *> sources;
    for (const Value &value : std::as_const(m_values)) {
        if (value.page == index && value.source && !sources.contains(value.source)) {
            sources << value.source;
        }
    }
    m_resetting = true;
    for (SettingsPageBase *source : std::as_const(sources)) {
        restoreDefaults(source, index);
    }
    for (const Value &value : std::as_const(m_values)) {
        if (value.page == index && !value.source) { // a box for the feedback, its first line is the default
            value.set(0);
        }
    }
    m_resetting = false;
    for (SettingsPageBase *source : std::as_const(sources)) {
        scheduleApply(source);
    }
}

void DolphinSettingsDialog::restoreDefaults(SettingsPageBase *source, int index)
{
    // Dolphin's page resets all its settings, also those that we show on other pages. These get their values back.
    QList<QVariant> kept;
    for (const Value &value : std::as_const(m_values)) {
        kept << (value.source == source && value.page != index ? value.get() : QVariant());
    }
    source->restoreDefaults();
    if (source == m_previews) { // it does not reset its list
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

void DolphinSettingsDialog::scheduleApply(SettingsPageBase *source)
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
    // The page of the trash reports a change while it is saved. That one needs no saving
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

// ---- Events

void DolphinSettingsDialog::done(int result)
{
    setFocus(); // takes the focus from a text field, which then passes its new text on
    apply();
    QDialog::done(result);
}

void DolphinSettingsDialog::closeEvent(QCloseEvent *event)
{
    setFocus(); // see done()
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
        return; // QDialog would click the first button it finds
    }
    QDialog::keyPressEvent(event);
}

bool DolphinSettingsDialog::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::EnabledChange) {
        if (auto *row = qobject_cast<QWidget *>(object->property(RowProperty).value<QObject *>())) {
            auto *box = static_cast<QWidget *>(object);
            row->setEnabled(box->isEnabledTo(box->parentWidget()));
        }
    } else if (object == m_search && event->type() == QEvent::KeyPress && searchKeyPressed(static_cast<QKeyEvent *>(event)->key())) {
        return true;
    }
    return QDialog::eventFilter(object, event);
}

bool DolphinSettingsDialog::searchKeyPressed(int key)
{
    const bool searching = !m_search->text().isEmpty();
    // Null when nothing has been found, there is only a text then
    auto *firstResult = searching && m_resultsLayout->count() ? dynamic_cast<LineButton *>(m_resultsLayout->itemAt(0)->widget()) : nullptr;
    switch (key) {
    case Qt::Key_Escape:
        if (searching) {
            m_search->clear();
            return true;
        }
        return false;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (firstResult) {
            firstResult->click();
            return true;
        }
        return false;
    case Qt::Key_Down: {
        QWidget *next = firstResult ? static_cast<QWidget *>(firstResult) : m_nav->checkedButton();
        next->setFocus(Qt::TabFocusReason);
        return true;
    }
    default:
        return false;
    }
}

#include "moc_dolphinsettingsdialog.cpp"
