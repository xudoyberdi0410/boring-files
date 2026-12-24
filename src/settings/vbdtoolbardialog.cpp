/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdtoolbardialog.h"

#include "vbdactionnames.h"
#include "vbdicondialog.h"
#include "vbdsettingsrows.h"
#include "vbdwindowsize.h"

#include <KActionCollection>
#include <KActionMenu>
#include <KLocalizedString>
#include <KToolBar>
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
using VbdActions::plain;

namespace
{
constexpr int BarWidth = 232;
constexpr int NameRole = Qt::UserRole; // the name of the action, or Separator or Spacer
constexpr int ElementRole = Qt::UserRole + 1; // the index in VbdToolBarDialog::m_elements
// The tags of a line and of a space in the file
const QString Separator = QStringLiteral("Separator");
const QString Spacer = QStringLiteral("Spacer");
/** The attributes in "ActionProperties" that this window changes. The shortcuts are there too and belong to another window. */
constexpr const char *LookKeys[] = {"icon", "iconText", "priority"};

/** The entry of an action in "ActionProperties", may be null. */
QDomElement entryOf(QDomElement properties, const QString &action)
{
    return KXMLGUIFactory::findActionByName(properties, action, false);
}

/** An empty \a value removes the attribute. */
void writeAttribute(QDomElement element, const QString &key, const QString &value)
{
    if (value.isEmpty()) {
        element.removeAttribute(key);
    } else {
        element.setAttribute(key, value);
    }
}

/** The actions that have an entry in at least one of two "ActionProperties". */
QSet<QString> actionNames(const QDomElement &first, const QDomElement &second)
{
    QSet<QString> names;
    for (const QDomElement &properties : {first, second}) {
        for (QDomElement child = properties.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
            names << child.attribute(QStringLiteral("name"));
        }
    }
    return names;
}

/** Takes the names and icons in \a document back to \a before, but only those that differ between \a before and \a after. */
void revertLooks(QDomDocument document, QDomDocument before, QDomDocument after)
{
    QDomElement properties = KXMLGUIFactory::actionPropertiesElement(document);
    const QDomElement old = KXMLGUIFactory::actionPropertiesElement(before), changed = KXMLGUIFactory::actionPropertiesElement(after);
    const QSet<QString> names = actionNames(old, changed);
    for (const QString &name : names) {
        for (const char *look : LookKeys) {
            const QString key = QLatin1String(look);
            const QString value = entryOf(old, name).attribute(key);
            if (value != entryOf(changed, name).attribute(key)) {
                writeAttribute(KXMLGUIFactory::findActionByName(properties, name, !value.isEmpty()), key, value);
            }
        }
    }
}

/** Whether \a name is a line or a space, which are no actions and have nothing to change. */
bool isGap(const QString &name)
{
    return name == Separator || name == Spacer;
}

bool isText(const QDomElement &element)
{
    return element.tagName().compare(QLatin1String("text"), Qt::CaseInsensitive) == 0;
}

/** The name of a button in the file, or Separator or Spacer. */
QString nameOf(const QDomElement &element)
{
    return isGap(element.tagName()) ? element.tagName() : element.attribute(QStringLiteral("name"));
}

QIcon rowIcon(const QString &name, const QAction *action)
{
    if (name == Separator) {
        return QIcon::fromTheme(QStringLiteral("vbd-toolbar-line"));
    }
    if (name == Spacer) {
        return QIcon::fromTheme(QStringLiteral("vbd-toolbar-space"));
    }
    // A button without an icon shows only its text
    return !action || action->icon().isNull() ? QIcon::fromTheme(QStringLiteral("vbd-label-only")) : action->icon();
}

/** The picture under the pointer while a button is dragged. */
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

/** Starts to drag a button. It ends in VbdToolBarList::dropEvent() or Catalog::dropEvent(). */
void drag(QWidget *source, const QString &name, const QIcon &icon, const QString &text)
{
    auto *mime = new QMimeData;
    mime->setData(QLatin1String(VbdToolBarList::MimeType), name.toUtf8());
    auto *drag = new QDrag(source);
    drag->setMimeData(mime);
    drag->setPixmap(dragPicture(source, icon, text));
    drag->setHotSpot(QPoint(20, 16));
    drag->exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);
}

/** Something that can be on the toolbar. A click adds it or takes it off, and it can be dragged to its place. */
class AddButton : public PlainButton
{
public:
    AddButton(const QString &name, const QString &title, QAction *action, QWidget *parent)
        : PlainButton(parent)
        , name(name)
        , action(action)
    {
        setText(title);
        setCheckable(action != nullptr);
        setFixedHeight(32);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }

    const QString name;
    QAction *const action; // null for a line or a space. There may be many of them, so they are never checked
    QString words; // more text for the search

protected:
    void nextCheckState() override
    {
        // A click does not change it. The dialog does, when the toolbar has the button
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

/** Everything that can be on the toolbar. A button that is dragged here from the list is taken off the toolbar. */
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
            // Later, because the list still uses the row until the drag is over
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

/** Whether the action is a field on the toolbar. It shows neither its name nor its icon, so they cannot be changed. */
bool isField(const QString &name)
{
    return name == QLatin1String("url_navigators") || name == QLatin1String("zoom");
}

/** The field for a new name inside the list. */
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

/** Paints a button in the list, with its icon, its name and the small buttons at the end of the row. */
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

        const bool hasParts = m_list->hasParts(index);
        const bool gap = isGap(index.data(NameRole).toString());
        const QRect line = row.adjusted(38, 0, hasParts ? (gap ? -34 : -60) : -8, 0);
        painter->setPen(VbdMenu::tint(m_list, gap ? 0.7 : 1));
        painter->drawText(flip(line),
                          Qt::AlignVCenter | Qt::AlignAbsolute | (option.direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft),
                          option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, line.width()));
        if (hasParts) {
            paintPart(painter, VbdToolBarList::Remove, option, hover);
            if (!gap) {
                paintPart(painter, VbdToolBarList::More, option, hover);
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
        colors.setColor(QPalette::Base, Qt::transparent); // NameEdit paints it
        edit->setPalette(colors);
        return edit;
    }

    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        editor->setGeometry(QStyle::visualRect(option.direction, option.rect, option.rect.adjusted(32, 2, -4, -2)));
    }

private:
    void paintPart(QPainter *painter, VbdToolBarList::Part part, const QStyleOptionViewItem &option, bool rowIsHovered) const
    {
        const QRect place = VbdToolBarList::partRect(option.rect, part, option.direction);
        const bool hovered = rowIsHovered && m_list->hoverPart() == part;
        if (hovered) {
            VbdMenu::plate(painter, place, 4, VbdMenu::tint(m_list, 0.12));
        }
        const QIcon icon = QIcon::fromTheme(part == VbdToolBarList::Remove ? QStringLiteral("window-close") : QStringLiteral("overflow-menu"));
        painter->setOpacity(hovered ? 1 : 0.7);
        painter->drawPixmap(place.topLeft() + QPoint(4, 4), icon.pixmap(QSize(16, 16), m_list->devicePixelRatioF()));
        painter->setOpacity(1);
    }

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
        if (!isGap(index.data(NameRole).toString()) && partRect(row, More, layoutDirection()).contains(pos)) {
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
    const bool hadCurrentRow = currentRow() >= 0;
    QListWidget::focusInEvent(event);
    if (!hadCurrentRow) {
        setCurrentRow(-1); // Qt has selected the first row, and new buttons would be added after it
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
        return; // so that no drag begins on the small buttons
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
    // Go past the hidden rows, or the button would not seem to move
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
    // Later, because the window is updated and the drag is not over yet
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
    setWindowTitle(markedTitle(i18nc("@title:window", "Toolbar Buttons")));

    auto *layout = bareLayout<QVBoxLayout>(this);
    addHeader(layout);
    auto *body = new QHBoxLayout;
    body->setContentsMargins(8, 0, 0, 8);
    body->setSpacing(0);
    addBar(body);
    addCatalog(body);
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
    restoreWindowSize(this, QStringLiteral("ToolBarWindow"));
}

void VbdToolBarDialog::addHeader(QVBoxLayout *layout)
{
    auto *header = new Header(this);
    header->setFixedHeight(46);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(20, 0, 6, 0);
    headerLayout->setSpacing(0);
    auto *name = new QLabel(i18nc("@title", "On the toolbar"), header);
    name->setFont(pixelFont(this, 15, QFont::DemiBold));
    name->setFixedWidth(BarWidth + 8 + 28 - 20); // so that the search field begins above the catalog
    headerLayout->addWidget(name);
    m_search = createSearchField(i18nc("@info:placeholder", "Search buttons"), header);
    m_search->setFixedWidth(240);
    m_search->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, &VbdToolBarDialog::search);
    headerLayout->addWidget(m_search);
    headerLayout->addStretch(1);
    addCloseButton(headerLayout, this, &QWidget::close);
    layout->addWidget(header);
}

/** The buttons that are on the toolbar, on the left side of the window. */
void VbdToolBarDialog::addBar(QHBoxLayout *body)
{
    auto *card = new Card(this);
    card->setFixedWidth(BarWidth);
    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(0);
    auto *hint = new Caption(i18nc("@info", "Drag to change the order"), 12, card);
    hint->setContentsMargins(12, 4, 12, 6);
    layout->addWidget(hint);
    m_list = new VbdToolBarList(card);
    m_list->setAccessibleName(i18nc("@title", "On the toolbar"));
    layout->addWidget(m_list, 1);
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
    layout->addLayout(foot);
    body->addWidget(card);
}

/** Everything that can be on the toolbar, on the right side of the window. */
void VbdToolBarDialog::addCatalog(QHBoxLayout *body)
{
    m_area = createScrollArea(this);
    m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *content = new Catalog(m_list);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(16, 0, 16, 16);
    layout->setSpacing(0);
    layout->setAlignment(Qt::AlignTop);
    m_rare = new QWidget(content);
    m_rare->hide();
    auto *rareLayout = bareLayout<QVBoxLayout>(m_rare);
    m_more = createMoreButton(i18nc("@action:button", "More buttons"), i18nc("@action:button", "Fewer buttons"), content);
    connect(m_more, &QAbstractButton::toggled, m_rare, &QWidget::setVisible);
    m_nothing = new Caption(i18nc("@info", "Nothing found. Try another word."), 13, content);
    m_nothing->setContentsMargins(12, 8, 12, 8);
    m_nothing->hide();
    m_hint = new Caption(i18nc("@info", "Click to add a button or take it off, or drag it to its place"), 12, content);
    m_hint->setContentsMargins(12, 8, 12, 0);
    layout->addWidget(m_hint);
    layout->addWidget(m_nothing);
    addSections(layout, rareLayout);
    m_moreLine = new QWidget(content);
    auto *moreLayout = new QHBoxLayout(m_moreLine);
    moreLayout->setContentsMargins(12, 20, 12, 0);
    moreLayout->addWidget(m_more);
    layout->addWidget(m_moreLine);
    layout->addWidget(m_rare);
    m_area->setWidget(content);
    shareMarginWithScrollBar(m_area, layout);
    body->addWidget(m_area, 1);
}

VbdToolBarDialog::~VbdToolBarDialog()
{
    saveWindowSize(this, QStringLiteral("ToolBarWindow"));
}

QAction *VbdToolBarDialog::action(const QString &name) const
{
    return m_window->actionCollection()->action(name);
}

QString VbdToolBarDialog::title(const QString &name) const
{
    const QString title = m_titles.value(name);
    const QAction *own = action(name);
    return title.isEmpty() && own ? plain(own->text()) : title;
}

void VbdToolBarDialog::addSections(QVBoxLayout *common, QVBoxLayout *rare)
{
    const auto groups = VbdActions::groups(m_window->actionCollection());
    for (const VbdActions::Group &group : groups) {
        QStringList names;
        for (const VbdActions::Entry &entry : group.actions) {
            names << entry.name;
            m_titles.insert(entry.name, entry.title);
        }
        addSection(group.title, names, group.rare ? rare : common);
    }
}

void VbdToolBarDialog::addSection(const QString &title, const QStringList &names, QVBoxLayout *layout)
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
            toggle(name);
        });
        section.grid->addWidget(button, section.buttons.size() / 2, section.buttons.size() % 2);
        section.buttons << button;
    }
    const bool empty = section.buttons.isEmpty();
    section.title->setVisible(!empty);
    section.box->setVisible(!empty);
    m_sections << section;
}

void VbdToolBarDialog::toggle(const QString &name)
{
    if (action(name)) { // a line or a space is always added
        for (int i = 0; i < m_list->count(); ++i) {
            if (m_list->item(i)->data(NameRole) == name) {
                remove(i);
                return;
            }
        }
    }
    add(name);
}

void VbdToolBarDialog::search(const QString &text)
{
    const QStringList words = text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    bool isFirst = true; // the first visible section has less space above
    for (const Section &section : std::as_const(m_sections)) {
        int count = 0;
        for (QAbstractButton *button : section.buttons) {
            const QString searchable = button->text() + QLatin1Char('\n') + static_cast<AddButton *>(button)->words;
            const bool fits = VbdActions::fits(searchable, words);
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
            section.title->setContentsMargins(12, !std::exchange(isFirst, false) ? 20 : words.isEmpty() ? 14 : 6, 12, 4);
        }
    }
    m_moreLine->setVisible(words.isEmpty());
    m_rare->setVisible(!words.isEmpty() || m_more->isChecked());
    m_nothing->setVisible(isFirst);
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

/** The names of the buttons in their order, with Separator and Spacer between them. */
QStringList VbdToolBarDialog::buttons(const QDomDocument &document)
{
    QStringList result;
    for (QDomElement child = bar(document).firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        if (!isText(child)) {
            result << nameOf(child);
        }
    }
    return result;
}

/** Two files with the same signature give the same toolbar. The shortcuts, which are in the file too, do not count. */
QStringList VbdToolBarDialog::signature(QDomDocument document)
{
    QStringList looks;
    const QDomElement properties = KXMLGUIFactory::actionPropertiesElement(document);
    for (QDomElement child = properties.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        for (const char *key : LookKeys) {
            const QString value = child.attribute(QLatin1String(key));
            if (!value.isEmpty() && !(key == QByteArray("priority") && value.toInt() == QAction::NormalPriority)) {
                looks << child.attribute(QStringLiteral("name")) + QLatin1Char(' ') + QLatin1String(key) + QLatin1Char('=') + value;
            }
        }
    }
    looks.sort();
    return buttons(document) + looks;
}

void VbdToolBarDialog::load()
{
    m_loading = true;
    const int current = m_list->currentRow();
    const int scroll = m_list->verticalScrollBar()->value();
    m_list->clear();
    m_elements.clear();
    QDomDocument document = read();
    const QDomElement properties = KXMLGUIFactory::actionPropertiesElement(document);
    for (QDomElement child = bar(document).firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        if (isText(child)) {
            continue;
        }
        const QString name = nameOf(child);
        const QAction *own = isGap(name) ? nullptr : action(name);
        const QString changed = entryOf(properties, name).attribute(QStringLiteral("iconText"));
        auto *item = new QListWidgetItem(rowIcon(name, own), own && !changed.isEmpty() ? changed : title(name), m_list);
        item->setData(NameRole, name);
        item->setData(ElementRole, m_elements.size());
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | (own && !isField(name) ? Qt::ItemIsEditable : Qt::NoItemFlags));
        m_elements << child;
        if (!isGap(name) && (!own || !own->isVisible())) {
            m_list->setRowHidden(m_list->row(item), true); // it is not removed, because the action may become available again
        }
    }
    if (current >= 0) {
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
        if (!isText(child)) {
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
    m_undo << Step{read(), document};
    KXMLGUIFactory::saveConfigFile(document, m_window->xmlFile(), m_window->componentName());
    if (rebuild) {
        Q_EMIT layoutChanged();
    }
}

/**
 * Gives the actions the names and icons that have changed between \a before and \a after.
 *
 * KDE only applies what is in the file. When something is removed from it, the actions would keep it until the next start.
 */
void VbdToolBarDialog::applyLooks(QDomDocument before, QDomDocument after)
{
    const QDomElement old = KXMLGUIFactory::actionPropertiesElement(before), now = KXMLGUIFactory::actionPropertiesElement(after);
    const QSet<QString> names = actionNames(old, now);
    const QString icon = QStringLiteral("icon"), text = QStringLiteral("iconText"), priority = QStringLiteral("priority");
    for (const QString &name : names) {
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
    writeAttribute(element, key, value);
    write(document, false);
    applyLooks(before, document);
}

// ---- What the user does

void VbdToolBarDialog::add(const QString &name, int row)
{
    if (row < 0) {
        row = m_list->currentRow() + 1;
        if (row == 0) {
            // Add it at the end, but the main menu stays the last one
            row = m_list->count();
            if (row > 0 && m_list->item(row - 1)->data(NameRole) == QLatin1String("hamburger_menu")) {
                --row;
            }
        }
    }
    const bool gap = isGap(name);
    if (!gap && !action(name)) {
        return;
    }
    QDomDocument document;
    QDomElement element = document.createElement(gap ? name : QStringLiteral("Action"));
    if (!gap) {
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
    load(); // gives the new row its name and its icon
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
    // Later, because the list still uses the item while it sends the signal
    QMetaObject::invokeMethod(
        this,
        [this] {
            load();
        },
        Qt::QueuedConnection);
}

void VbdToolBarDialog::chooseIcon(const QString &name)
{
    const auto setIcon = [this, name](const QString &icon) {
        setProperty(name, QStringLiteral("icon"), icon);
        load();
    };
    QDomDocument document = read();
    const bool changed = entryOf(KXMLGUIFactory::actionPropertiesElement(document), name).hasAttribute(QStringLiteral("icon"));
    const QAction *own = action(name);
    std::function<void()> resetIcon;
    if (changed) {
        resetIcon = [setIcon] {
            setIcon({});
        };
    }
    VbdIconDialog::choose(this, own ? own->icon().name() : QString(), setIcon, resetIcon);
}

void VbdToolBarDialog::showMenu(int row, const QPoint &globalPos)
{
    QListWidgetItem *item = m_list->item(row);
    if (!item) {
        return;
    }
    const QString name = item->data(NameRole).toString();
    const QAction *own = action(name);
    auto *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("vbdToolBarRowMenu"));
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    if (own && !isField(name)) {
        addLookActions(menu, item);
        menu->addSeparator();
    }
    // The first and the last visible row cannot move any further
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

/** Adds the entries that change the name and the icon of the button in \a item. */
void VbdToolBarDialog::addLookActions(QMenu *menu, QListWidgetItem *item)
{
    const QString name = item->data(NameRole).toString();
    const QAction *own = action(name);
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
            resetLook(name);
        });
    }
    // A button can only be without a text if the toolbar shows the text beside the icon, and if there is an icon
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
}

void VbdToolBarDialog::resetLook(const QString &name)
{
    const int before = m_undo.size();
    setProperty(name, QStringLiteral("iconText"), {});
    setProperty(name, QStringLiteral("icon"), {});
    if (m_undo.size() > before + 1) { // both have changed. Make one step of the two, so that undo() takes them back together
        const Step last = m_undo.takeLast();
        m_undo.last().after = last.after;
    }
    load();
}

void VbdToolBarDialog::undo()
{
    if (m_undo.isEmpty()) {
        return;
    }
    // Take back only the changes of this step. The file may have changed since then, because another window of the program or
    // the window with the shortcuts can write into it too
    const Step step = m_undo.takeLast();
    const QDomDocument before = read();
    QDomDocument document = before.cloneNode().toDocument();
    if (buttons(step.before) != buttons(step.after)) {
        document.documentElement().replaceChild(document.importNode(bar(step.before), true), bar(document));
    }
    revertLooks(document, step.before, step.after);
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
        // The shortcuts are in the same element, and they are not reset
        for (const char *key : LookKeys) {
            const QString value = entryOf(usualProperties, child.attribute(QStringLiteral("name"))).attribute(QLatin1String(key));
            writeAttribute(child, QLatin1String(key), value);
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
        return; // or QDialog would click some button
    }
    QDialog::keyPressEvent(event);
}

QAbstractButton *VbdToolBarDialog::firstVisibleButton() const
{
    for (const Section &section : m_sections) {
        for (QAbstractButton *button : section.buttons) {
            if (button->isVisible()) {
                return button;
            }
        }
    }
    return nullptr;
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
            QAbstractButton *button = firstVisibleButton();
            if (button && key == Qt::Key_Down) {
                button->setFocus(Qt::TabFocusReason);
            } else if (button && !m_search->text().isEmpty() && !button->isChecked()) {
                button->click();
            }
            return true;
        }
    }
    return QDialog::eventFilter(object, event);
}

#include "moc_vbdtoolbardialog.cpp"
