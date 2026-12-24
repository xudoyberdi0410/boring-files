/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: parts that our windows are made of. They come from the settings window: a list of pages on the left, and rows with a
// name on the left and one control on the right.
#include "vbdmenus.h"

#include <KAcceleratorManager>
#include <KColorScheme>

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QButtonGroup>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

#include <functional>

namespace VbdSettings
{
constexpr int ControlWidth = 220, SidebarWidth = 200, ContentWidth = 640;

inline QFont pixelFont(const QWidget *widget, int size, QFont::Weight weight = QFont::Normal)
{
    QFont font = widget->font();
    font.setPixelSize(size);
    font.setWeight(weight);
    return font;
}

/** A label in the color of secondary text. It follows the color scheme. */
class Caption : public QLabel
{
public:
    Caption(const QString &text, int size, QWidget *parent)
        : QLabel(text, parent)
    {
        setFont(pixelFont(this, size));
        setWordWrap(true);
        recolor();
    }

protected:
    void changeEvent(QEvent *event) override
    {
        if (event->type() == QEvent::ApplicationPaletteChange) {
            recolor();
        }
        QLabel::changeEvent(event);
    }

private:
    void recolor()
    {
        const KColorScheme scheme(QPalette::Active, KColorScheme::Window);
        QPalette colors = palette();
        colors.setColor(QPalette::Active, QPalette::WindowText, scheme.foreground(KColorScheme::InactiveText).color());
        colors.setColor(QPalette::Inactive, QPalette::WindowText, scheme.foreground(KColorScheme::InactiveText).color());
        setPalette(colors);
    }
};

/** A button that paints itself and shows the focus ring only for the keyboard. */
class PlainButton : public QAbstractButton
{
public:
    explicit PlainButton(QWidget *parent)
        : QAbstractButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        KAcceleratorManager::setNoAccel(this); // the text is painted as it is, an added "&" would be seen
    }

protected:
    void focusInEvent(QFocusEvent *event) override
    {
        m_ring = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason || event->reason() == Qt::OtherFocusReason;
        QAbstractButton::focusInEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        m_ring = true;
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            click();
            return;
        }
        QAbstractButton::keyPressEvent(event);
    }

    void paintRing(QPainter *painter, const QRectF &rect, qreal radius) const
    {
        if (m_ring && hasFocus()) {
            VbdMenu::plate(painter, rect, radius, Qt::transparent, VbdMenu::styleColor("BorderFocus", palette().color(QPalette::Highlight)), 2);
        }
    }

    void paintIcon(QPainter *painter, const QIcon &icon, const QPointF &position, const QColor &color) const
    {
        painter->drawPixmap(position, VbdMenu::tintedIcon(icon, QSize(16, 16), devicePixelRatioF(), color));
    }

private:
    bool m_ring = false;
};

/** A switch, on or off. */
class Toggle : public PlainButton
{
public:
    explicit Toggle(QWidget *parent)
        : PlainButton(parent)
    {
        setCheckable(true);
        setFixedSize(38, 24); // room for the focus ring
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        VbdMenu::paintSwitch(&painter, this, QRectF(3, 3, 32, 18), isChecked(), isEnabled() && parentWidget()->underMouse());
        paintRing(&painter, rect(), 8);
    }
};

/** Two to four short options side by side. */
class Segments : public QWidget
{
    class Segment : public PlainButton
    {
    public:
        using PlainButton::PlainButton;

        QSize sizeHint() const override
        {
            return QSize(fontMetrics().horizontalAdvance(text()) + 24, 24);
        }

    protected:
        void paintEvent(QPaintEvent *) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const bool hover = isEnabled() && underMouse();
            if (isChecked() || hover) {
                VbdMenu::plate(&painter, rect(), 4, VbdMenu::tint(this, isChecked() ? 0.14 : 0.06));
            }
            painter.setPen(VbdMenu::tint(this, isChecked() || hover ? 1 : 0.7));
            painter.drawText(rect(), Qt::AlignCenter, text());
            paintRing(&painter, rect(), 4);
        }
    };

public:
    Segments(const QStringList &names, QWidget *parent)
        : QWidget(parent)
        , m_group(new QButtonGroup(this))
    {
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(2, 2, 2, 2);
        layout->setSpacing(2);
        for (const QString &name : names) {
            auto *button = new Segment(this);
            button->setText(name);
            button->setCheckable(true);
            m_group->addButton(button, m_group->buttons().size());
            layout->addWidget(button, 1);
        }
        setFixedHeight(28);
    }

    QButtonGroup *group() const
    {
        return m_group;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, 0.05));
    }

private:
    QButtonGroup *m_group;
};

/** One setting: its name with a hint below on the left, its control on the right. A click anywhere in a row turns its Toggle. */
class Row : public QWidget
{
public:
    Row(const QString &title, const QString &hint, QWidget *control, const QIcon &icon = {})
        : title(title)
        , hint(hint)
        , m_control(control)
    {
        setAttribute(Qt::WA_Hover);
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(12, 6, 12, 6);
        layout->setSpacing(24);
        if (!icon.isNull()) {
            auto *picture = new QLabel(this);
            picture->setPixmap(icon.pixmap(QSize(16, 16), devicePixelRatioF()));
            layout->addWidget(picture);
            layout->setSpacing(12);
        }
        auto *texts = new QVBoxLayout;
        texts->setSpacing(1);
        auto *name = new QLabel(title, this);
        name->setWordWrap(true);
        texts->addWidget(name);
        if (!hint.isEmpty()) {
            texts->addWidget(new Caption(hint, 12, this));
        }
        layout->addLayout(texts, 1);
        if (control) {
            if (!dynamic_cast<Toggle *>(control)) {
                control->setMinimumWidth(ControlWidth);
                auto *box = qobject_cast<QComboBox *>(control);
                if (box) { // all the boxes have one width, but the open list is as wide as its longest text
                    box->view()->setMinimumWidth(box->sizeHint().width());
                }
                control->setMaximumWidth(box ? ControlWidth : qMax(ControlWidth, control->sizeHint().width()));
            }
            name->setBuddy(control);
            if (control->accessibleName().isEmpty()) {
                control->setAccessibleName(title);
            }
            layout->addWidget(control, 0, Qt::AlignVCenter);
        }
        setMinimumHeight(40);
        // A long hint wraps, so the height depends on the width
        QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Minimum);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }

    /** Hides the row, also from the search. For a setting that has no effect because of another one. */
    void setOff(bool value)
    {
        off = value;
        setVisible(!value);
    }

    /** Highlights the row for a moment, after the search has led to it. */
    void flash()
    {
        m_flash = true;
        update();
        QTimer::singleShot(1600, this, [this] {
            m_flash = false;
            update();
        });
    }

    QString title, hint, keywords, section;
    int page = -1;
    std::function<void()> reveal; // makes the part of the page with the row visible, empty when it always is
    bool off = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        const bool toggle = dynamic_cast<Toggle *>(m_control) && m_control->isEnabled();
        if (!m_flash && !(toggle && underMouse())) {
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, m_flash ? 0.12 : 0.04));
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        event->setAccepted(dynamic_cast<Toggle *>(m_control));
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        auto *toggle = dynamic_cast<Toggle *>(m_control);
        if (toggle && event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
            toggle->click();
        }
    }

private:
    QWidget *m_control;
    bool m_flash = false;
};

/** The name of a page in the list on the left. */
class NavButton : public PlainButton
{
public:
    NavButton(const QString &text, const QString &iconName, QWidget *parent)
        : PlainButton(parent)
        , m_icon(QIcon::fromTheme(iconName))
    {
        setText(text);
        setCheckable(true);
        setFixedHeight(32);
    }

    QSize sizeHint() const override
    {
        return QSize(48 + fontMetrics().horizontalAdvance(text()), 32);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (isChecked() || underMouse()) {
            VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, isChecked() ? 0.09 : 0.05));
        }
        const QColor accent = VbdMenu::styleColor("BorderFocus", palette().color(QPalette::Link));
        const auto flip = [this](const QRect &rect) {
            return QStyle::visualRect(layoutDirection(), this->rect(), rect);
        };
        paintIcon(&painter, m_icon, flip(QRect(12, 8, 16, 16)).topLeft(), isChecked() ? accent : VbdMenu::tint(this, 0.8));
        painter.setPen(VbdMenu::tint(this, isChecked() ? 1 : 0.85));
        painter.drawText(flip(rect().adjusted(38, 0, -8, 0)),
                         Qt::AlignVCenter | Qt::AlignAbsolute | (isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft),
                         text());
        paintRing(&painter, rect(), 6);
    }

private:
    QIcon m_icon;
};

/** A button as wide as the page: "More options" or a search result. \a place is where the result is, shown on the right. */
class LineButton : public PlainButton
{
public:
    LineButton(const QString &text, const QString &place, QWidget *parent)
        : PlainButton(parent)
        , m_place(place)
    {
        setText(text);
        setFixedHeight(36);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    bool centered = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal fill = (centered ? 0.05 : 0) + (isDown() ? 0.09 : underMouse() ? 0.05 : 0);
        if (fill > 0) {
            VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, fill));
        }
        const QRect line = rect().adjusted(12, 0, -12, 0);
        painter.setPen(VbdMenu::tint(this, 1));
        if (centered) {
            const int width = fontMetrics().horizontalAdvance(text());
            painter.drawText(line, Qt::AlignCenter, text());
            paintIcon(&painter,
                      QIcon::fromTheme(isChecked() ? QStringLiteral("go-up-symbolic") : QStringLiteral("go-down-symbolic")),
                      QPointF((this->width() + width) / 2 + 8, 10),
                      VbdMenu::tint(this, 0.7));
        } else {
            const int place = fontMetrics().horizontalAdvance(m_place) + 16;
            painter.drawText(line, Qt::AlignVCenter | Qt::AlignLeading, fontMetrics().elidedText(text(), Qt::ElideRight, line.width() - place));
            painter.setPen(VbdMenu::tint(this, 0.6));
            painter.drawText(line, Qt::AlignVCenter | Qt::AlignTrailing, m_place);
        }
        paintRing(&painter, rect(), 6);
    }

private:
    QString m_place;
};

/** A button that shows or hides more of the page. Its text is \a more or \a fewer, and toggled() tells what to do. */
inline LineButton *createMoreButton(const QString &more, const QString &fewer, QWidget *parent)
{
    auto *button = new LineButton(more, {}, parent);
    button->centered = true;
    button->setCheckable(true);
    QObject::connect(button, &QAbstractButton::toggled, button, [button, more, fewer](bool on) {
        button->setText(on ? fewer : more);
    });
    return button;
}

/** The cross for a window that has a header instead of a title bar, see hasOwnHeader(). */
class CloseButton : public PlainButton
{
public:
    explicit CloseButton(QWidget *parent)
        : PlainButton(parent)
    {
        setFixedSize(36, 24);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QColor ink = VbdMenu::tint(this, 1);
        if (underMouse()) {
            QColor red = VbdMenu::dangerFill();
            ink = VbdMenu::inkOn(red);
            red.setAlphaF(isDown() ? 0.8 : 1);
            VbdMenu::plate(&painter, rect(), 6, red);
        } else if (!isActiveWindow()) {
            painter.setOpacity(0.6);
        }
        // The cross of the main window comes from the icon theme of the desktop, see kstyle/vbdheader.h
        if (const auto icon = qApp->property("_vbd_close_icon").value<QIcon>(); !icon.isNull()) {
            painter.drawPixmap(QPoint(10, 4), VbdMenu::tintedIcon(icon, QSize(16, 16), devicePixelRatio(), ink));
            return;
        }
        painter.setPen(QPen(ink, 1.2, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(13.5, 7.5), QPointF(22.5, 16.5));
        painter.drawLine(QPointF(22.5, 7.5), QPointF(13.5, 16.5));
    }
};

/** The strip at the top of a window. The window can be moved by it. */
class Header : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && window()->windowHandle()) {
            window()->windowHandle()->startSystemMove();
        }
    }
};

/** A plate with round corners, for example below the list of pages. */
class Card : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        VbdMenu::plate(&painter, rect(), 8, palette().color(QPalette::Base));
    }
};

/** A small button for "Undo", "Reset" and the like, below a list. */
class FootButton : public PlainButton
{
public:
    FootButton(const QString &text, QWidget *parent)
        : PlainButton(parent)
    {
        setText(text);
        setFixedHeight(28);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(text()) + 24, 28);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool hover = isEnabled() && underMouse();
        VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, isDown() ? 0.14 : hover ? 0.1 : 0.05));
        painter.setPen(VbdMenu::tint(this, isEnabled() ? 1 : 0.6));
        painter.drawText(rect(), Qt::AlignCenter, text());
        paintRing(&painter, rect(), 6);
    }
};

/** A FootButton that is only as wide as its text. */
inline FootButton *createCompactButton(const QString &text, QWidget *parent)
{
    auto *button = new FootButton(text, parent);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return button;
}

/** Whether our windows have a header of their own and no title bar of KWin, see kstyle/vbdheader.h. */
inline bool hasOwnHeader()
{
    return KSharedConfig::openConfig(QStringLiteral("darklyrc"))
        ->group(QStringLiteral("VBD"))
        .readEntry("HeaderApps", QStringList())
        .contains(QCoreApplication::applicationName());
}

/** The title for a window with a header of its own. A rule of KWin hides the title bar when there is a mark at the end. */
inline QString markedTitle(const QString &title)
{
    return hasOwnHeader() ? title + QChar(0x2800) : title;
}

/** Adds the cross at the end of \a header if the window needs one. A click calls \a slot of \a window. */
template<typename Window, typename Slot>
void addCloseButton(QHBoxLayout *header, Window *window, Slot slot, Qt::Alignment alignment = {})
{
    if (!hasOwnHeader()) {
        return;
    }
    auto *close = new CloseButton(header->parentWidget());
    close->setAccessibleName(i18nc("@action:button", "Close"));
    QObject::connect(close, &QAbstractButton::clicked, window, slot);
    header->addWidget(close, 0, alignment);
}

/** A layout without margins and without gaps between the items. */
template<typename Layout>
Layout *bareLayout(QWidget *parent = nullptr)
{
    auto *layout = new Layout(parent);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    return layout;
}

inline QLineEdit *createSearchField(const QString &placeholder, QWidget *parent)
{
    auto *field = new QLineEdit(parent);
    field->setPlaceholderText(placeholder);
    field->setAccessibleName(placeholder);
    field->setClearButtonEnabled(true);
    field->addAction(QIcon::fromTheme(QStringLiteral("search")), QLineEdit::LeadingPosition);
    return field;
}

/** An area without a frame and a background. Its contents get as wide as the area. */
inline QScrollArea *createScrollArea(QWidget *parent)
{
    auto *area = new QScrollArea(parent);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->viewport()->setAutoFillBackground(false);
    return area;
}

/** Lets the scroll bar of \a area take its place from the right margin of \a layout. The contents do not move then when it appears. */
inline void shareMarginWithScrollBar(QScrollArea *area, QLayout *layout)
{
    const QMargins margins = layout->contentsMargins();
    QObject::connect(area->verticalScrollBar(), &QScrollBar::rangeChanged, layout, [area, layout, margins](int, int maximum) {
        const int taken = maximum > 0 ? area->verticalScrollBar()->sizeHint().width() : 0;
        layout->setContentsMargins(margins.left(), margins.top(), qMax(0, margins.right() - taken), margins.bottom());
    });
}

/** Adds \a column to \a layout. In a window wider than the maximum width of the column it stays in the middle. */
inline void addCentered(QVBoxLayout *layout, QWidget *column)
{
    auto *line = new QHBoxLayout;
    line->addStretch(1);
    line->addWidget(column, 1000);
    line->addStretch(1);
    layout->addLayout(line, 1);
}

/** Deletes everything in \a layout. */
inline void clearLayout(QLayout *layout)
{
    while (QLayoutItem *item = layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}
}
