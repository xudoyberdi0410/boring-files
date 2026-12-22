#include "vbdtoolbardialog.h"

#include "vbdsettingsrows.h"

#include <KActionCollection>
#include <KActionMenu>
#include <KIconDialog>
#include <KLazyLocalizedString>
#include <KLocalizedString>
#include <KToolBar>
#include <KWindowConfig>
#include <KXMLGUIFactory>
#include <KXmlGuiWindow>

#include <QApplication>
#include <QDrag>
#include <QFile>
#include <QGridLayout>
#include <QLineEdit>
#include <QMimeData>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QToolTip>

using namespace VbdSettings;

namespace
{
constexpr int BarWidth = 232;
constexpr int NameRole = Qt::UserRole, ElementRole = Qt::UserRole + 1;
const QString Separator = QStringLiteral("Separator"), Spacer = QStringLiteral("Spacer");

struct Known {
    const char *name;
    KLazyLocalizedString title; // empty: the text of the action
};

struct KnownSection {
    KLazyLocalizedString title;
    QList<Known> actions;
    bool rare = false;
};

/** The names say what a button does without the menu it comes from. */
const QList<KnownSection> &knownSections()
{
    static const QList<KnownSection> sections{
        {kli18nc("@title:group of toolbar buttons", "Getting around"),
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
         {{"new_menu", kli18nc("@action toolbar button", "Create new")},
          {"create_dir", kli18nc("@action toolbar button", "New folder")},
          {"create_file", kli18nc("@action toolbar button", "New file")},
          {"edit_cut", {}},
          {"edit_copy", {}},
          {"edit_paste", {}},
          {"renamefile", {}},
          {"duplicate", kli18nc("@action toolbar button", "Duplicate")},
          {"movetotrash", kli18nc("@action toolbar button", "Move to trash")},
          {"deletefile", kli18nc("@action toolbar button", "Delete forever")},
          {"edit_undo", {}},
          {"edit_redo", {}},
          {"toggle_selection_mode", kli18nc("@action toolbar button", "Select files")},
          {"edit_select_all", kli18nc("@action toolbar button", "Select all")},
          {"copy_location", kli18nc("@action toolbar button", "Copy path")},
          {"properties", {}}}},
        {kli18nc("@title:group of toolbar buttons", "Windows and tabs"),
         {{"new_tab", kli18nc("@action toolbar button", "New tab")},
          {"file_new", kli18nc("@action toolbar button", "New window")},
          {"split_view", kli18nc("@action toolbar button", "Two panes")},
          {"undo_close_tab", kli18nc("@action toolbar button", "Reopen closed tab")},
          {"closed_tabs", kli18nc("@action toolbar button", "Closed tabs")},
          {"file_close", kli18nc("@action toolbar button", "Close tab")}}},
        {kli18nc("@title:group of toolbar buttons", "Panels"),
         {{"show_places_panel", kli18nc("@action toolbar button", "Places panel")},
          {"show_folders_panel", kli18nc("@action toolbar button", "Folders panel")},
          {"show_information_panel", kli18nc("@action toolbar button", "Information panel")},
          {"show_terminal_panel", kli18nc("@action toolbar button", "Terminal panel")},
          {"panels", kli18nc("@action toolbar button", "All panels")}}},
        {kli18nc("@title:group of toolbar buttons", "Dolphin"),
         {{"hamburger_menu", kli18nc("@action toolbar button", "Main menu")},
          {"options_configure", kli18nc("@action toolbar button", "Settings")},
          {"open_terminal", kli18nc("@action toolbar button", "Open terminal")},
          {"manage_disk_space", kli18nc("@action toolbar button", "Disk usage")}}},
        {kli18nc("@title:group of toolbar buttons", "Between the buttons"),
         {{"Separator", kli18nc("@item between toolbar buttons", "Line")}, {"Spacer", kli18nc("@item between toolbar buttons", "Flexible space")}}},

        {kli18nc("@title:group of toolbar buttons", "More for files"),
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
         {{"view_zoom_reset", kli18nc("@action toolbar button", "Usual icon size")},
          {"folders_first", kli18nc("@action toolbar button", "Folders first")},
          {"hidden_last", kli18nc("@action toolbar button", "Hidden files last")},
          {"view_properties", kli18nc("@action toolbar button", "View of this folder")},
          {"restore_view_settings_default", kli18nc("@action toolbar button", "Reset view")},
          {"change_remote_encoding", kli18nc("@action toolbar button", "Text encoding")}},
         true},
        {kli18nc("@title:group of toolbar buttons", "More for tabs and panes"),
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
         {{"edit_find", kli18nc("@action toolbar button", "Open search")},
          {"show_filter_bar", kli18nc("@action toolbar button", "Open filter")},
          {"open_preferred_search_tool", {}},
          {"open_kcommand_bar", kli18nc("@action toolbar button", "Find a command")},
          {"editable_location", kli18nc("@action toolbar button", "Address as text")},
          {"replace_location", kli18nc("@action toolbar button", "Type an address")},
          {"add_bookmark", kli18nc("@action toolbar button", "Add bookmark")},
          {"add_bookmarks_list", kli18nc("@action toolbar button", "Bookmark all tabs")}},
         true},
        {kli18nc("@title:group of toolbar buttons", "More for panels"),
         {{"lock_panels", {}},
          {"focus_places_panel", kli18nc("@action toolbar button", "Go to places panel")},
          {"focus_terminal_panel", kli18nc("@action toolbar button", "Go to terminal panel")},
          {"switch_terminal_url_sync", kli18nc("@action toolbar button", "Terminal follows folder")}},
         true},
        {kli18nc("@title:group of toolbar buttons", "More of Dolphin"),
         {{"options_show_menubar", kli18nc("@action toolbar button", "Menu bar")},
          {"options_configure_toolbars", kli18nc("@action toolbar button", "Toolbar buttons")},
          {"options_configure_keybinding", kli18nc("@action toolbar button", "Keyboard shortcuts")},
          {"window_color_sheme", kli18nc("@action toolbar button", "Color scheme")},
          {"switch_application_language", kli18nc("@action toolbar button", "Language")},
          {"help_contents", kli18nc("@action toolbar button", "Handbook")},
          {"help_whats_this", kli18nc("@action toolbar button", "What is this?")},
          {"help_about_app", kli18nc("@action toolbar button", "About Dolphin")},
          {"help_about_kde", {}},
          {"help_report_bug", kli18nc("@action toolbar button", "Report a problem")},
          {"help_donate", kli18nc("@action toolbar button", "Donate")},
          {"file_quit", {}}},
         true},
    };
    return sections;
}

/** The entry of an action in "ActionProperties", may be null. */
QDomElement entryOf(QDomElement properties, const QString &action)
{
    return KXMLGUIFactory::findActionByName(properties, action, false);
}

QString plain(const QString &text)
{
    QString result = KLocalizedString::removeAcceleratorMarker(text).trimmed();
    while (result.endsWith(QChar(0x2026)) || result.endsWith(QLatin1Char('.'))) {
        result.chop(1);
    }
    return result;
}

QIcon rowIcon(const QString &name, const QAction *action)
{
    if (name == Separator) {
        return QIcon::fromTheme(QStringLiteral("vbd-toolbar-line"));
    }
    if (name == Spacer) {
        return QIcon::fromTheme(QStringLiteral("vbd-toolbar-space"));
    }
    // a button without an icon shows its text
    return !action || action->icon().isNull() ? QIcon::fromTheme(QStringLiteral("vbd-label-only")) : action->icon();
}

QPixmap dragPicture(const QWidget *widget, const QIcon &icon, const QString &text)
{
    const int width = 38 + widget->fontMetrics().horizontalAdvance(text) + 12;
    QPixmap picture(QSize(width, 32) * widget->devicePixelRatioF());
    picture.setDevicePixelRatio(widget->devicePixelRatioF());
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setFont(widget->font());
    VbdMenu::plate(&painter, QRectF(0, 0, width, 32), 6, widget->palette().color(QPalette::Button), VbdMenu::tint(widget, 0.2));
    painter.drawPixmap(QPoint(12, 8), icon.pixmap(QSize(16, 16), widget->devicePixelRatioF()));
    painter.setPen(VbdMenu::tint(widget, 1));
    painter.drawText(QRect(38, 0, width - 38, 32), Qt::AlignVCenter | Qt::AlignLeft, text);
    return picture;
}

void drag(QWidget *source, const QString &name, const QIcon &icon, const QString &text)
{
    auto *mime = new QMimeData;
    mime->setData(QLatin1String(VbdToolBarList::MimeType), name.toUtf8());
    auto *drag = new QDrag(source);
    drag->setMimeData(mime);
    const QPixmap picture = dragPicture(source, icon, text);
    drag->setPixmap(picture);
    drag->setHotSpot(QPoint(20, 16));
    drag->exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);
}

/** Something that can be put on the toolbar. A click puts it there or takes it away. */
class AddButton : public PlainButton
{
public:
    AddButton(const QString &name, const QString &title, QAction *action, QWidget *parent)
        : PlainButton(parent)
        , name(name)
        , action(action)
    {
        setText(title);
        setCheckable(!action ? false : true);
        setFixedHeight(32);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }

    const QString name;
    QAction *const action; // nullptr: a line or a space, there may be many of them
    QString words; // more words to find it by

protected:
    void nextCheckState() override
    {
        // the dialog sets the mark when the toolbar has the button
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_press = event->position().toPoint();
        PlainButton::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (isDown() && !isChecked() && (event->position().toPoint() - m_press).manhattanLength() >= QApplication::startDragDistance()) {
            setDown(false);
            drag(this, name, rowIcon(name, action), text());
            return;
        }
        PlainButton::mouseMoveEvent(event);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            QStringList lines;
            if (fontMetrics().horizontalAdvance(text()) > textRect().width()) {
                lines << text();
            }
            if (action && plain(action->toolTip()).compare(text(), Qt::CaseInsensitive) != 0 && !action->toolTip().isEmpty()) {
                lines << plain(action->toolTip());
            }
            if (action && !action->shortcut().isEmpty()) {
                lines << action->shortcut().toString(QKeySequence::NativeText);
            }
            lines.removeDuplicates();
            setToolTip(lines.join(QLatin1Char('\n')));
        }
        return PlainButton::event(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool hover = underMouse();
        const qreal fill = isDown() ? 0.12 : hover ? 0.07 : 0;
        if (fill > 0) {
            VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, fill));
        }
        const auto flip = [this](const QRect &rect) {
            return QStyle::visualRect(layoutDirection(), this->rect(), rect);
        };
        painter.drawPixmap(flip(QRect(12, 8, 16, 16)).topLeft(), rowIcon(name, action).pixmap(QSize(16, 16), devicePixelRatioF()));
        const QRect line = textRect();
        painter.setPen(VbdMenu::tint(this, 1));
        painter.drawText(flip(line),
                         Qt::AlignVCenter | Qt::AlignAbsolute | (isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft),
                         fontMetrics().elidedText(text(), Qt::ElideRight, line.width()));
        const QPoint mark = flip(QRect(width() - 26, 8, 16, 16)).topLeft();
        if (isChecked() && !hover) {
            paintIcon(&painter, QIcon::fromTheme(QStringLiteral("dialog-ok")), mark, VbdMenu::styleColor("BorderFocus", palette().color(QPalette::Link)));
        } else if (hover || hasFocus()) {
            paintIcon(&painter, QIcon::fromTheme(isChecked() ? QStringLiteral("list-remove") : QStringLiteral("list-add")), mark, VbdMenu::tint(this, 0.8));
        }
        paintRing(&painter, rect(), 6);
    }

private:
    QRect textRect() const
    {
        return rect().adjusted(38, 0, -32, 0);
    }

    QPoint m_press;
};

/** A button dragged out of the list and dropped here leaves the toolbar. */
class Catalog : public QWidget
{
public:
    Catalog(VbdToolBarList *list)
        : m_list(list)
    {
        setAcceptDrops(true);
        setAutoFillBackground(false);
    }

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->source() == m_list) {
            event->acceptProposedAction();
        }
    }

    void dropEvent(QDropEvent *event) override
    {
        if (event->source() == m_list) {
            event->acceptProposedAction();
            const int row = m_list->currentRow();
            // after the drag is over: the list still works with the row
            QMetaObject::invokeMethod(
                m_list,
                [list = m_list, row] {
                    Q_EMIT list->removeRequested(row);
                },
                Qt::QueuedConnection);
        }
    }

private:
    VbdToolBarList *m_list;
};

/** These are fields on the toolbar, a name or an icon of theirs is never seen. */
bool isField(const QString &name)
{
    return name == QLatin1String("url_navigators") || name == QLatin1String("zoom");
}

/** The name of a button while it is being typed. */
class NameEdit : public QLineEdit
{
public:
    using QLineEdit::QLineEdit;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            VbdMenu::plate(&painter,
                           rect(),
                           5,
                           parentWidget()->palette().color(QPalette::Window),
                           VbdMenu::styleColor("BorderFocus", palette().color(QPalette::Highlight)),
                           1.5);
        }
        QLineEdit::paintEvent(event);
    }
};

class RowDelegate : public QStyledItemDelegate
{
public:
    RowDelegate(VbdToolBarList *list)
        : QStyledItemDelegate(list)
        , m_list(list)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(80, VbdToolBarList::RowHeight);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const bool selected = option.state & QStyle::State_Selected;
        const bool hover = index.row() == m_list->hoverRow();
        const auto flip = [&option](const QRect &rect) {
            return QStyle::visualRect(option.direction, option.rect, rect);
        };
        const QRect row = option.rect;
        if (selected || hover) {
            VbdMenu::plate(painter, row, 6, VbdMenu::tint(m_list, selected ? 0.09 : 0.05));
        }
        const QRect icon(row.left() + 12, row.top() + 8, 16, 16);
        painter->drawPixmap(flip(icon).topLeft(), index.data(Qt::DecorationRole).value<QIcon>().pixmap(QSize(16, 16), m_list->devicePixelRatioF()));

        const bool parts = m_list->hasParts(index);
        const bool plainRow = index.data(NameRole) == Separator || index.data(NameRole) == Spacer; // nothing to change in it
        const QRect line = row.adjusted(38, 0, parts ? (plainRow ? -34 : -60) : -8, 0);
        painter->setPen(VbdMenu::tint(m_list, plainRow ? 0.7 : 1));
        painter->drawText(flip(line),
                          Qt::AlignVCenter | Qt::AlignAbsolute | (option.direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft),
                          option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, line.width()));
        if (parts) {
            for (const auto part : {VbdToolBarList::Remove, VbdToolBarList::More}) {
                if (part == VbdToolBarList::More && plainRow) {
                    continue;
                }
                const QRect place = VbdToolBarList::partRect(row, part, option.direction);
                const bool strong = hover && m_list->hoverPart() == part;
                if (strong) {
                    VbdMenu::plate(painter, place, 4, VbdMenu::tint(m_list, 0.12));
                }
                QPixmap pixmap = QIcon::fromTheme(part == VbdToolBarList::Remove ? QStringLiteral("window-close") : QStringLiteral("overflow-menu"))
                                     .pixmap(QSize(16, 16), m_list->devicePixelRatioF());
                painter->setOpacity(strong ? 1 : 0.7);
                painter->drawPixmap(place.topLeft() + QPoint(4, 4), pixmap);
                painter->setOpacity(1);
            }
        }
        if (selected && m_list->ring()) {
            VbdMenu::plate(painter, row, 6, Qt::transparent, VbdMenu::styleColor("BorderFocus", m_list->palette().color(QPalette::Highlight)), 2);
        }
        painter->restore();
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        auto *edit = new NameEdit(parent);
        edit->setFrame(false);
        edit->setTextMargins(4, 0, 4, 0);
        QPalette colors = edit->palette();
        colors.setColor(QPalette::Base, Qt::transparent); // the field paints its own
        edit->setPalette(colors);
        return edit;
    }

    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        editor->setGeometry(QStyle::visualRect(option.direction, option.rect, option.rect.adjusted(32, 2, -4, -2)));
    }

private:
    VbdToolBarList *m_list;
};
}

// ---- The list

VbdToolBarList::VbdToolBarList(QWidget *parent)
    : QListWidget(parent)
{
    setItemDelegate(new RowDelegate(this));
    setFrameShape(QFrame::NoFrame);
    setMouseTracking(true);
    setUniformItemSizes(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setDragEnabled(true);
    setAcceptDrops(true);
    viewport()->setAutoFillBackground(false);
}

QRect VbdToolBarList::partRect(const QRect &row, Part part, Qt::LayoutDirection direction)
{
    return QStyle::visualRect(direction, row, QRect(row.right() + 1 - (part == Remove ? 28 : 54), row.top() + 4, 24, 24));
}

bool VbdToolBarList::hasParts(const QModelIndex &index) const
{
    return index.row() == m_hoverRow || (index.row() == currentRow() && ring());
}

VbdToolBarList::Part VbdToolBarList::partAt(const QPoint &pos) const
{
    const QModelIndex index = indexAt(pos);
    if (index.isValid()) {
        const QRect row = visualRect(index);
        if (partRect(row, Remove, layoutDirection()).contains(pos)) {
            return Remove;
        }
        if (index.data(NameRole) != Separator && index.data(NameRole) != Spacer && partRect(row, More, layoutDirection()).contains(pos)) {
            return More;
        }
    }
    return None;
}

void VbdToolBarList::hover(const QPoint &pos)
{
    const int row = indexAt(pos).row();
    const Part part = partAt(pos);
    if (row != m_hoverRow || part != m_hoverPart) {
        m_hoverRow = row;
        m_hoverPart = part;
        viewport()->update();
    }
}

bool VbdToolBarList::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::Leave) {
        hover(QPoint(-1, -1));
    } else if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const Part part = partAt(help->pos());
        const QListWidgetItem *item = itemAt(help->pos());
        QToolTip::showText(help->globalPos(),
                           part == Remove     ? i18nc("@info:tooltip", "Take off the toolbar")
                               : part == More ? i18nc("@info:tooltip", "Name, icon and place")
                               : item         ? item->toolTip()
                                              : QString(),
                           viewport());
        return true;
    }
    return QListWidget::viewportEvent(event);
}

void VbdToolBarList::focusInEvent(QFocusEvent *event)
{
    m_ring = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
    if (m_ring && currentRow() < 0) {
        for (int i = 0; i < count(); ++i) {
            if (!isRowHidden(i)) {
                setCurrentRow(i);
                break;
            }
        }
    }
    const bool chosen = currentRow() >= 0;
    QListWidget::focusInEvent(event);
    if (!chosen) {
        setCurrentRow(-1); // Qt takes the first row, then new buttons would go after it
    }
}

void VbdToolBarList::keyPressEvent(QKeyEvent *event)
{
    if (state() == EditingState || currentRow() < 0) {
        QListWidget::keyPressEvent(event);
        return;
    }
    m_ring = true;
    viewport()->update();
    const int key = event->key();
    if (event->modifiers() & (Qt::AltModifier | Qt::ControlModifier) && (key == Qt::Key_Up || key == Qt::Key_Down)) {
        moveRow(currentRow(), key == Qt::Key_Up ? currentRow() - 1 : currentRow() + 2);
    } else if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
        Q_EMIT removeRequested(currentRow());
    } else if (key == Qt::Key_F2) {
        if (currentItem()->flags() & Qt::ItemIsEditable) {
            editItem(currentItem());
        }
    } else if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space || key == Qt::Key_Menu) {
        Q_EMIT menuRequested(currentRow(), viewport()->mapToGlobal(visualItemRect(currentItem()).bottomLeft()));
    } else {
        QListWidget::keyPressEvent(event);
    }
}

void VbdToolBarList::mousePressEvent(QMouseEvent *event)
{
    m_ring = false;
    m_pressed = event->button() == Qt::LeftButton ? partAt(event->position().toPoint()) : None;
    if (m_pressed != None) {
        setCurrentItem(itemAt(event->position().toPoint()));
        return; // no drag from here
    }
    QListWidget::mousePressEvent(event);
}

void VbdToolBarList::mouseReleaseEvent(QMouseEvent *event)
{
    const Part pressed = std::exchange(m_pressed, None);
    if (pressed == None) {
        QListWidget::mouseReleaseEvent(event);
        return;
    }
    const QPoint pos = event->position().toPoint();
    const QListWidgetItem *item = itemAt(pos);
    if (item != currentItem() || partAt(pos) != pressed) {
        return;
    }
    if (pressed == Remove) {
        Q_EMIT removeRequested(currentRow());
        hover(pos);
    } else {
        Q_EMIT menuRequested(currentRow(), viewport()->mapToGlobal(partRect(visualItemRect(item), More, layoutDirection()).bottomLeft() + QPoint(0, 4)));
    }
}

void VbdToolBarList::mouseMoveEvent(QMouseEvent *event)
{
    hover(event->position().toPoint());
    if (m_pressed == None) {
        QListWidget::mouseMoveEvent(event);
    }
}

void VbdToolBarList::contextMenuEvent(QContextMenuEvent *event)
{
    if (event->reason() == QContextMenuEvent::Mouse) {
        if (QListWidgetItem *item = itemAt(viewport()->mapFromGlobal(event->globalPos()))) {
            setCurrentItem(item);
            Q_EMIT menuRequested(row(item), event->globalPos());
        }
    }
    event->accept(); // the key is handled in keyPressEvent()
}

void VbdToolBarList::paintEvent(QPaintEvent *event)
{
    QListWidget::paintEvent(event);
    if (m_dropRow < 0) {
        return;
    }
    int y = 0;
    for (int i = 0; i < count(); ++i) {
        if (!isRowHidden(i)) {
            if (i >= m_dropRow) {
                y = visualItemRect(item(i)).top();
                break;
            }
            y = visualItemRect(item(i)).bottom() + 1;
        }
    }
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing);
    VbdMenu::plate(&painter,
                   QRectF(4, qBound(0, y - 1, viewport()->height() - 2), viewport()->width() - 8, 2),
                   1,
                   VbdMenu::styleColor("BorderFocus", palette().color(QPalette::Highlight)));
}

void VbdToolBarList::moveRow(int from, int to)
{
    // rows that are not shown are passed over
    const int step = to > from ? 1 : -1;
    int before = to;
    while (before > 0 && before < count() && isRowHidden(step > 0 ? before - 1 : before)) {
        before += step;
    }
    if (from < 0 || before < 0 || before > count() || before == from || before == from + 1) {
        return;
    }
    QListWidgetItem *item = takeItem(from);
    insertItem(before > from ? before - 1 : before, item);
    setCurrentItem(item);
    scrollToItem(item);
    Q_EMIT moved();
}

void VbdToolBarList::startDrag(Qt::DropActions)
{
    if (const QListWidgetItem *item = currentItem()) {
        drag(this, item->data(NameRole).toString(), item->icon(), item->text());
    }
}

void VbdToolBarList::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasFormat(QLatin1String(MimeType))) {
        event->acceptProposedAction();
    }
}

void VbdToolBarList::dragMoveEvent(QDragMoveEvent *event)
{
    if (!event->mimeData()->hasFormat(QLatin1String(MimeType))) {
        return;
    }
    const int y = event->position().toPoint().y();
    if (y < 16 || y > viewport()->height() - 16) {
        verticalScrollBar()->setValue(verticalScrollBar()->value() + (y < 16 ? -8 : 8));
    }
    int row = 0;
    for (int i = 0; i < count(); ++i) {
        if (!isRowHidden(i) && y >= visualItemRect(item(i)).center().y()) {
            row = i + 1;
        }
    }
    m_dropRow = row;
    hover(QPoint(-1, -1));
    viewport()->update();
    event->acceptProposedAction();
}

void VbdToolBarList::dragLeaveEvent(QDragLeaveEvent *)
{
    m_dropRow = -1;
    viewport()->update();
}

void VbdToolBarList::dropEvent(QDropEvent *event)
{
    const int row = std::exchange(m_dropRow, -1);
    viewport()->update();
    if (row < 0 || !event->mimeData()->hasFormat(QLatin1String(MimeType))) {
        return;
    }
    event->acceptProposedAction();
    const QString name = QString::fromUtf8(event->mimeData()->data(QLatin1String(MimeType)));
    const int from = event->source() == this ? currentRow() : -1;
    // after the drag is over: the window is built anew
    QMetaObject::invokeMethod(
        this,
        [this, from, row, name] {
            if (from >= 0) {
                moveRow(from, row);
            } else {
                Q_EMIT dropped(name, row);
            }
        },
        Qt::QueuedConnection);
}

// ---- The window

QHash<QString, VbdToolBarDialog::Look> VbdToolBarDialog::looks(const KXmlGuiWindow *window)
{
    QHash<QString, Look> result;
    const auto actions = window->actionCollection()->actions();
    for (const QAction *action : actions) {
        result.insert(action->objectName(), {action->icon(), action->iconText()});
    }
    return result;
}

VbdToolBarDialog::VbdToolBarDialog(KXmlGuiWindow *window, const QHash<QString, Look> &looks)
    : QDialog(window)
    , m_window(window)
    , m_looks(looks)
{
    const bool ownHeader = hasOwnHeader();
    setWindowTitle(markedTitle(i18nc("@title:window", "Toolbar Buttons")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *header = new Header(this);
    header->setFixedHeight(46);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(20, 0, 6, 0);
    headerLayout->setSpacing(0);
    auto *name = new QLabel(i18nc("@title", "On the toolbar"), header);
    name->setFont(pixelFont(this, 15, QFont::DemiBold));
    name->setFixedWidth(BarWidth + 8 + 28 - 20);
    headerLayout->addWidget(name);
    m_search = new QLineEdit(header);
    m_search->setPlaceholderText(i18nc("@info:placeholder", "Search buttons"));
    m_search->setAccessibleName(m_search->placeholderText());
    m_search->setClearButtonEnabled(true);
    m_search->addAction(QIcon::fromTheme(QStringLiteral("search")), QLineEdit::LeadingPosition);
    m_search->setFixedWidth(240);
    m_search->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, &VbdToolBarDialog::search);
    headerLayout->addWidget(m_search);
    headerLayout->addStretch(1);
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
    card->setFixedWidth(BarWidth);
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(4, 4, 4, 4);
    cardLayout->setSpacing(0);
    auto *hint = new Caption(i18nc("@info", "Drag to change the order"), 12, card);
    hint->setContentsMargins(12, 4, 12, 6);
    cardLayout->addWidget(hint);
    m_list = new VbdToolBarList(card);
    m_list->setAccessibleName(i18nc("@title", "On the toolbar"));
    cardLayout->addWidget(m_list, 1);
    auto *foot = new QHBoxLayout;
    foot->setContentsMargins(0, 4, 0, 0);
    foot->setSpacing(4);
    m_undoButton = new FootButton(i18nc("@action:button", "Undo"), card);
    connect(m_undoButton, &QAbstractButton::clicked, this, &VbdToolBarDialog::undo);
    foot->addWidget(m_undoButton);
    m_resetButton = new FootButton(i18nc("@action:button", "Reset"), card);
    m_resetButton->setToolTip(i18nc("@info:tooltip", "The usual buttons with their own names and icons"));
    connect(m_resetButton, &QAbstractButton::clicked, this, &VbdToolBarDialog::reset);
    foot->addWidget(m_resetButton);
    cardLayout->addLayout(foot);
    body->addWidget(card);

    m_area = new QScrollArea(this);
    m_area->setFrameShape(QFrame::NoFrame);
    m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_area->setWidgetResizable(true);
    m_area->viewport()->setAutoFillBackground(false);
    auto *content = new Catalog(m_list);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(16, 0, 16, 16);
    contentLayout->setSpacing(0);
    contentLayout->setAlignment(Qt::AlignTop);
    m_rare = new QWidget(content);
    m_rare->hide();
    auto *rareLayout = new QVBoxLayout(m_rare);
    rareLayout->setContentsMargins(0, 0, 0, 0);
    rareLayout->setSpacing(0);
    m_more = new LineButton(i18nc("@action:button", "More buttons"), {}, content);
    m_more->centered = true;
    m_more->setCheckable(true);
    connect(m_more, &QAbstractButton::toggled, this, [this](bool on) {
        m_more->setText(on ? i18nc("@action:button", "Fewer buttons") : i18nc("@action:button", "More buttons"));
        m_rare->setVisible(on);
    });
    auto *nothing = new Caption(i18nc("@info", "Nothing found. Try another word."), 13, content);
    nothing->setContentsMargins(12, 8, 12, 8);
    nothing->hide();
    m_nothing = nothing;
    m_hint = new Caption(i18nc("@info", "Click to add a button or take it off, or drag it to its place"), 12, content);
    m_hint->setContentsMargins(12, 8, 12, 0);
    contentLayout->addWidget(m_hint);
    contentLayout->addWidget(nothing);
    addSections();
    m_moreLine = new QWidget(content);
    auto *moreLayout = new QHBoxLayout(m_moreLine);
    moreLayout->setContentsMargins(12, 20, 12, 0);
    moreLayout->addWidget(m_more);
    contentLayout->addWidget(m_moreLine);
    contentLayout->addWidget(m_rare);
    m_area->setWidget(content);
    // the scroll bar takes a part of the margin
    connect(m_area->verticalScrollBar(), &QScrollBar::rangeChanged, contentLayout, [this, contentLayout](int, int maximum) {
        contentLayout->setContentsMargins(16, 0, maximum > 0 ? qMax(0, 16 - m_area->verticalScrollBar()->sizeHint().width()) : 16, 16);
    });
    body->addWidget(m_area, 1);
    layout->addLayout(body, 1);

    connect(m_list, &VbdToolBarList::moved, this, &VbdToolBarDialog::store);
    connect(m_list, &VbdToolBarList::dropped, this, &VbdToolBarDialog::add);
    connect(m_list, &VbdToolBarList::removeRequested, this, &VbdToolBarDialog::remove);
    connect(m_list, &VbdToolBarList::menuRequested, this, &VbdToolBarDialog::showMenu);
    connect(m_list, &QListWidget::itemChanged, this, &VbdToolBarDialog::rename);
    load();
    setFocus();

    setMinimumSize(620, 420);
    resize(780, 640);
    create();
    const KConfigGroup dialogConfig(KSharedConfig::openStateConfig(), QStringLiteral("ToolBarWindow"));
    KWindowConfig::restoreWindowSize(windowHandle(), dialogConfig);
    resize(windowHandle()->size());
}

VbdToolBarDialog::~VbdToolBarDialog()
{
    KConfigGroup dialogConfig(KSharedConfig::openStateConfig(), QStringLiteral("ToolBarWindow"));
    KWindowConfig::saveWindowSize(windowHandle(), dialogConfig);
}

QAction *VbdToolBarDialog::action(const QString &name) const
{
    return m_window->actionCollection()->action(name);
}

QString VbdToolBarDialog::title(const QString &name) const
{
    const QString known = m_titles.value(name);
    const QAction *own = action(name);
    return known.isEmpty() && own ? plain(own->text()) : known;
}

void VbdToolBarDialog::addSections()
{
    auto *content = static_cast<QVBoxLayout *>(m_nothing->parentWidget()->layout());
    auto *rare = static_cast<QVBoxLayout *>(m_rare->layout());
    QSet<QString> placed;
    bool rareStarted = false;
    const auto put = [&](const QString &title, const QStringList &names, bool isRare) {
        if (isRare && !std::exchange(rareStarted, true)) {
            m_rareSections = m_sections.size();
        }
        section(title, names, isRare ? rare : content);
        placed.unite(QSet<QString>(names.cbegin(), names.cend()));
    };
    for (const KnownSection &known : knownSections()) {
        QStringList names;
        for (const Known &entry : known.actions) {
            const QString name = QLatin1String(entry.name);
            const QAction *own = action(name);
            if (own || name == Separator || name == Spacer) {
                names << name;
                m_titles.insert(name, entry.title.isEmpty() ? QString() : entry.title.toString());
            }
        }
        put(known.title.toString(), names, known.rare);
    }

    // The fields of the files. Three menus have the same names in them.
    const struct {
        const char *menu;
        QString title;
        KLazyLocalizedString text;
    } fields[]{
        {"sort", i18nc("@title:group of toolbar buttons", "Sorting"), kli18nc("@action toolbar button, %1 is a field of files", "Sort by: %1")},
        {"group_by", i18nc("@title:group of toolbar buttons", "Grouping"), kli18nc("@action toolbar button, %1 is a field of files", "Group by: %1")},
        {"additional_info", i18nc("@title:group of toolbar buttons", "File info"), kli18nc("@action toolbar button, %1 is a field of files", "Show: %1")}};
    for (const auto &field : fields) {
        QStringList names;
        const std::function<void(const QMenu *)> collect = [&](const QMenu *menu) {
            const auto actions = menu->actions();
            for (const QAction *entry : actions) {
                const QString name = entry->objectName();
                if (!name.isEmpty() && action(name) == entry && !placed.contains(name) && !names.contains(name)) {
                    names << name;
                    m_titles.insert(name, KLocalizedString(field.text).subs(plain(entry->text())).toString());
                }
                if (entry->menu()) {
                    collect(entry->menu());
                }
            }
        };
        const QAction *owner = action(QLatin1String(field.menu));
        if (owner && owner->menu()) {
            collect(owner->menu());
            put(field.title, names, true);
        }
    }

    QStringList tabs, other;
    const auto actions = m_window->actionCollection()->actions();
    for (const QAction *entry : actions) {
        const QString name = entry->objectName();
        if (!placed.contains(name) && !name.isEmpty()) {
            (name.startsWith(QLatin1String("activate_tab_")) ? tabs : other) << name;
        }
    }
    put(i18nc("@title:group of toolbar buttons", "Tabs by number"), tabs, true);
    put(i18nc("@title:group of toolbar buttons", "Other"), other, true);
}

void VbdToolBarDialog::section(const QString &title, const QStringList &names, QVBoxLayout *layout)
{
    Section section;
    section.title = new QLabel(title);
    section.title->setFont(pixelFont(this, 13, QFont::DemiBold));
    section.title->setContentsMargins(12, m_sections.isEmpty() ? 14 : 20, 12, 4);
    layout->addWidget(section.title);
    section.box = new QWidget;
    section.grid = new QGridLayout(section.box);
    section.grid->setContentsMargins(0, 0, 0, 0);
    section.grid->setHorizontalSpacing(4);
    section.grid->setVerticalSpacing(0);
    section.grid->setColumnStretch(0, 1);
    section.grid->setColumnStretch(1, 1);
    layout->addWidget(section.box);
    for (const QString &name : names) {
        QAction *own = action(name);
        if (own && !own->isVisible()) {
            continue; // the toolbar would not show it either
        }
        auto *button = new AddButton(name, this->title(name), own, section.box);
        if (own) {
            button->words = QStringList{plain(own->text()), plain(own->iconText()), own->toolTip()}.join(QLatin1Char('\n'));
        }
        connect(button, &QAbstractButton::clicked, this, [this, name] {
            if (action(name)) {
                for (int i = 0; i < m_list->count(); ++i) {
                    if (m_list->item(i)->data(NameRole) == name) {
                        remove(i);
                        return;
                    }
                }
            }
            add(name);
        });
        section.grid->addWidget(button, section.buttons.size() / 2, section.buttons.size() % 2);
        section.buttons << button;
    }
    const bool empty = section.buttons.isEmpty();
    section.title->setVisible(!empty);
    section.box->setVisible(!empty);
    m_sections << section;
}

void VbdToolBarDialog::search(const QString &text)
{
    const QStringList words = text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    bool any = false;
    bool first = true;
    for (const Section &section : std::as_const(m_sections)) {
        int count = 0;
        for (QAbstractButton *button : section.buttons) {
            const QString all = button->text() + QLatin1Char('\n') + static_cast<AddButton *>(button)->words;
            const bool fits = std::all_of(words.cbegin(), words.cend(), [&all](const QString &word) {
                // only the beginnings of words: "tab" is not "editable"
                qsizetype at = -1;
                while ((at = all.indexOf(word, at + 1, Qt::CaseInsensitive)) >= 0) {
                    if (at == 0 || !all.at(at - 1).isLetterOrNumber()) {
                        return true;
                    }
                }
                return false;
            });
            section.grid->removeWidget(button);
            button->setVisible(fits);
            if (fits) {
                section.grid->addWidget(button, count / 2, count % 2);
                ++count;
            }
        }
        section.title->setVisible(count > 0);
        section.box->setVisible(count > 0);
        if (count > 0) {
            section.title->setContentsMargins(12, !std::exchange(first, false) ? 20 : words.isEmpty() ? 14 : 6, 12, 4);
        }
        any |= count > 0;
    }
    m_moreLine->setVisible(words.isEmpty());
    m_rare->setVisible(!words.isEmpty() || m_more->isChecked());
    m_nothing->setVisible(!any);
    m_hint->setVisible(words.isEmpty());
    m_area->verticalScrollBar()->setValue(0);
}

// ---- The file with the buttons

QDomDocument VbdToolBarDialog::read() const
{
    QDomDocument document;
    document.setContent(KXMLGUIFactory::readConfigFile(m_window->xmlFile(), m_window->componentName()));
    return bar(document).isNull() ? standard() : document;
}

QDomDocument VbdToolBarDialog::standard() const
{
    QDomDocument document;
    QFile file(QLatin1String(":/kxmlgui5/") + m_window->componentName() + QLatin1Char('/') + m_window->xmlFile());
    if (file.open(QIODevice::ReadOnly)) {
        document.setContent(file.readAll());
    }
    return document;
}

QDomElement VbdToolBarDialog::bar(const QDomDocument &document)
{
    QDomElement element = document.documentElement().firstChildElement(QStringLiteral("ToolBar"));
    while (!element.isNull() && element.attribute(QStringLiteral("name")) != QLatin1String("mainToolBar")) {
        element = element.nextSiblingElement(QStringLiteral("ToolBar"));
    }
    return element;
}

/** What is seen on the toolbar. The file has the shortcuts in it too. */
QStringList VbdToolBarDialog::signature(QDomDocument document)
{
    QStringList result;
    for (QDomElement child = bar(document).firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        const QString tag = child.tagName();
        if (tag.compare(QLatin1String("text"), Qt::CaseInsensitive) != 0) {
            result << (tag == Separator || tag == Spacer ? tag : child.attribute(QStringLiteral("name")));
        }
    }
    QStringList looks;
    const QDomElement properties = KXMLGUIFactory::actionPropertiesElement(document);
    for (QDomElement child = properties.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        for (const char *key : {"icon", "iconText", "priority"}) {
            const QString value = child.attribute(QLatin1String(key));
            if (!value.isEmpty() && !(key == QByteArray("priority") && value.toInt() == QAction::NormalPriority)) {
                looks << child.attribute(QStringLiteral("name")) + QLatin1Char(' ') + QLatin1String(key) + QLatin1Char('=') + value;
            }
        }
    }
    looks.sort();
    return result + looks;
}

void VbdToolBarDialog::load(const QString &select)
{
    m_loading = true;
    const int current = m_list->currentRow();
    const int scroll = m_list->verticalScrollBar()->value();
    m_list->clear();
    m_elements.clear();
    QDomDocument document = read();
    const QDomElement properties = KXMLGUIFactory::actionPropertiesElement(document);
    for (QDomElement child = bar(document).firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        const QString tag = child.tagName();
        if (tag.compare(QLatin1String("text"), Qt::CaseInsensitive) == 0) {
            continue;
        }
        const bool plainRow = tag == Separator || tag == Spacer;
        const QString name = plainRow ? tag : child.attribute(QStringLiteral("name"));
        const QAction *own = plainRow ? nullptr : action(name);
        const QString changed = entryOf(properties, name).attribute(QStringLiteral("iconText"));
        auto *item = new QListWidgetItem(rowIcon(name, own), own && !changed.isEmpty() ? changed : title(name), m_list);
        item->setData(NameRole, name);
        item->setData(ElementRole, m_elements.size());
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | (own && !isField(name) ? Qt::ItemIsEditable : Qt::NoItemFlags));
        m_elements << child;
        if (!plainRow && (!own || !own->isVisible())) {
            m_list->setRowHidden(m_list->row(item), true); // stays where it is, in case it comes back
        } else if (!select.isEmpty() && name == select) {
            m_list->setCurrentItem(item);
        }
    }
    if (select.isEmpty() && current >= 0) {
        m_list->setCurrentRow(qMin(current, m_list->count() - 1));
    }
    m_list->doItemsLayout();
    m_list->verticalScrollBar()->setValue(scroll);
    m_loading = false;
    sync();
}

void VbdToolBarDialog::sync()
{
    QSet<QString> present;
    for (int i = 0; i < m_list->count(); ++i) {
        present << m_list->item(i)->data(NameRole).toString();
    }
    for (const Section &section : std::as_const(m_sections)) {
        for (QAbstractButton *button : section.buttons) {
            const auto *entry = static_cast<AddButton *>(button);
            button->setChecked(entry->action && present.contains(entry->name));
            button->update();
        }
    }
    m_undoButton->setEnabled(!m_undo.isEmpty());
    m_resetButton->setEnabled(signature(read()) != signature(standard()));
}

void VbdToolBarDialog::store()
{
    QDomDocument document = read();
    QDomElement toolBar = bar(document);
    for (QDomElement child = toolBar.firstChildElement(); !child.isNull();) {
        const QDomElement next = child.nextSiblingElement();
        if (child.tagName().compare(QLatin1String("text"), Qt::CaseInsensitive) != 0) {
            toolBar.removeChild(child);
        }
        child = next;
    }
    for (int i = 0; i < m_list->count(); ++i) {
        toolBar.appendChild(document.importNode(m_elements.at(m_list->item(i)->data(ElementRole).toInt()), true));
    }
    toolBar.setAttribute(QStringLiteral("noMerge"), QStringLiteral("1"));
    write(document, true);
    sync();
}

void VbdToolBarDialog::write(const QDomDocument &document, bool rebuild)
{
    m_undo << read().toString();
    KXMLGUIFactory::saveConfigFile(document, m_window->xmlFile(), m_window->componentName());
    if (rebuild) {
        Q_EMIT layoutChanged();
    }
}

/** Gives the actions the names and icons of the file: KDE only adds what is written there and forgets nothing. */
void VbdToolBarDialog::applyLooks(QDomDocument before, QDomDocument after)
{
    const QDomElement old = KXMLGUIFactory::actionPropertiesElement(before), now = KXMLGUIFactory::actionPropertiesElement(after);
    QSet<QString> names;
    for (const QDomElement &properties : {old, now}) {
        for (QDomElement child = properties.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
            names << child.attribute(QStringLiteral("name"));
        }
    }
    const QString icon = QStringLiteral("icon"), text = QStringLiteral("iconText"), priority = QStringLiteral("priority");
    for (const QString &name : std::as_const(names)) {
        QAction *own = action(name);
        if (!own) {
            continue;
        }
        const QDomElement from = entryOf(old, name), to = entryOf(now, name);
        if (from.attribute(icon) != to.attribute(icon)) {
            own->setIcon(to.attribute(icon).isEmpty() ? m_looks.value(name).icon : QIcon::fromTheme(to.attribute(icon)));
        }
        if (from.attribute(text) != to.attribute(text)) {
            own->setIconText(to.attribute(text).isEmpty() ? m_looks.value(name).text : to.attribute(text));
        }
        if (from.attribute(priority) != to.attribute(priority)) {
            own->setPriority(to.attribute(priority).isEmpty() ? QAction::NormalPriority : QAction::Priority(to.attribute(priority).toInt()));
        }
    }
}

void VbdToolBarDialog::setProperty(const QString &name, const QString &key, const QString &value)
{
    const QDomDocument before = read();
    QDomDocument document = before.cloneNode().toDocument();
    QDomElement properties = KXMLGUIFactory::actionPropertiesElement(document);
    QDomElement element = KXMLGUIFactory::findActionByName(properties, name, true);
    if (element.attribute(key) == value) {
        return;
    }
    if (value.isEmpty()) {
        element.removeAttribute(key);
    } else {
        element.setAttribute(key, value);
    }
    write(document, false);
    applyLooks(before, document);
}

// ---- What the user does

void VbdToolBarDialog::add(const QString &name, int row)
{
    if (row < 0) {
        row = m_list->currentRow() + 1;
        if (row == 0) {
            // the main menu stays in the corner
            row = m_list->count();
            if (row > 0 && m_list->item(row - 1)->data(NameRole) == QLatin1String("hamburger_menu")) {
                --row;
            }
        }
    }
    const bool plainRow = name == Separator || name == Spacer;
    const QAction *own = plainRow ? nullptr : action(name);
    if (!plainRow && !own) {
        return;
    }
    QDomDocument document;
    QDomElement element = document.createElement(plainRow ? name : QStringLiteral("Action"));
    if (!plainRow) {
        element.setAttribute(QStringLiteral("name"), name);
    }
    document.appendChild(element);
    m_loading = true;
    auto *item = new QListWidgetItem;
    item->setData(NameRole, name);
    item->setData(ElementRole, m_elements.size());
    m_elements << element;
    m_list->insertItem(row, item);
    m_loading = false;
    store();
    load(); // with the name and the icon
    m_list->setCurrentRow(row);
    m_list->scrollToItem(m_list->currentItem());
}

void VbdToolBarDialog::remove(int row)
{
    if (row < 0 || row >= m_list->count()) {
        return;
    }
    delete m_list->takeItem(row);
    store();
}

void VbdToolBarDialog::rename(QListWidgetItem *item)
{
    if (m_loading) {
        return;
    }
    const QString name = item->data(NameRole).toString();
    const QString text = item->text().trimmed();
    const bool usual = text.isEmpty() || text == title(name);
    setProperty(name, QStringLiteral("iconText"), usual ? QString() : text);
    // the item is in use until the end of this signal
    QMetaObject::invokeMethod(
        this,
        [this] {
            load();
        },
        Qt::QueuedConnection);
}

void VbdToolBarDialog::chooseIcon(const QString &name)
{
    auto *dialog = new KIconDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(i18nc("@title:window", "Icon of “%1”", title(name)));
    dialog->setup(KIconLoader::Toolbar, KIconLoader::Action);
    connect(dialog, &KIconDialog::newIconName, this, [this, name](const QString &icon) {
        if (!icon.isEmpty()) {
            setProperty(name, QStringLiteral("icon"), icon);
            load();
        }
    });
    dialog->open();
}

void VbdToolBarDialog::showMenu(int row, const QPoint &globalPos)
{
    QListWidgetItem *item = m_list->item(row);
    if (!item) {
        return;
    }
    const QString name = item->data(NameRole).toString();
    QAction *own = action(name);
    auto *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("vbdToolBarRowMenu"));
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    if (own && !isField(name)) {
        QAction *edit = menu->addAction(i18nc("@action:inmenu", "Rename"), m_list, [this, item] {
            m_list->editItem(item);
        });
        edit->setShortcut(Qt::Key_F2);
        menu->addAction(i18nc("@action:inmenu", "Change icon…"), this, [this, name] {
            chooseIcon(name);
        });
        QDomDocument document = read();
        const QDomElement properties = entryOf(KXMLGUIFactory::actionPropertiesElement(document), name);
        if (properties.hasAttribute(QStringLiteral("icon")) || properties.hasAttribute(QStringLiteral("iconText"))) {
            menu->addAction(i18nc("@action:inmenu", "Usual name and icon"), this, [this, name] {
                const int before = m_undo.size();
                setProperty(name, QStringLiteral("iconText"), {});
                setProperty(name, QStringLiteral("icon"), {});
                if (m_undo.size() > before + 1) {
                    m_undo.removeLast(); // one step back for both
                }
                load();
            });
        }
        // Only next to the icons may a button go without its text
        if (m_window->toolBar()->toolButtonStyle() == Qt::ToolButtonTextBesideIcon && !own->icon().isNull()) {
            auto *text = new QAction(menu);
            text->setCheckable(true);
            text->setChecked(own->priority() >= QAction::NormalPriority);
            connect(text, &QAction::triggered, this, [this, name](bool on) {
                setProperty(name, QStringLiteral("priority"), QString::number(on ? QAction::NormalPriority : QAction::LowPriority));
                sync();
            });
            menu->addAction(new VbdMenu::Switch(text, i18nc("@option:check", "Text beside the icon"), menu));
        }
        menu->addSeparator();
    }
    int first = 0, last = m_list->count() - 1;
    while (first < last && m_list->isRowHidden(first)) {
        ++first;
    }
    while (last > first && m_list->isRowHidden(last)) {
        --last;
    }
    QAction *up = menu->addAction(i18nc("@action:inmenu", "Move up"), m_list, [this, row] {
        m_list->moveRow(row, row - 1);
    });
    up->setShortcut(Qt::ALT | Qt::Key_Up);
    up->setEnabled(row > first);
    QAction *down = menu->addAction(i18nc("@action:inmenu", "Move down"), m_list, [this, row] {
        m_list->moveRow(row, row + 2);
    });
    down->setShortcut(Qt::ALT | Qt::Key_Down);
    down->setEnabled(row < last);
    menu->addSeparator();
    QAction *off = menu->addAction(i18nc("@action:inmenu", "Take off the toolbar"), this, [this, row] {
        remove(row);
    });
    off->setShortcut(Qt::Key_Delete);
    menu->popup(globalPos);
}

void VbdToolBarDialog::undo()
{
    if (m_undo.isEmpty()) {
        return;
    }
    const QDomDocument before = read();
    QDomDocument document;
    document.setContent(m_undo.takeLast());
    KXMLGUIFactory::saveConfigFile(document, m_window->xmlFile(), m_window->componentName());
    applyLooks(before, document);
    Q_EMIT layoutChanged();
    load();
}

void VbdToolBarDialog::reset()
{
    const QDomDocument before = read();
    QDomDocument document = before.cloneNode().toDocument();
    QDomDocument usual = standard();
    document.documentElement().replaceChild(document.importNode(bar(usual), true), bar(document));
    const QDomElement properties = KXMLGUIFactory::actionPropertiesElement(document);
    const QDomElement usualProperties = KXMLGUIFactory::actionPropertiesElement(usual);
    for (QDomElement child = properties.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        // the shortcuts of the user stay
        for (const char *key : {"icon", "iconText", "priority"}) {
            const QString value = entryOf(usualProperties, child.attribute(QStringLiteral("name"))).attribute(QLatin1String(key));
            if (value.isEmpty()) {
                child.removeAttribute(QLatin1String(key));
            } else {
                child.setAttribute(QLatin1String(key), value);
            }
        }
    }
    for (QDomElement child = usualProperties.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        if (entryOf(properties, child.attribute(QStringLiteral("name"))).isNull()) {
            document.documentElement().firstChildElement(QStringLiteral("ActionProperties")).appendChild(document.importNode(child, true));
        }
    }
    write(document, false);
    applyLooks(before, document);
    Q_EMIT layoutChanged();
    load();
}

void VbdToolBarDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Find)) {
        m_search->setFocus(Qt::ShortcutFocusReason);
        m_search->selectAll();
        return;
    }
    if (event->matches(QKeySequence::Undo)) {
        undo();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        return; // QDialog would press the first button it finds
    }
    QDialog::keyPressEvent(event);
}

bool VbdToolBarDialog::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_search && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape && !m_search->text().isEmpty()) {
            m_search->clear();
            return true;
        }
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Down) {
            for (const Section &section : std::as_const(m_sections)) {
                for (QAbstractButton *button : section.buttons) {
                    if (button->isVisible()) {
                        if (key == Qt::Key_Down) {
                            button->setFocus(Qt::TabFocusReason);
                        } else if (!m_search->text().isEmpty() && !button->isChecked()) {
                            button->click();
                        }
                        return true;
                    }
                }
            }
            return true;
        }
    }
    return QDialog::eventFilter(object, event);
}

#include "moc_vbdtoolbardialog.cpp"
