/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: parts for the menus of the toolbar: a row of tiles, a slider and switches. They are widget actions and not widgets,
// because KHamburgerMenu moves the actions into a menu of its own.
#include <KColorScheme>
#include <KColorUtils>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QAbstractButton>
#include <QCoreApplication>
#include <QEnterEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSlider>
#include <QStyle>
#include <QWidgetAction>

#include <functional>

namespace VbdMenu
{
constexpr int RowHeight = 28, TextLeft = 12, Width = 360;

/** The color of the text of \a widget, more transparent the smaller \a alpha is. */
inline QColor tint(const QWidget *widget, qreal alpha)
{
    QColor color = widget->palette().color(widget->isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Text);
    color.setAlphaF(color.alphaF() * alpha);
    return color;
}

/** A color from the settings of our style. With the colors of the desktop it is not set, and \a fallback is one of those. */
inline QColor styleColor(const char *key, const QColor &fallback)
{
    return KSharedConfig::openConfig(QStringLiteral("darklyrc"))->group(QStringLiteral("VBD")).readEntry(key, fallback);
}

/** The fill of buttons that delete something, and of the cross of a window under the pointer. */
inline QColor dangerFill()
{
    return styleColor("DangerFill", KColorScheme(QPalette::Active, KColorScheme::Window).foreground(KColorScheme::NegativeText).color());
}

/** The color for text on \a fill: white, or almost black when the desktop has a light accent. */
inline QColor inkOn(const QColor &fill)
{
    return KColorUtils::contrastRatio(fill, Qt::white) >= 3 ? QColor(Qt::white) : QColor(0x1a, 0x1a, 0x1a);
}

/** The color of a bar that shows how full a disk is. \a used is between 0 and 1, \a usual is the color with enough space left. */
inline QColor fullnessColor(qreal used, const QColor &usual)
{
    const KColorScheme scheme(QPalette::Active, KColorScheme::Window);
    return used > 0.95 ? scheme.foreground(KColorScheme::NegativeText).color() : used > 0.85 ? scheme.foreground(KColorScheme::NeutralText).color() : usual;
}

/** Paints \a icon in one \a color. */
inline QPixmap tintedIcon(const QIcon &icon, const QSize &size, qreal devicePixelRatio, const QColor &color)
{
    QPixmap pixmap = icon.pixmap(size, devicePixelRatio);
    if (!pixmap.isNull()) {
        QPainter painter(&pixmap);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(pixmap.rect(), color);
    }
    return pixmap;
}

/** Paints a rounded rectangle. The border is inside \a rect, and \a radius is the one of the outer edge. */
inline void plate(QPainter *painter, const QRectF &rect, qreal radius, const QColor &fill, const QColor &border = Qt::transparent, qreal width = 1)
{
    const qreal inset = width / 2;
    painter->setBrush(fill);
    painter->setPen(border.alpha() ? QPen(border, width) : QPen(Qt::NoPen));
    painter->drawRoundedRect(border.alpha() ? rect.adjusted(inset, inset, -inset, -inset) : rect,
                             radius - (border.alpha() ? inset : 0),
                             radius - (border.alpha() ? inset : 0));
}

/** Paints a switch. It is described in docs/02-design-system/components/03-selection-controls.md under "Toggle". */
inline void paintSwitch(QPainter *painter, const QWidget *widget, const QRectF &track, bool on, bool hover)
{
    const QColor accent = styleColor("AccentFill", widget->palette().color(QPalette::Highlight));
    plate(painter, track, 6, on ? accent : tint(widget, 0.05), on ? QColor(Qt::transparent) : tint(widget, hover ? 0.35 : 0.22));
    const bool right = on != widget->isRightToLeft();
    const QRectF thumb(right ? track.right() - 15 : track.left() + 3, track.top() + 3, 12, 12);
    plate(painter, thumb, 4, on ? inkOn(accent) : tint(widget, hover ? 0.9 : 0.6));
}

/** The widget of an action in a menu. When the pointer is over it, the ordinary rows of the menu lose their highlight. */
class Holder : public QWidget
{
public:
    Holder(QWidgetAction *action, QWidget *parent)
        : QWidget(parent)
        , m_action(action)
    {
        setFocusPolicy(Qt::StrongFocus);
    }

protected:
    void enterEvent(QEnterEvent *event) override
    {
        if (auto *menu = qobject_cast<QMenu *>(parentWidget()); menu && menu->activeAction() != m_action) {
            menu->setActiveAction(m_action);
        }
        QWidget::enterEvent(event);
    }

private:
    QWidgetAction *m_action;
};

/** A button that shows the state of an action and triggers it. */
class Button : public QAbstractButton
{
public:
    Button(QAction *action, const QString &text, QWidget *parent)
        : QAbstractButton(parent)
        , m_action(action)
    {
        setText(text);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        connect(action, &QAction::changed, this, &Button::sync);
        connect(this, &QAbstractButton::clicked, this, &Button::run);
        sync();
    }

    bool closesMenu = false;

protected:
    void focusInEvent(QFocusEvent *event) override
    {
        m_ring = event->reason() != Qt::MouseFocusReason && event->reason() != Qt::PopupFocusReason && event->reason() != Qt::ActiveWindowFocusReason;
        QAbstractButton::focusInEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        const int key = event->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            click();
        } else if (key == Qt::Key_Space) {
            QAbstractButton::keyPressEvent(event);
        } else if ((key == Qt::Key_Left || key == Qt::Key_Right) && moveFocus((key == Qt::Key_Right) != isRightToLeft() ? 1 : -1)) {
            event->accept();
        } else {
            event->ignore(); // the menu moves to the next row
        }
    }

    bool ring() const
    {
        return m_ring && hasFocus();
    }

    QAction *m_action;

private:
    void sync()
    {
        setEnabled(m_action->isEnabled());
        setCheckable(m_action->isCheckable());
        setChecked(m_action->isChecked());
        const QString shortcut = m_action->shortcut().toString(QKeySequence::NativeText);
        setToolTip(shortcut.isEmpty() ? QString() : shortcut);
        update();
    }

    void run()
    {
        QAction *action = m_action;
        if (closesMenu) {
            window()->close();
            // Later, because KHamburgerMenu may delete the menu together with this button
            QMetaObject::invokeMethod(action, &QAction::trigger, Qt::QueuedConnection);
        } else {
            action->trigger();
            sync(); // the click has toggled the button, but the action may have stayed as it was
        }
    }

    bool moveFocus(int step)
    {
        const auto buttons = parentWidget()->findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly);
        for (qsizetype i = buttons.indexOf(this) + step; i >= 0 && i < buttons.size(); i += step) {
            if (buttons.at(i)->isEnabled()) {
                buttons.at(i)->setFocus(Qt::TabFocusReason);
                return true;
            }
        }
        return false;
    }

    bool m_ring = false;
};

/** One of the Tiles. */
class TileButton : public Button
{
public:
    TileButton(QAction *action, const QString &text, const QString &iconName, QWidget *parent)
        : Button(action, text, parent)
        , m_iconName(iconName)
    {
    }

    QSize sizeHint() const override
    {
        return QSize(72, 56);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal fill = isDown() ? 0.14 : isChecked() ? 0.11 : isEnabled() && underMouse() ? 0.06 : 0;
        plate(&painter, rect(), 6, fill > 0 ? tint(this, fill) : QColor(Qt::transparent));
        if (ring()) {
            plate(&painter, rect(), 6, Qt::transparent, styleColor("BorderFocus", palette().color(QPalette::Highlight)), 2);
        }

        const bool strong = isChecked() || (isEnabled() && underMouse());
        const QIcon icon = QIcon::fromTheme(m_iconName, m_action->icon());
        painter.drawPixmap(QPoint((width() - 16) / 2, 12), tintedIcon(icon, QSize(16, 16), devicePixelRatioF(), tint(this, strong ? 1 : 0.8)));

        QFont caption = font();
        caption.setPixelSize(11);
        painter.setFont(caption);
        painter.setPen(tint(this, strong ? 1 : 0.7));
        const QRect line(2, 34, width() - 4, 16);
        painter.drawText(line, Qt::AlignCenter, QFontMetrics(caption).elidedText(text(), Qt::ElideRight, line.width()));
    }

private:
    QString m_iconName;
};

struct Tile {
    QAction *action;
    QString text;
    QString iconName = {}; // instead of the icon of the action
};

/** A row of commands or modes. Each has an icon and a short name below it. */
class Tiles : public QWidgetAction
{
public:
    Tiles(const QList<Tile> &tiles, bool closesMenu, QObject *parent)
        : QWidgetAction(parent)
        , m_tiles(tiles)
        , m_closesMenu(closesMenu)
    {
    }

protected:
    QWidget *createWidget(QWidget *parent) override
    {
        auto *holder = new Holder(this, parent);
        auto *layout = new QHBoxLayout(holder);
        layout->setContentsMargins(0, 0, 0, 2);
        layout->setSpacing(2);
        for (const Tile &tile : std::as_const(m_tiles)) {
            if (tile.action && tile.action->isVisible()) {
                auto *button = new TileButton(tile.action, tile.text, tile.iconName, holder);
                button->closesMenu = m_closesMenu;
                layout->addWidget(button, 1);
                if (!holder->focusProxy() || (!m_closesMenu && tile.action->isChecked())) {
                    holder->setFocusProxy(button);
                }
            }
        }
        return holder;
    }

private:
    QList<Tile> m_tiles;
    bool m_closesMenu;
};

/** The row of a Switch. */
class SwitchButton : public Button
{
public:
    using Button::Button;

    QSize sizeHint() const override
    {
        return QSize(TextLeft * 3 + 36 + fontMetrics().horizontalAdvance(text()), RowHeight);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool hover = isEnabled() && underMouse();
        if (hover || ring()) {
            plate(&painter, rect(), 6, tint(this, isDown() ? 0.14 : 0.09));
        }
        const auto flip = [this](const QRect &rect) {
            return QStyle::visualRect(layoutDirection(), this->rect(), rect);
        };
        painter.setPen(tint(this, 1));
        painter.drawText(flip(rect().adjusted(TextLeft, 0, -60, 0)),
                         Qt::AlignVCenter | Qt::AlignAbsolute | (isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft),
                         text());

        paintSwitch(&painter, this, flip(QRect(width() - TextLeft - 32, (height() - 18) / 2, 32, 18)), isChecked(), hover);
    }
};

/** An option with a switch. The menu stays open when it is clicked. */
class Switch : public QWidgetAction
{
public:
    Switch(QAction *action, const QString &text, QObject *parent)
        : QWidgetAction(parent)
        , m_action(action)
        , m_text(text)
    {
    }

protected:
    QWidget *createWidget(QWidget *parent) override
    {
        auto *holder = new Holder(this, parent);
        auto *layout = new QHBoxLayout(holder);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *button = new SwitchButton(m_action, m_text, holder);
        layout->addWidget(button);
        holder->setFocusProxy(button);
        return holder;
    }

private:
    QAction *m_action;
    QString m_text;
};

/** A name and a slider. A double click brings back the default value. */
class Slider : public QWidgetAction
{
public:
    Slider(const QString &text, int maximum, QObject *parent)
        : QWidgetAction(parent)
        , m_text(text)
        , m_maximum(maximum)
    {
    }

    std::function<void(int)> changed;
    std::function<void()> reset;

    void setValue(int value)
    {
        m_value = value;
        const auto widgets = createdWidgets();
        for (QWidget *widget : widgets) {
            if (auto *slider = widget->findChild<QSlider *>(); slider && !slider->isSliderDown()) {
                const QSignalBlocker blocker(slider);
                slider->setValue(value);
            }
        }
    }

protected:
    QWidget *createWidget(QWidget *parent) override
    {
        auto *holder = new Holder(this, parent);
        holder->setFixedHeight(RowHeight + 4);
        auto *layout = new QHBoxLayout(holder);
        layout->setContentsMargins(TextLeft, 0, TextLeft - 2, 0);
        layout->setSpacing(24);
        layout->addWidget(new QLabel(m_text, holder));
        auto *slider = new QSlider(Qt::Horizontal, holder);
        slider->setRange(0, m_maximum);
        slider->setPageStep(2);
        slider->setValue(m_value);
        slider->setAccessibleName(m_text);
        slider->setToolTip(i18nc("@info:tooltip", "Double-click for the default size"));
        slider->installEventFilter(this);
        layout->addWidget(slider, 1);
        holder->setFocusProxy(slider);
        connect(slider, &QSlider::valueChanged, this, [this](int value) {
            m_value = value;
            if (changed) {
                changed(value);
            }
        });
        return holder;
    }

    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::MouseButtonDblClick) {
            if (reset) {
                reset();
            }
            return true;
        }
        if (event->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
            // Move the handle to the pointer first, so that QSlider begins to drag it
            auto *slider = static_cast<QSlider *>(object);
            const int handle = slider->style()->pixelMetric(QStyle::PM_SliderLength, nullptr, slider);
            const int x = qRound(static_cast<QMouseEvent *>(event)->position().x()) - handle / 2;
            slider->setValue(QStyle::sliderValueFromPosition(0, m_maximum, x, slider->width() - handle, slider->isRightToLeft()));
        }
        if (event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Up || key == Qt::Key_Down) { // the menu goes to another row with them
                QCoreApplication::sendEvent(static_cast<QWidget *>(object)->window(), event);
                return true;
            }
        }
        return QWidgetAction::eventFilter(object, event);
    }

private:
    QString m_text;
    int m_maximum;
    int m_value = 0;
};

/** Creates an action that does the same as \a original but has a shorter name. */
inline QAction *alias(QAction *original, const QString &text, QObject *parent)
{
    auto *action = new QAction(original->icon(), text, parent);
    action->setShortcutContext(Qt::WidgetShortcut); // the shortcut is only shown here, it triggers the original
    const auto sync = [action, original] {
        action->setEnabled(original->isEnabled());
        action->setShortcut(original->shortcut());
    };
    sync();
    QObject::connect(original, &QAction::changed, action, sync);
    QObject::connect(action, &QAction::triggered, original, &QAction::trigger);
    return action;
}

/** The text without the mark of the accelerator, or nothing if \a action is null. */
inline QString plainText(const QAction *action)
{
    return action ? KLocalizedString::removeAcceleratorMarker(action->text()) : QString();
}

/**
 * Fills \a menu with the fields of files from \a source, which was created by createFileItemRolesActionGroup().
 *
 * The four most common fields come first, and the others are under "More". Fields that need the file index are left out while
 * it is off.
 */
inline void addFields(QMenu *menu, const QMenu *source)
{
    const QList<QByteArray> common{"text", "modificationtime", "size", "type"};
    QList<QAction *> first(common.size(), nullptr); // in the order of common
    QList<QAction *> rest; // the other fields that are not in a submenu
    QList<QAction *> other; // the fields of the submenu "Other", which has the path
    QList<QAction *> groups; // the other submenus, for example for images
    const auto actions = source->actions();
    for (QAction *action : actions) {
        const QByteArray role = action->data().toByteArray();
        if (const QMenu *group = action->menu()) {
            const auto fields = group->actions();
            if (std::any_of(fields.cbegin(), fields.cend(), [](const QAction *field) {
                    return field->data().toByteArray() == "path";
                })) {
                other = fields;
            } else if (std::any_of(fields.cbegin(), fields.cend(), [](const QAction *field) {
                           return field->isEnabled();
                       })) {
                groups << action;
            }
        } else if (const auto index = common.indexOf(role); index >= 0) {
            first[index] = action;
        } else if (action->isCheckable() && action->isEnabled() && !role.isEmpty() && role != "same_as_sort") {
            rest << action;
        }
    }
    first.removeAll(nullptr);
    menu->addActions(first);
    auto *more = menu->addMenu(i18nc("@action:inmenu more fields to sort by, group by or show", "More"));
    more->addActions(rest);
    more->addSeparator();
    for (QAction *action : std::as_const(other)) {
        if (action->isEnabled()) {
            more->addAction(action);
        }
    }
    more->addSeparator();
    more->addActions(groups);
}
}
