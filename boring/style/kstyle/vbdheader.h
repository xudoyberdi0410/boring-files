/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: one-row window header. The style puts window buttons into the main
// toolbar and marks the window title, the decoration then hides its title bar.
// Dialogs carry no mark and keep the usual title bar.
#include <KColorScheme>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QApplication>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QToolBar>
#include <QToolTip>
#include <QWidget>

namespace Darkly
{
constexpr QChar VbdHeaderMark(0x2800); // blank glyph: KWin strips control and space characters

class VbdWindowButtons : public QWidget
{
public:
    static constexpr int ButtonW = 36, ButtonH = 24, Gap = 2, Left = 14;
    static constexpr int BarH = 46;

    static bool desktopIs(const char *name)
    {
        return qgetenv("XDG_CURRENT_DESKTOP").split(':').contains(name);
    }
    // Hyprland ignores minimizing, and its usual config ignores maximizing too: leave only the close button
    static int firstButton()
    {
        static const int first = desktopIs("Hyprland") ? 2 : 0;
        return first;
    }
    static int fullWidth()
    {
        const int count = 3 - firstButton();
        return Left + count * ButtonW + (count - 1) * Gap + 4;
    }

    // Plasma always gives the window a title bar. Without an exception for our mark the buttons would be there twice.
    // Other compositors that matter here (Hyprland) draw no title bar at all.
    static bool titleBarGoesAway()
    {
        if (!desktopIs("KDE"))
            return true;
        const QString library = KSharedConfig::openConfig(QStringLiteral("kwinrc"))->group(QStringLiteral("org.kde.kdecoration2"))
                                    .readEntry("library", QStringLiteral("org.kde.breeze"));
        if (library != QLatin1String("org.kde.breeze") && library != QLatin1String("org.kde.darkly"))
            return false;
        // the file KWin reads, not the one of this process: they differ when only Dolphin has our theme
        const KConfig config(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QLatin1Char('/')
                                 + library.section(QLatin1Char('.'), -1) + QLatin1String("rc"), KConfig::SimpleConfig);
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
        static const bool app = KSharedConfig::openConfig(QStringLiteral("darklyrc"))->group(QStringLiteral("VBD"))
                                    .readEntry("HeaderApps", QStringList()).contains(QCoreApplication::applicationName())
            && titleBarGoesAway();
        return app && qobject_cast<const QToolBar *>(widget) && widget->objectName() == QLatin1String("mainToolBar")
            && qobject_cast<const QMainWindow *>(widget->parentWidget()) && widget->parentWidget()->isWindow();
    }

    static void install(QToolBar *bar)
    {
        if (bar->property("_vbd_header").toBool())
            return;
        bar->setProperty("_vbd_header", true);
        new VbdWindowButtons(bar);
    }

    explicit VbdWindowButtons(QToolBar *bar)
        : QWidget(bar)
        , m_bar(bar)
    {
        setMouseTracking(true);
        setFocusPolicy(Qt::NoFocus);
        bar->setMovable(false);
        bar->setMinimumHeight(BarH);
        bar->installEventFilter(this);
        bar->window()->installEventFilter(this);
        place();
        markTitle();
        show();
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object == m_bar) {
            if (event->type() == QEvent::Resize || event->type() == QEvent::Show || event->type() == QEvent::LayoutDirectionChange) {
                place();
            } else if (event->type() == QEvent::MouseButtonDblClick && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
                toggleMaximized();
                return true;
            }
        } else if (event->type() == QEvent::WindowTitleChange) {
            markTitle();
        } else if (event->type() == QEvent::WindowStateChange) {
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
        p.fillRect(QRectF(5, (height() - 18) / 2.0, 1, 18), line);
        if (!isActiveWindow())
            text.setAlphaF(0.6);
        const bool dark = palette().color(QPalette::Window).lightnessF() < 0.5;
        for (int i = firstButton(); i < 3; ++i) {
            const QRectF r = rectOf(i);
            const bool hot = m_hover == i, down = m_pressed == i && hot;
            if (hot) {
                QColor plate = i == 2 ? (dark ? QColor(0xc4, 0x38, 0x38) : QColor(0xc4, 0x2b, 0x1c)) : palette().color(QPalette::WindowText);
                plate.setAlphaF(i == 2 ? (down ? 0.8 : 1.0) : (down ? 0.22 : 0.14));
                p.setPen(Qt::NoPen);
                p.setBrush(plate);
                p.drawRoundedRect(r, 6, 6);
            }
            p.save();
            p.translate(r.topLeft());
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(i == 2 && hot ? QColor(Qt::white) : text, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            if (i == 0) {
                p.drawLine(QPointF(13.5, 12.5), QPointF(22.5, 12.5));
            } else if (i == 2) {
                p.drawLine(QPointF(13.5, 7.5), QPointF(22.5, 16.5));
                p.drawLine(QPointF(22.5, 7.5), QPointF(13.5, 16.5));
            } else if (window()->isMaximized()) {
                p.drawRoundedRect(QRectF(13.5, 9.5, 7, 7), 1.5, 1.5);
                QPainterPath back(QPointF(16, 7.5));
                back.lineTo(20.5, 7.5);
                back.quadTo(22.5, 7.5, 22.5, 9.5);
                back.lineTo(22.5, 14);
                p.drawPath(back);
            } else {
                p.drawRoundedRect(QRectF(13.5, 7.5, 9, 9), 2, 2);
            }
            p.restore();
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
        if (hit == 0)
            window()->showMinimized();
        else if (hit == 1)
            toggleMaximized();
        else if (hit == 2)
            window()->close();
    }

private:
    QRectF rectOf(int i) const
    {
        return QRectF(Left + (i - firstButton()) * (ButtonW + Gap), (height() - ButtonH) / 2, ButtonW, ButtonH);
    }
    int at(const QPointF &pos) const
    {
        for (int i = firstButton(); i < 3; ++i) {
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
    void place()
    {
        const QMargins margins(4, 0, fullWidth(), 0);
        if (m_bar->contentsMargins() != margins)
            m_bar->setContentsMargins(margins);
        if (m_bar->orientation() == Qt::Horizontal && m_bar->minimumHeight() < BarH)
            m_bar->setMinimumHeight(BarH); // QToolBar forgets it when the look of its buttons changes
        setGeometry(m_bar->width() - fullWidth(), 0, fullWidth(), m_bar->height());
        raise();
    }
    void markTitle()
    {
        const QString title = window()->windowTitle();
        if (!title.endsWith(VbdHeaderMark))
            window()->setWindowTitle(title + VbdHeaderMark);
    }
    void toggleMaximized()
    {
        window()->isMaximized() ? window()->showNormal() : window()->showMaximized();
    }

    QToolBar *m_bar;
    int m_hover = -1;
    int m_pressed = -1;
};
}
