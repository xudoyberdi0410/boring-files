/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: controls drawn by docs/02-design-system/components. The accent marks the main
// button, a set check box and the focused field; hover and press are neutral.
#include <KColorScheme>
#include <KColorUtils>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QApplication>
#include <QCursor>
#include <QDialogButtonBox>
#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStyleOption>
#include <QTextEdit>
#include <QWidget>

namespace Darkly::Vbd
{
inline QColor tint(const QPalette &palette, qreal alpha)
{
    QColor color = palette.color(QPalette::WindowText);
    color.setAlphaF(alpha);
    return color;
}

// darklyrc, [VBD]: written by theme/generate.py from the design tokens. With the theme "system" there is nothing in it,
// and the color comes from the desktop. That one may change while the program runs
inline QColor ownColor(const char *key)
{
    return KSharedConfig::openConfig(QStringLiteral("darklyrc"))->group(QStringLiteral("VBD")).readEntry(key, QColor());
}

inline QColor accentFill()
{
    static const QColor own = ownColor("AccentFill");
    return own.isValid() ? own : QApplication::palette().color(QPalette::Active, QPalette::Highlight);
}

inline QColor focusBorder()
{
    static const QColor own = ownColor("BorderFocus");
    return own.isValid() ? own : QApplication::palette().color(QPalette::Active, QPalette::Highlight);
}

inline QColor dangerFill()
{
    static const QColor own = ownColor("DangerFill");
    return own.isValid() ? own : KColorScheme(QPalette::Active, KColorScheme::Window).foreground(KColorScheme::NegativeText).color();
}

// text and marks on a filled control: white, or almost black when the desktop has a light accent
inline QColor inkOn(const QColor &fill)
{
    return KColorUtils::contrastRatio(fill, Qt::white) >= 3 ? QColor(Qt::white) : QColor(0x1a, 0x1a, 0x1a);
}

// Corners. CornerRadius of Darkly is radius.control; what holds controls is rounder, by the gap between them
inline qreal cardRadius()
{
    static const qreal radius = KSharedConfig::openConfig(QStringLiteral("darklyrc"))->group(QStringLiteral("VBD")).readEntry("RadiusCard", 8.0);
    return radius;
}

inline qreal popoverRadius()
{
    static const qreal radius = KSharedConfig::openConfig(QStringLiteral("darklyrc"))->group(QStringLiteral("VBD")).readEntry("RadiusPopover", 10.0);
    return radius;
}

// :focus-visible, a click does not leave a ring behind
inline bool focusVisible(QStyle::State state)
{
    return (state & QStyle::State_Enabled) && (state & QStyle::State_HasFocus) && (state & QStyle::State_KeyboardFocusChange);
}

// radius is that of the outer edge, with a border or without
inline void box(QPainter *painter, const QRectF &rect, qreal radius, const QColor &fill, const QColor &border, qreal width = 1)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(border.isValid() ? QPen(border, width) : QPen(Qt::NoPen));
    painter->setBrush(fill.isValid() ? QBrush(fill) : QBrush(Qt::NoBrush));
    const qreal inset = border.isValid() ? width / 2 : 0;
    painter->drawRoundedRect(rect.adjusted(inset, inset, -inset, -inset), qMax(radius - inset, 0.0), qMax(radius - inset, 0.0));
    painter->restore();
}

// Qt also calls "default" any button that merely has the focus; the accent is for the answer to the dialog
inline bool isPrimary(const QStyleOptionButton *option, const QWidget *widget)
{
    if (!(option->features & QStyleOptionButton::DefaultButton))
        return false;
    const auto button = qobject_cast<const QPushButton *>(widget);
    return !button || !button->autoDefault() || qobject_cast<const QDialogButtonBox *>(button->parentWidget());
}

// push buttons, framed tool buttons and closed combo boxes
inline void button(QPainter *painter, const QRect &rect, const QPalette &palette, QStyle::State state, bool primary)
{
    const bool enabled = state & QStyle::State_Enabled;
    const bool hover = enabled && (state & QStyle::State_MouseOver);
    const bool down = state & (QStyle::State_On | QStyle::State_Sunken);
    const QRectF frame = QRectF(rect).adjusted(2, 2, -2, -2);
    primary = primary && enabled;

    if (primary) {
        const QColor fill = accentFill();
        box(painter, frame, 6, down ? fill.darker(116) : hover ? fill.lighter(110) : fill, QColor());
    } else {
        box(painter, frame, 6, palette.color(QPalette::Button), QColor());
        box(painter, frame, 6, tint(palette, !enabled ? 0 : down ? 0.1 : hover ? 0.05 : 0), tint(palette, !enabled ? 0.05 : hover ? 0.16 : 0.1));
    }
    if (focusVisible(state))
        box(painter, primary ? QRectF(rect) : frame, primary ? 8 : 6, QColor(), focusBorder(), primary ? 1.5 : 2);
}

inline void field(QPainter *painter, const QRectF &rect, const QPalette &palette, bool enabled, bool hover, bool focus)
{
    box(painter, rect, 6, palette.color(QPalette::Button), focus ? focusBorder() : tint(palette, !enabled ? 0.04 : hover ? 0.16 : 0.09), focus ? 1.5 : 1);
}

inline void tick(QPainter *painter, const QPointF &center, const QColor &color, qreal progress = 1)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(Qt::NoBrush);
    painter->setOpacity(painter->opacity() * progress);
    painter->drawPolyline(QPolygonF{center + QPointF(-3.6, 0.2), center + QPointF(-1.1, 2.7), center + QPointF(3.7, -2.5)});
    painter->restore();
}

// progress: 0 is off, 1 is on
inline void checkBox(QPainter *painter, const QRect &rect, const QPalette &palette, bool hover, qreal progress, bool partial, bool menu)
{
    const QPointF center = QRectF(rect).center();
    const bool enabled = palette.currentColorGroup() != QPalette::Disabled;
    if (menu) { // a menu shows only what is on
        if (progress > 0)
            tick(painter, center, palette.color(QPalette::WindowText));
        return;
    }
    const QRectF frame(center - QPointF(8, 8), QSizeF(16, 16));
    box(painter, frame, 4, palette.color(QPalette::Base), tint(palette, !enabled ? 0.12 : hover ? 0.5 : 0.3));
    if (progress <= 0)
        return;
    QColor fill = enabled ? accentFill() : tint(palette, 0.3);
    const QColor ink = enabled ? inkOn(fill) : QColor(Qt::white);
    fill.setAlphaF(fill.alphaF() * progress);
    box(painter, frame, 4, hover ? fill.lighter(110) : fill, QColor());
    if (partial)
        box(painter, QRectF(center - QPointF(4, 1), QSizeF(8, 2)), 1, ink, QColor());
    else
        tick(painter, center, ink, progress);
}

inline void radio(QPainter *painter, const QRect &rect, const QPalette &palette, bool hover, qreal progress, bool menu)
{
    const QPointF center = QRectF(rect).center();
    const bool enabled = palette.currentColorGroup() != QPalette::Disabled;
    const auto dot = [&](qreal radius, const QColor &fill) {
        box(painter, QRectF(center - QPointF(radius, radius), QSizeF(2 * radius, 2 * radius)), radius, fill, QColor());
    };
    if (menu) {
        if (progress > 0)
            dot(3, palette.color(QPalette::WindowText));
        return;
    }
    box(painter, QRectF(center - QPointF(8, 8), QSizeF(16, 16)), 8, palette.color(QPalette::Base), tint(palette, !enabled ? 0.12 : hover ? 0.5 : 0.3));
    if (progress <= 0)
        return;
    QColor fill = enabled ? accentFill() : tint(palette, 0.3);
    const QColor ink = enabled ? inkOn(fill) : QColor(Qt::white);
    fill.setAlphaF(fill.alphaF() * progress);
    dot(8, hover ? fill.lighter(110) : fill);
    dot(3 * progress, ink);
}

// white in both themes; the outline keeps it visible on a white window
inline void sliderHandle(QPainter *painter, const QRect &rect, const QPalette &palette, QStyle::State state, bool hover)
{
    const bool enabled = state & QStyle::State_Enabled;
    const QRectF circle = QRectF(rect).adjusted(3, 3, -3, -3);
    const bool dark = palette.color(QPalette::Window).lightness() < 128;
    const QColor fill = !enabled ? palette.color(QPalette::Button) : dark ? QColor(hover ? 0xff : 0xe6, hover ? 0xff : 0xe6, hover ? 0xff : 0xe6) : QColor(Qt::white);
    box(painter, circle, circle.width() / 2, fill, dark && enabled ? QColor() : tint(palette, hover ? 0.5 : 0.35));
    if (focusVisible(state))
        box(painter, circle.adjusted(-2, -2, 2, 2), circle.width() / 2 + 2, QColor(), focusBorder(), 1.5);
}

// tabs of windows and dialogs: a plate under the current one, no strip behind them
inline void tab(QPainter *painter, const QRect &rect, const QPalette &palette, QStyle::State state)
{
    const bool selected = state & QStyle::State_Selected;
    const bool hover = (state & QStyle::State_Enabled) && (state & QStyle::State_MouseOver);
    const QRectF plate = QRectF(rect).adjusted(2, 4, -2, -4);
    if (selected || hover)
        box(painter, plate, 6, tint(palette, selected ? 0.1 : 0.05), QColor());
    if (selected && focusVisible(state))
        box(painter, plate, 6, QColor(), focusBorder(), 1.5);
}

// a folder in Dolphin's path: its name and the arrow after it are two buttons, only the one under the pointer lights up
inline void crumb(QPainter *painter, const QWidget *widget)
{
    if (painter->font().bold()) // KUrlNavigatorButton: the open folder, there is nowhere to go
        return;
    const bool rtl = widget->layoutDirection() == Qt::RightToLeft;
    const int arrow = widget->height() / 2; // KUrlNavigatorButton::arrowWidth()
    const QPoint pos = widget->mapFromGlobal(QCursor::pos());
    const int x = rtl ? widget->width() - 1 - pos.x() : pos.x();
    // the pointer is gone while the list of the arrow is open
    const bool onArrow = !widget->rect().contains(pos) || x >= widget->width() - arrow;
    QRectF plate(onArrow ? widget->width() - arrow : 0, (widget->height() - 22) / 2.0, onArrow ? arrow : widget->width() - arrow, 22);
    if (rtl)
        plate.moveLeft(widget->width() - plate.right());
    box(painter, plate, 4, tint(widget->palette(), 0.08), QColor());
}

// the typed path in Dolphin
inline bool isAddressField(const QWidget *widget)
{
    return widget && widget->inherits("KUrlComboBox") && widget->parentWidget() && widget->parentWidget()->inherits("DolphinUrlNavigator");
}

// a text of several lines that can be edited has the frame of a field, not of a list
inline bool isTextField(const QWidget *widget)
{
    const auto plain = qobject_cast<const QPlainTextEdit *>(widget);
    const auto rich = qobject_cast<const QTextEdit *>(widget);
    return (plain && !plain->isReadOnly()) || (rich && !rich->isReadOnly());
}

// KMessageWidget: a quiet tint, a stripe of the tone at the edge and a thin border.
// "_vbd_gap" is the part of its margins that stays empty, the gap to what is around.
class MessageBar : public QObject
{
public:
    static void install(QWidget *widget)
    {
        if (widget->property("_vbd_message").toBool())
            return;
        widget->setProperty("_vbd_message", true);
        widget->installEventFilter(new MessageBar(widget));
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() != QEvent::Paint)
            return false;
        const auto widget = static_cast<QWidget *>(object);
        const KColorScheme scheme(QPalette::Active, KColorScheme::Window);
        // KMessageWidget::MessageType: Positive, Information, Warning, Error
        constexpr KColorScheme::ForegroundRole roles[] = {KColorScheme::PositiveText, KColorScheme::ActiveText, KColorScheme::NeutralText, KColorScheme::NegativeText};
        const QColor tone = scheme.foreground(roles[qBound(0, widget->property("messageType").toInt(), 3)]).color();
        const auto shade = [&tone](qreal alpha) {
            QColor color = tone;
            color.setAlphaF(alpha);
            return color;
        };
        const QRectF bar = QRectF(widget->rect().marginsRemoved(widget->property("_vbd_gap").value<QMargins>()));
        const bool dark = scheme.background().color().lightness() < 128;
        QPainter painter(widget);
        box(&painter, bar, cardRadius(), shade(dark ? 0.16 : 0.1), shade(0.35));
        QPainterPath shape;
        shape.addRoundedRect(bar, cardRadius(), cardRadius());
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setClipPath(shape);
        painter.fillRect(QRectF(widget->isRightToLeft() ? bar.right() - 3 : bar.left(), bar.top(), 3, bar.height()), tone);
        return true;
    }

private:
    using QObject::QObject;
};

// Dolphin's path bar keeps its field while the path is typed: the navigator paints it, the combo box inside stays bare
class PathField : public QObject
{
public:
    static void install(QWidget *navigator)
    {
        if (navigator->property("_vbd_path").toBool())
            return;
        navigator->setProperty("_vbd_path", true);
        navigator->installEventFilter(new PathField(navigator));
    }

    static QRectF fieldRect(const QRect &rect)
    {
        const qreal height = qMin(rect.height(), 30);
        return QRectF(rect.x(), rect.y() + (rect.height() - height) / 2, rect.width(), height);
    }

    static bool editing(const QWidget *navigator)
    {
        const auto children = navigator->findChildren<QWidget *>(Qt::FindDirectChildrenOnly);
        for (const QWidget *child : children) {
            if (child->inherits("KUrlComboBox") && child->isVisible())
                return true;
        }
        return false;
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        auto navigator = static_cast<QWidget *>(object);
        if (event->type() == QEvent::Paint && editing(navigator)) {
            QPainter painter(navigator);
            field(&painter, fieldRect(navigator->rect()), navigator->palette(), true, false, true);
            return true;
        }
        return false;
    }

private:
    using QObject::QObject;
};
}
