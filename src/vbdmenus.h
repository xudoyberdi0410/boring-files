/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: parts of the two menus of the toolbar, "view" and "...": a row of tiles, a slider and switches.
// They are widget actions, because KHamburgerMenu moves the actions into a menu of its own.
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

inline QColor tint(const QWidget *widget, qreal alpha)
{
    QColor color = widget->palette().color(widget->isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Text);
    color.setAlphaF(color.alphaF() * alpha);
    return color;
}

inline QColor styleColor(const char *key, const QColor &fallback)
{
    return KSharedConfig::openConfig(QStringLiteral("darklyrc"))->group(QStringLiteral("VBD")).readEntry(key, fallback);
}

/** radius is that of the outer edge, with a border or without */
inline void plate(QPainter *painter, const QRectF &rect, qreal radius, const QColor &fill, const QColor &border = Qt::transparent, qreal width = 1)
{
    const qreal inset = width / 2;
    painter->setBrush(fill);
    painter->setPen(border.alpha() ? QPen(border, width) : QPen(Qt::NoPen));
    painter->drawRoundedRect(border.alpha() ? rect.adjusted(inset, inset, -inset, -inset) : rect,
                             radius - (border.alpha() ? inset : 0),
                             radius - (border.alpha() ? inset : 0));
}

/** docs/02-design-system/components/03-selection-controls.md, Toggle */
inline void paintSwitch(QPainter *painter, const QWidget *widget, const QRectF &track, bool on, bool hover)
{
    plate(painter,
          track,
          6,
          on ? styleColor("AccentFill", widget->palette().color(QPalette::Highlight)) : tint(widget, 0.05),
          on ? QColor(Qt::transparent) : tint(widget, hover ? 0.35 : 0.22));
    const bool right = on != widget->isRightToLeft();
    const QRectF thumb(right ? track.right() - 15 : track.left() + 3, track.top() + 3, 12, 12);
    plate(painter, thumb, 4, on ? QColor(Qt::white) : tint(widget, hover ? 0.9 : 0.6));
}

/** The widget of an action inside a menu. The pointer over it takes the highlight away from the ordinary rows. */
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

/** A button that follows an action. */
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
            // after the menu is gone: KHamburgerMenu may delete it together with this button
            QMetaObject::invokeMethod(action, &QAction::trigger, Qt::QueuedConnection);
        } else {
            action->trigger();
            sync(); // the click has toggled the button, the action knows better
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
        QPixmap pixmap = icon.pixmap(QSize(16, 16), devicePixelRatioF());
        QPainter ink(&pixmap);
        ink.setCompositionMode(QPainter::CompositionMode_SourceIn);
        ink.fillRect(pixmap.rect(), tint(this, strong ? 1 : 0.8));
        ink.end();
        painter.drawPixmap(QPoint((width() - 16) / 2, 12), pixmap);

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

/** Commands or modes side by side, an icon above a short name. */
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
        layout->setContentsMargins(0, 0, 0, 2); // as far from the edge of the menu as the rows: its corner is concentric with theirs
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

/** An option that is switched without closing the menu. */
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

/** A name and a slider. A double click asks for the default value. */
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
            // the handle jumps under the pointer, then QSlider takes hold of it
            auto *slider = static_cast<QSlider *>(object);
            const int handle = slider->style()->pixelMetric(QStyle::PM_SliderLength, nullptr, slider);
            const int x = qRound(static_cast<QMouseEvent *>(event)->position().x()) - handle / 2;
            slider->setValue(QStyle::sliderValueFromPosition(0, m_maximum, x, slider->width() - handle, slider->isRightToLeft()));
        }
        if (event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Up || key == Qt::Key_Down) { // to the next row instead of the next size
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

/** The same command under a shorter name. */
inline QAction *alias(QAction *original, const QString &text, QObject *parent)
{
    auto *action = new QAction(original->icon(), text, parent);
    action->setShortcutContext(Qt::WidgetShortcut); // only shown, the original reacts to it
    const auto sync = [action, original] {
        action->setEnabled(original->isEnabled());
        action->setShortcut(original->shortcut());
    };
    sync();
    QObject::connect(original, &QAction::changed, action, sync);
    QObject::connect(action, &QAction::triggered, original, &QAction::trigger);
    return action;
}

inline QString plainText(const QAction *action)
{
    return action ? KLocalizedString::removeAcceleratorMarker(action->text()) : QString();
}

/**
 * Fills \a menu with the fields of \a source, a menu made by createFileItemRolesActionGroup():
 * the four everybody needs, the others in "More". Fields that need the file index are left out while it is off.
 */
inline void addFields(QMenu *menu, const QMenu *source)
{
    const QList<QByteArray> common{"text", "modificationtime", "size", "type"};
    QList<QAction *> first(common.size(), nullptr), rest, groups, other;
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
