/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: one-row window header. The style puts window buttons into the main
// toolbar and marks the window title, the decoration then hides its title bar.
// Dialogs carry no mark and keep the usual title bar.
// Which buttons there are, their sides and icons come from the desktop, see vbdsystembuttons.h.
#include "vbdcontrols.h"
#include "vbdsystembuttons.h"

#include <KColorScheme>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QApplication>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QStandardPaths>
#include <QToolBar>
#include <QToolTip>
#include <QWidget>

namespace Darkly
{
constexpr QChar VbdHeaderMark(0x2800); // blank glyph: KWin strips control and space characters

/** The buttons at one end of the toolbar. */
class VbdWindowButtons : public QWidget
{
public:
    static constexpr int ButtonW = 36, ButtonH = 24, Gap = 2;
    static constexpr int Inner = 14, Outer = 4; // space towards the toolbar, with a line in it, and towards the edge of the window

    enum Side {
        Left,
        Right
    };

    VbdWindowButtons(QToolBar *bar, Side side, const QList<VbdSystem::Button> &buttons)
        : QWidget(bar)
        , m_side(side)
        , m_buttons(buttons)
    {
        setMouseTracking(true);
        setFocusPolicy(Qt::NoFocus);
        bar->window()->installEventFilter(this);
        show();
    }

    static int widthFor(int count)
    {
        return count ? Inner + count * ButtonW + (count - 1) * Gap + Outer : 0;
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::WindowStateChange) {
            setHover(-1); // the button has moved away from the pointer, no leave event comes
            update();
        } else if (event->type() == QEvent::ActivationChange) {
            update();
        }
        return false;
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor text = palette().color(isActiveWindow() ? QPalette::Active : QPalette::Inactive, QPalette::WindowText);
        QColor line = text;
        line.setAlphaF(0.14);
        p.fillRect(QRectF(m_side == Right ? 5 : width() - 6, (height() - 18) / 2.0, 1, 18), line);
        if (!isActiveWindow())
            text.setAlphaF(0.6);
        for (int i = 0; i < m_buttons.size(); ++i) {
            const QRectF r = rectOf(i);
            const bool close = m_buttons.at(i) == VbdSystem::Close;
            const bool hot = m_hover == i, down = m_pressed == i && hot;
            QColor ink = text;
            if (hot) {
                QColor plate = close ? Vbd::dangerFill() : palette().color(QPalette::WindowText);
                if (close)
                    ink = Vbd::inkOn(plate);
                plate.setAlphaF(close ? (down ? 0.8 : 1.0) : (down ? 0.22 : 0.14));
                p.setPen(Qt::NoPen);
                p.setBrush(plate);
                p.drawRoundedRect(r, 6, 6);
            }
            paintSymbol(&p, r, m_buttons.at(i), ink);
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        setHover(at(event->position()));
    }
    void leaveEvent(QEvent *) override
    {
        setHover(-1);
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
        if (event->button() == Qt::LeftButton)
            m_pressed = at(event->position());
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        mousePressEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        event->accept();
        const int hit = event->button() == Qt::LeftButton && at(event->position()) == m_pressed ? m_pressed : -1;
        m_pressed = -1;
        update();
        if (hit < 0)
            return;
        switch (m_buttons.at(hit)) {
        case VbdSystem::Minimize:
            window()->showMinimized();
            break;
        case VbdSystem::Maximize:
            window()->isMaximized() ? window()->showNormal() : window()->showMaximized();
            break;
        case VbdSystem::Close:
            window()->close();
            break;
        }
    }

private:
    void paintSymbol(QPainter *p, const QRectF &r, VbdSystem::Button button, const QColor &ink) const
    {
        const bool restore = button == VbdSystem::Maximize && window()->isMaximized();
        if (const auto &icons = VbdSystem::icons()) {
            const QIcon &icon = button == VbdSystem::Minimize ? icons->minimize
                : button == VbdSystem::Close                  ? icons->close
                : restore                                     ? icons->restore
                                                              : icons->maximize;
            // painted opaque and made transparent afterwards, or a translucent color would count twice
            QColor opaque = ink;
            opaque.setAlpha(255);
            QPixmap pixmap = icon.pixmap(QSize(16, 16), devicePixelRatio());
            QPainter tint(&pixmap);
            tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tint.fillRect(pixmap.rect(), opaque);
            tint.end();
            p->setOpacity(ink.alphaF());
            p->drawPixmap(QPointF(r.center() - QPointF(8, 8)), pixmap);
            p->setOpacity(1);
            return;
        }
        p->save();
        p->translate(r.topLeft());
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(ink, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (button == VbdSystem::Minimize) {
            p->drawLine(QPointF(13.5, 12.5), QPointF(22.5, 12.5));
        } else if (button == VbdSystem::Close) {
            p->drawLine(QPointF(13.5, 7.5), QPointF(22.5, 16.5));
            p->drawLine(QPointF(22.5, 7.5), QPointF(13.5, 16.5));
        } else if (restore) {
            p->drawRoundedRect(QRectF(13.5, 9.5, 7, 7), 1.5, 1.5);
            QPainterPath back(QPointF(16, 7.5));
            back.lineTo(20.5, 7.5);
            back.quadTo(22.5, 7.5, 22.5, 9.5);
            back.lineTo(22.5, 14);
            p->drawPath(back);
        } else {
            p->drawRoundedRect(QRectF(13.5, 7.5, 9, 9), 2, 2);
        }
        p->restore();
    }

    QRectF rectOf(int i) const
    {
        return QRectF((m_side == Right ? Inner : Outer) + i * (ButtonW + Gap), (height() - ButtonH) / 2, ButtonW, ButtonH);
    }
    int at(const QPointF &pos) const
    {
        for (int i = 0; i < m_buttons.size(); ++i) {
            // the hit area is the full row height, so the top edge works too
            if (QRectF(rectOf(i).x(), 0, ButtonW + Gap, height()).contains(pos))
                return i;
        }
        return -1;
    }
    void setHover(int i)
    {
        if (m_hover != i) {
            m_hover = i;
            update();
        }
    }

    const Side m_side;
    const QList<VbdSystem::Button> m_buttons;
    int m_hover = -1;
    int m_pressed = -1;
};

/** Makes a toolbar the header of its window: window buttons at the ends, the mark in the title, double click maximizes. */
class VbdHeader : public QObject
{
public:
    static constexpr int BarH = 46;

    // Plasma always gives the window a title bar. Without an exception for our mark the buttons would be there twice.
    // Other compositors that matter here (Hyprland) draw no title bar at all.
    static bool titleBarGoesAway()
    {
        if (!VbdSystem::desktopIs("KDE"))
            return true;
        const QString library = KSharedConfig::openConfig(QStringLiteral("kwinrc"))
                                    ->group(QStringLiteral("org.kde.kdecoration2"))
                                    .readEntry("library", QStringLiteral("org.kde.breeze"));
        if (library != QLatin1String("org.kde.breeze") && library != QLatin1String("org.kde.darkly"))
            return false;
        // the file KWin reads, not the one of this process: they differ when only Dolphin has our theme
        const KConfig config(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QLatin1Char('/') + library.section(QLatin1Char('.'), -1)
                                 + QLatin1String("rc"),
                             KConfig::SimpleConfig);
        const QStringList groups = config.groupList();
        return std::any_of(groups.begin(), groups.end(), [&config](const QString &name) {
            const KConfigGroup group = config.group(name);
            return name.startsWith(QLatin1String("Windeco Exception")) && group.readEntry("Enabled", false) && group.readEntry("HideTitleBar", false)
                && group.readEntry("ExceptionPattern").contains(VbdHeaderMark);
        });
    }

    // enabled per application: darklyrc, [VBD] HeaderApps=boringfiles
    static bool wanted(const QWidget *widget)
    {
        static const bool app = KSharedConfig::openConfig(QStringLiteral("darklyrc"))
                                    ->group(QStringLiteral("VBD"))
                                    .readEntry("HeaderApps", QStringList())
                                    .contains(QCoreApplication::applicationName())
            && titleBarGoesAway();
        return app && qobject_cast<const QToolBar *>(widget) && widget->objectName() == QLatin1String("mainToolBar")
            && qobject_cast<const QMainWindow *>(widget->parentWidget()) && widget->parentWidget()->isWindow();
    }

    static void install(QToolBar *bar)
    {
        if (bar->property("_vbd_header").toBool())
            return;
        bar->setProperty("_vbd_header", true);
        new VbdHeader(bar);
    }

    /** The width of the handle, which leaves the place for the buttons on the left. */
    static int handleExtent()
    {
        return VbdWindowButtons::widthFor(VbdSystem::layout().left.size());
    }

    explicit VbdHeader(QToolBar *bar)
        : QObject(bar)
        , m_bar(bar)
    {
        const VbdSystem::Layout &layout = VbdSystem::layout();
        if (!layout.left.isEmpty())
            m_left = new VbdWindowButtons(bar, VbdWindowButtons::Left, layout.left);
        if (!layout.right.isEmpty())
            m_right = new VbdWindowButtons(bar, VbdWindowButtons::Right, layout.right);
        // the windows of the program with a cross of their own show the same one, see CloseButton in vbdsettingsrows.h
        if (const auto &icons = VbdSystem::icons())
            qApp->setProperty("_vbd_close_icon", icons->close);
        // The layout of QToolBar takes margins off the width, but starts at the edge all the same. Only the handle for moving the
        // toolbar shifts the first button. So buttons on the left get the place of the handle: they cover it, and nobody can drag it
        const bool handle = !layout.left.isEmpty();
        bar->setMovable(handle);
        if (handle) {
            connect(bar, &QToolBar::movableChanged, this, [bar](bool movable) {
                if (!movable) // KToolBar does this when the toolbars are locked
                    bar->setMovable(true);
            });
        }
        bar->setMinimumHeight(BarH);
        bar->installEventFilter(this);
        bar->window()->installEventFilter(this);
        place();
        markTitle();
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object == m_bar) {
            if (event->type() == QEvent::Resize || event->type() == QEvent::Show || event->type() == QEvent::LayoutDirectionChange
                || event->type() == QEvent::LayoutRequest) {
                place();
            } else if (event->type() == QEvent::MouseButtonDblClick && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
                QWidget *window = m_bar->window();
                window->isMaximized() ? window->showNormal() : window->showMaximized();
                return true;
            }
        } else if (event->type() == QEvent::WindowTitleChange) {
            markTitle();
        }
        return false;
    }

private:
    void place()
    {
        const VbdSystem::Layout &layout = VbdSystem::layout();
        const int left = VbdWindowButtons::widthFor(layout.left.size()), right = VbdWindowButtons::widthFor(layout.right.size());
        const QMargins margins(4, 0, qMax(4, right), 0);
        if (m_bar->contentsMargins() != margins)
            m_bar->setContentsMargins(margins);
        if (m_bar->orientation() == Qt::Horizontal && m_bar->minimumHeight() < BarH)
            m_bar->setMinimumHeight(BarH); // QToolBar forgets it when the look of its buttons changes
        if (m_left && m_bar->orientation() == Qt::Horizontal) {
            // QToolBar takes the width of the handle for its height as well
            int height = BarH;
            for (QAction *action : m_bar->actions()) {
                if (const QWidget *item = m_bar->widgetForAction(action))
                    height = qMax(height, item->sizeHint().height() + 8);
            }
            if (m_bar->maximumHeight() != height)
                m_bar->setMaximumHeight(height);
        }
        if (m_left) {
            m_left->setGeometry(0, 0, left, m_bar->height());
            m_left->raise();
        }
        if (m_right) {
            m_right->setGeometry(m_bar->width() - right, 0, right, m_bar->height());
            m_right->raise();
        }
    }
    void markTitle()
    {
        QWidget *window = m_bar->window();
        const QString title = window->windowTitle();
        if (!title.endsWith(VbdHeaderMark))
            window->setWindowTitle(title + VbdHeaderMark);
    }

    QToolBar *m_bar;
    QPointer<VbdWindowButtons> m_left, m_right;
};
}
