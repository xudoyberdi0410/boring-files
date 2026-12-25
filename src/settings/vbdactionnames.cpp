/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdactionnames.h"

#include <KActionCollection>
#include <KLazyLocalizedString>
#include <KLocalizedString>

#include <QAction>
#include <QMenu>
#include <QSet>

#include <algorithm>
#include <functional>

using namespace VbdActions;

namespace
{
struct Known {
    const char *name;
    KLazyLocalizedString title; // empty if the text of the action is good enough
};

struct KnownSection {
    KLazyLocalizedString title;
    Page page;
    QList<Known> actions;
    bool rare = false;
};

/**
 * All actions that we know. The titles are clear without the menu that the action is in, for example "Icons view" and not
 * "Icons".
 */
const QList<KnownSection> &knownSections()
{
    static const QList<KnownSection> sections{
        {kli18nc("@title:group of toolbar buttons", "Getting around"),
         Around,
         {{"go_back", {}},
          {"go_forward", {}},
          {"go_up", {}},
          {"go_home", {}},
          {"url_navigators", kli18nc("@action toolbar button", "Address bar")},
          {"toggle_search", kli18nc("@action toolbar button", "Search")},
          {"view_redisplay", {}},
          {"stop", kli18nc("@action toolbar button", "Stop loading")},
          {"add_to_places", kli18nc("@action toolbar button", "Add to places")},
          {"bookmarks", {}}}},
        {kli18nc("@title:group of toolbar buttons", "View"),
         View,
         {{"view_settings", kli18nc("@action toolbar button", "View menu")},
          {"view_mode", kli18nc("@action toolbar button", "Choose view")},
          {"icons", kli18nc("@action toolbar button", "Icons view")},
          {"compact", kli18nc("@action toolbar button", "Compact view")},
          {"details", kli18nc("@action toolbar button", "Details view")},
          {"columns", kli18nc("@action toolbar button", "Columns view")},
          {"view_zoom_in", kli18nc("@action toolbar button", "Larger icons")},
          {"view_zoom_out", kli18nc("@action toolbar button", "Smaller icons")},
          {"zoom", kli18nc("@action toolbar button", "Icon size")},
          {"sort", kli18nc("@action toolbar button", "Sort by")},
          {"group_by", kli18nc("@action toolbar button", "Group by")},
          {"additional_info", kli18nc("@action toolbar button", "File info")},
          {"show_preview", kli18nc("@action toolbar button", "Previews")},
          {"show_hidden_files", kli18nc("@action toolbar button", "Hidden files")},
          {"toggle_filter", kli18nc("@action toolbar button", "Filter")}}},
        {kli18nc("@title:group of toolbar buttons", "Files"),
         Files,
         {{"new_menu", kli18nc("@action toolbar button", "Create new")},
          {"create_dir", kli18nc("@action toolbar button", "New folder")},
          {"create_file", kli18nc("@action toolbar button", "New file")},
          {"edit_cut", {}},
          {"edit_copy", {}},
          {"edit_paste", kli18nc("@action toolbar button", "Paste")},
          {"quick_preview", kli18nc("@action toolbar button", "Quick preview")},
          {"renamefile", {}},
          {"duplicate", kli18nc("@action toolbar button", "Duplicate")},
          {"movetotrash", kli18nc("@action toolbar button", "Move to trash")},
          {"deletefile", kli18nc("@action toolbar button", "Delete forever")},
          {"edit_undo", kli18nc("@action toolbar button", "Undo")},
          {"edit_redo", kli18nc("@action toolbar button", "Redo")},
          {"toggle_selection_mode", kli18nc("@action toolbar button", "Select files")},
          {"edit_select_all", kli18nc("@action toolbar button", "Select all")},
          {"copy_location", kli18nc("@action toolbar button", "Copy path")},
          {"properties", {}}}},
        {kli18nc("@title:group of toolbar buttons", "Windows and tabs"),
         Windows,
         {{"new_tab", kli18nc("@action toolbar button", "New tab")},
          {"file_new", kli18nc("@action toolbar button", "New window")},
          {"split_view", kli18nc("@action toolbar button", "Two panes")},
          {"undo_close_tab", kli18nc("@action toolbar button", "Reopen closed tab")},
          {"closed_tabs", kli18nc("@action toolbar button", "Closed tabs")},
          {"file_close", kli18nc("@action toolbar button", "Close tab")}}},
        {kli18nc("@title:group of toolbar buttons", "Panels"),
         Panels,
         {{"show_places_panel", kli18nc("@action toolbar button", "Places panel")},
          {"show_folders_panel", kli18nc("@action toolbar button", "Folders panel")},
          {"show_information_panel", kli18nc("@action toolbar button", "Information panel")},
          {"show_terminal_panel", kli18nc("@action toolbar button", "Terminal panel")},
          {"panels", kli18nc("@action toolbar button", "All panels")}}},
        {kli18nc("@title:group of toolbar buttons", "Boring Files"),
         Program,
         {{"hamburger_menu", kli18nc("@action toolbar button", "Main menu")},
          {"options_configure", kli18nc("@action toolbar button", "Settings")},
          {"open_terminal", kli18nc("@action toolbar button", "Open terminal")},
          {"manage_disk_space", kli18nc("@action toolbar button", "Disk usage")}}},
        {kli18nc("@title:group of toolbar buttons", "Between the buttons"),
         Nowhere,
         {{"Separator", kli18nc("@item between toolbar buttons", "Line")}, {"Spacer", kli18nc("@item between toolbar buttons", "Flexible space")}}},

        {kli18nc("@title:group of toolbar buttons", "More for files"),
         Files,
         {{"create_subdir", kli18nc("@action toolbar button", "New folder inside")},
          {"invert_selection", kli18nc("@action toolbar button", "Invert selection")},
          {"toggle_selection_mode_tool_bar", kli18nc("@action toolbar button", "Select, with a menu")},
          {"open_in_new_tab", kli18nc("@action toolbar button", "Open in new tab")},
          {"open_in_new_tabs", kli18nc("@action toolbar button", "Open all in new tabs")},
          {"open_in_new_window", kli18nc("@action toolbar button", "Open in new window")},
          {"open_in_split_view", kli18nc("@action toolbar button", "Open in second pane")},
          {"open_terminal_here", kli18nc("@action toolbar button", "Terminal in this folder")},
          {"show_target", kli18nc("@action toolbar button", "Show target of link")},
          {"compare_files", kli18nc("@action toolbar button", "Compare files")},
          {"basic_actions", kli18nc("@action toolbar button", "Actions for the view")},
          {"delete_shortcut", kli18nc("@action toolbar button", "Delete by the trash key")}},
         true},
        {kli18nc("@title:group of toolbar buttons", "More for the view"),
         View,
         {{"view_zoom_reset", kli18nc("@action toolbar button", "Usual icon size")},
          {"folders_first", kli18nc("@action toolbar button", "Folders first")},
          {"hidden_last", kli18nc("@action toolbar button", "Hidden files last")},
          {"view_properties", kli18nc("@action toolbar button", "View of this folder")},
          {"restore_view_settings_default", kli18nc("@action toolbar button", "Reset view")},
          {"change_remote_encoding", kli18nc("@action toolbar button", "Text encoding")}},
         true},
        {kli18nc("@title:group of toolbar buttons", "More for tabs and panes"),
         Windows,
         {{"activate_next_tab", kli18nc("@action toolbar button", "Next tab")},
          {"activate_prev_tab", kli18nc("@action toolbar button", "Previous tab")},
          {"activate_last_tab", kli18nc("@action toolbar button", "Last tab")},
          {"split_view_menu", kli18nc("@action toolbar button", "Two panes, with a menu")},
          {"focus_inactive_split_view", kli18nc("@action toolbar button", "Go to other pane")},
          {"copy_to_inactive_split_view", kli18nc("@action toolbar button", "Copy to other pane")},
          {"move_to_inactive_split_view", kli18nc("@action toolbar button", "Move to other pane")},
          {"popout_split_view", kli18nc("@action toolbar button", "Pane to new window")},
          {"move_to_tabs_split_view", kli18nc("@action toolbar button", "Panes to tabs")},
          {"split_stash", {}}},
         true},
        {kli18nc("@title:group of toolbar buttons", "More for search and address"),
         Around,
         {{"edit_find", kli18nc("@action toolbar button", "Open search")},
          {"show_filter_bar", kli18nc("@action toolbar button", "Open filter")},
          {"open_preferred_search_tool", kli18nc("@action toolbar button", "Search in another program")},
          {"open_kcommand_bar", kli18nc("@action toolbar button", "Find a command")},
          {"editable_location", kli18nc("@action toolbar button", "Address as text")},
          {"replace_location", kli18nc("@action toolbar button", "Type an address")},
          {"add_bookmark", kli18nc("@action toolbar button", "Add bookmark")},
          {"add_bookmarks_list", kli18nc("@action toolbar button", "Bookmark all tabs")}},
         true},
        {kli18nc("@title:group of toolbar buttons", "More for panels"),
         Panels,
         {{"lock_panels", {}},
          {"focus_places_panel", kli18nc("@action toolbar button", "Go to places panel")},
          {"focus_terminal_panel", kli18nc("@action toolbar button", "Go to terminal panel")},
          {"switch_terminal_url_sync", kli18nc("@action toolbar button", "Terminal follows folder")}},
         true},
        {kli18nc("@title:group of toolbar buttons", "More of Boring Files"),
         Program,
         {{"options_show_menubar", kli18nc("@action toolbar button", "Menu bar")},
          {"options_configure_toolbars", kli18nc("@action toolbar button", "Toolbar buttons")},
          {"options_configure_keybinding", kli18nc("@action toolbar button", "Keyboard shortcuts")},
          {"window_color_sheme", kli18nc("@action toolbar button", "Color scheme")},
          {"switch_application_language", kli18nc("@action toolbar button", "Language")},
          {"help_contents", kli18nc("@action toolbar button", "Handbook")},
          {"help_whats_this", kli18nc("@action toolbar button", "What is this?")},
          {"help_about_app", kli18nc("@action toolbar button", "About Boring Files")},
          {"help_about_kde", {}},
          {"help_report_bug", kli18nc("@action toolbar button", "Report a problem")},
          {"help_donate", kli18nc("@action toolbar button", "Donate")},
          {"file_quit", {}}},
         true},
    };
    return sections;
}

/** The actions in \a menu and in its submenus, except those in \a placed. Each title is \a text with the name of the action. */
QList<Entry> entriesOf(const QMenu *menu, const KActionCollection *collection, const KLazyLocalizedString &text, const QSet<QString> &placed)
{
    QList<Entry> entries;
    QSet<QString> seen;
    const std::function<void(const QMenu *)> collect = [&](const QMenu *menu) {
        const auto actions = menu->actions();
        for (const QAction *action : actions) {
            const QString name = action->objectName();
            if (!name.isEmpty() && collection->action(name) == action && !placed.contains(name) && !seen.contains(name)) {
                seen << name;
                entries << Entry{name, KLocalizedString(text).subs(plain(action->text())).toString()};
            }
            if (action->menu()) {
                collect(action->menu());
            }
        }
    };
    collect(menu);
    return entries;
}
}

bool VbdActions::isField(const QString &name)
{
    return name == QLatin1String("url_navigators") || name == QLatin1String("zoom");
}

QString VbdActions::plain(const QString &text)
{
    QString result = KLocalizedString::removeAcceleratorMarker(text).trimmed();
    while (result.endsWith(QChar(0x2026)) || result.endsWith(QLatin1Char('.'))) {
        result.chop(1);
    }
    return result;
}

bool VbdActions::fits(const QString &text, const QStringList &words)
{
    return std::all_of(words.cbegin(), words.cend(), [&text](const QString &word) {
        qsizetype at = -1;
        while ((at = text.indexOf(word, at + 1, Qt::CaseInsensitive)) >= 0) {
            if (at == 0 || !text.at(at - 1).isLetterOrNumber()) {
                return true;
            }
        }
        return false;
    });
}

QList<Group> VbdActions::groups(const KActionCollection *collection)
{
    QList<Group> result;
    QSet<QString> placed;
    const auto put = [&](const QString &title, Page page, bool rare, const QList<Entry> &entries) {
        for (const Entry &entry : entries) {
            placed << entry.name;
        }
        result << Group{title, page, rare, entries};
    };
    for (const KnownSection &known : knownSections()) {
        QList<Entry> entries;
        for (const Known &entry : known.actions) {
            const QString name = QLatin1String(entry.name);
            if (known.page == Nowhere || collection->action(name)) {
                entries << Entry{name, entry.title.isEmpty() ? QString() : entry.title.toString()};
            }
        }
        put(known.title.toString(), known.page, known.rare, entries);
    }

    // The fields of files. Three menus have the same fields, so the titles tell what each action does with them
    const struct {
        const char *menu;
        QString title;
        KLazyLocalizedString text;
    } fields[]{
        {"sort", i18nc("@title:group of toolbar buttons", "Sorting"), kli18nc("@action toolbar button, %1 is a field of files", "Sort by: %1")},
        {"group_by", i18nc("@title:group of toolbar buttons", "Grouping"), kli18nc("@action toolbar button, %1 is a field of files", "Group by: %1")},
        {"additional_info", i18nc("@title:group of toolbar buttons", "File info"), kli18nc("@action toolbar button, %1 is a field of files", "Show: %1")}};
    for (const auto &field : fields) {
        const QAction *owner = collection->action(QLatin1String(field.menu));
        if (owner && owner->menu()) {
            put(field.title, View, true, entriesOf(owner->menu(), collection, field.text, placed));
        }
    }

    QList<Entry> tabs, services, other;
    const auto actions = collection->actions();
    for (const QAction *action : actions) {
        const QString name = action->objectName();
        if (placed.contains(name) || name.isEmpty()) {
            continue;
        }
        if (name.startsWith(QLatin1String("activate_tab_"))) {
            tabs << Entry{name, {}};
        } else if (name.startsWith(QLatin1String("servicemenu_"))) { // see ServiceMenuShortcutManager
            services << Entry{name, {}};
        } else {
            other << Entry{name, {}};
        }
    }
    put(i18nc("@title:group of toolbar buttons", "Tabs by number"), Windows, true, tabs);
    put(i18nc("@title:group of toolbar buttons", "Right-click menu"), ContextMenu, true, services);
    put(i18nc("@title:group of toolbar buttons", "Other"), Program, true, other);
    return result;
}
