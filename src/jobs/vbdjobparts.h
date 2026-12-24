/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: parts of the windows that appear while files are copied, moved and deleted.
#include "settings/vbdsettingsrows.h"

#include <KFormat>
#include <KLocalizedString>

#include <QClipboard>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QLocale>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QStyleOption>
#include <QUrl>

#include <cmath>

namespace VbdJobs
{
/** The name of a file as people see it. */
inline QString fileName(const QUrl &url)
{
    QString name = url.fileName();
    if (url.scheme() == QLatin1String("trash") && url.path().count(QLatin1Char('/')) == 1) {
        // The trash adds the number of the disk: "trash:/0-name"
        const auto dash = name.indexOf(QLatin1Char('-'));
        bool number = false;
        name.left(dash).toInt(&number);
        if (dash > 0 && number) {
            name.remove(0, dash + 1);
        }
    }
    return name.isEmpty() ? url.toDisplayString(QUrl::PreferLocalFile) : name;
}

/** The folder that \a url is in. */
inline QUrl parentFolder(const QUrl &url)
{
    return url.adjusted(QUrl::StripTrailingSlash).adjusted(QUrl::RemoveFilename);
}

inline QString fullPath(const QUrl &url)
{
    return url.toDisplayString(QUrl::PreferLocalFile);
}

inline QString folderName(const QUrl &url);

/** The path for a place with little room. The home folder has a short name there: "Home/Documents". */
inline QString shortPath(const QUrl &url)
{
    const QUrl clean = url.adjusted(QUrl::StripTrailingSlash);
    if (!clean.isLocalFile()) {
        return clean.toDisplayString();
    }
    const QString path = clean.toLocalFile(), home = QDir::homePath();
    if (path == home || path.startsWith(home + QLatin1Char('/'))) {
        return folderName(QUrl::fromLocalFile(home)) + path.mid(home.size());
    }
    return path;
}

/** The short name of a folder: "Documents". */
inline QString folderName(const QUrl &url)
{
    if (url.scheme() == QLatin1String("trash") && url.path().size() <= 1) {
        return i18nc("@info the place for deleted files", "Trash");
    }
    const QUrl clean = url.adjusted(QUrl::StripTrailingSlash);
    if (clean.isLocalFile() && clean.toLocalFile() == QDir::homePath()) {
        return i18nc("@info the home folder", "Home");
    }
    return clean.fileName().isEmpty() ? fullPath(clean) : clean.fileName();
}

/**
 * Adds invisible places where a line may end. Long names and paths often have no spaces, and without this a label could not
 * break them into lines.
 */
inline QString breakable(const QString &text)
{
    QString result;
    int run = 0; // the number of characters since the last place for a line break
    for (const QChar c : text) {
        result += c;
        run = c.isSpace() ? 0 : run + 1;
        if (c == QLatin1Char('/') || c == QLatin1Char('_') || c == QLatin1Char('.') || (run >= 24 && !c.isHighSurrogate())) {
            result += QChar(0x200b);
            run = 0;
        }
    }
    return result;
}

inline QString elided(const QString &name, const QFont &font, int width)
{
    return QFontMetrics(font).elidedText(name, Qt::ElideMiddle, width);
}

/** The format of the list of files: "Today, 14:07", "Nov 22, 15:36", "Nov 22, 2025, 15:36". */
inline QString shortDate(const QDateTime &moment, bool seconds = false)
{
    const QLocale locale;
    const QDateTime time = moment.toLocalTime(); // KIO often gives it in UTC
    const QDate date = time.date(), today = QDate::currentDate();
    QString format = locale.timeFormat(QLocale::ShortFormat);
    if (seconds && !format.contains(QLatin1Char('s'))) {
        format.replace(QLatin1String("mm"), QLatin1String("mm:ss"));
    }
    const QString clock = locale.toString(time.time(), format);
    if (date == today || date == today.addDays(-1)) {
        return KFormat(locale).formatRelativeDate(date, QLocale::ShortFormat) + QLatin1String(", ") + clock;
    }
    const bool monthFirst = locale.dateFormat(QLocale::ShortFormat).startsWith(QLatin1Char('M'));
    const QString day = locale.toString(date, monthFirst ? QStringLiteral("MMM d") : QStringLiteral("d MMM"));
    const QString year = date.year() == today.year() ? QString() : (monthFirst ? QStringLiteral(", ") : QStringLiteral(" ")) + QString::number(date.year());
    return day + year + QLatin1String(", ") + clock;
}

/** \a font with digits of the same width. A text with a changing number does not move then. */
inline QFont withEqualDigits(QFont font)
{
    font.setFeature(QFont::Tag("tnum"), 1);
    return font;
}

inline bool isDark(const QWidget *widget)
{
    return widget->palette().color(QPalette::Window).lightnessF() < 0.5;
}

/** \a width, or less if the screen of \a host is narrower. */
inline int fittingWidth(const QWidget *host, int width)
{
    const QScreen *screen = host ? host->screen() : QGuiApplication::primaryScreen();
    return screen ? qMin(width, screen->availableGeometry().width() - 24) : width;
}

/**
 * A button from docs/02-design-system/components/01-buttons.md.
 *
 * It is a QPushButton because only that can be the default button of a dialog, the one that Enter presses.
 */
class Button : public QPushButton
{
    Q_OBJECT
public:
    enum Tone {
        Quiet,
        Main,
        Danger, // red, for something that cannot be undone
        DangerText, // only the text is red
    };

    Button(const QString &text, Tone tone, QWidget *parent)
        : QPushButton(text, parent)
        , m_tone(tone)
    {
        setAttribute(Qt::WA_Hover);
        setAutoDefault(true);
        setFixedHeight(30);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override
    {
        return QSize(qMax(72, fontMetrics().horizontalAdvance(plainText()) + 28), height());
    }

    QSize minimumSizeHint() const override
    {
        return sizeHint();
    }

    QString plainText() const
    {
        return KLocalizedString::removeAcceleratorMarker(text());
    }

    /** Sets the text if it is a new one. The old text may have a "&" that KDE has added, and it should not be lost. */
    void setPlainText(const QString &words)
    {
        if (plainText() != words) {
            setText(words);
            updateGeometry();
        }
    }

    Tone tone() const
    {
        return m_tone;
    }

protected:
    void focusInEvent(QFocusEvent *event) override
    {
        if (event->reason() != Qt::ActiveWindowFocusReason) {
            // The main button needs no ring when the window opens, its color shows that Enter presses it. QDialog says then
            // that Tab has moved the focus, but the window is not active yet
            const bool tab = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
            m_ring = m_tone == Main ? tab && isActiveWindow() : tab || event->reason() == Qt::OtherFocusReason;
        }
        QPushButton::focusInEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool dark = isDark(this), hover = isEnabled() && underMouse();
        const QColor red =
            m_tone == DangerText ? KColorScheme(QPalette::Active, KColorScheme::Window).foreground(KColorScheme::NegativeText).color() : VbdMenu::dangerFill();
        const bool filled = isEnabled() && (m_tone == Main || m_tone == Danger);
        QColor fill = VbdMenu::tint(this, isDown() ? 0.14 : hover ? 0.1 : 0.05), ink = VbdMenu::tint(this, isEnabled() ? 1 : 0.6);
        if (filled) {
            fill = m_tone == Danger ? red : VbdMenu::styleColor("AccentFill", palette().color(QPalette::Highlight));
            ink = VbdMenu::inkOn(fill);
            fill = isDown() ? fill.darker(115) : hover ? (dark ? fill.lighter(110) : fill.darker(108)) : fill;
        } else if (m_tone == DangerText && isEnabled()) {
            ink = red;
            if (hover) {
                fill = red;
                fill.setAlphaF(isDown() ? 0.24 : 0.16);
            }
        }
        const bool ring = m_ring && hasFocus();
        // On a filled button the ring could not be seen without a gap
        VbdMenu::plate(&painter, ring && filled ? QRectF(rect()).adjusted(3, 3, -3, -3) : QRectF(rect()), ring && filled ? 3 : 6, fill);
        if (ring) {
            VbdMenu::plate(&painter, rect(), 6, Qt::transparent, VbdMenu::styleColor("BorderFocus", palette().color(QPalette::Highlight)), 2);
        }
        painter.setPen(ink);
        QStyleOptionButton option;
        initStyleOption(&option);
        const bool underline = style()->styleHint(QStyle::SH_UnderlineShortcut, &option, this);
        painter.drawText(rect(), Qt::AlignCenter | (underline ? Qt::TextShowMnemonic : Qt::TextHideMnemonic), text());
    }

private:
    Tone m_tone;
    bool m_ring = false; // whether to show that the button has the focus
};

/** A line of text that is cut when there is too little room. The tooltip shows the whole text. */
class Line : public QWidget
{
public:
    explicit Line(QWidget *parent, Qt::TextElideMode mode = Qt::ElideMiddle, qreal strength = 1)
        : QWidget(parent)
        , m_mode(mode)
        , m_strength(strength)
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }

    /** \a whole is for the tooltip and for "Copy" in the menu, for example the full path. */
    void setText(const QString &text, const QString &whole = {})
    {
        if (m_text == text && m_whole == whole) {
            return;
        }
        m_text = text;
        m_whole = whole;
        setAccessibleName(whole.isEmpty() ? text : whole);
        updateToolTip();
        update();
    }

    QString text() const
    {
        return m_text;
    }

    Qt::Alignment alignment = Qt::AlignLeading;

    QSize sizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(m_text) + 1, fontMetrics().height() + 2);
    }

protected:
    void resizeEvent(QResizeEvent *) override
    {
        updateToolTip();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setPen(VbdMenu::tint(this, m_strength));
        painter.setLayoutDirection(m_text.isRightToLeft() ? Qt::RightToLeft : Qt::LeftToRight); // the text decides the order of the words
        painter.drawText(rect(),
                         Qt::AlignVCenter | Qt::TextSingleLine | QStyle::visualAlignment(layoutDirection(), alignment) | Qt::AlignAbsolute,
                         fontMetrics().elidedText(m_text, m_mode, width()));
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (m_whole.isEmpty()) {
            return;
        }
        auto *menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18nc("@action:inmenu", "Copy"), this, [this] {
            QGuiApplication::clipboard()->setText(m_whole);
        });
        menu->popup(event->globalPos());
    }

private:
    void updateToolTip()
    {
        const bool cut = fontMetrics().horizontalAdvance(m_text) > width();
        setToolTip(m_whole.isEmpty() ? (cut ? m_text : QString()) : m_whole);
    }

    QString m_text, m_whole;
    Qt::TextElideMode m_mode;
    qreal m_strength;
};

/** A thin progress bar. A short piece runs along it as long as the size of the work is not known. */
class Progress : public QProgressBar
{
public:
    explicit Progress(QWidget *parent)
        : QProgressBar(parent)
    {
        setTextVisible(false);
        setFixedHeight(6);
        m_step.setInterval(33);
        connect(&m_step, &QTimer::timeout, this, [this] {
            m_offset = std::fmod(m_offset + 0.015, 1.3);
            update();
        });
    }

    /** \a percent is -1 if it is not known. A \a quiet bar is gray and does not move, for example during a pause. */
    void setProgress(int percent, bool quiet)
    {
        setRange(0, percent < 0 ? 0 : 100);
        setValue(qMax(0, percent));
        m_quiet = quiet;
        const bool runs = percent < 0 && !quiet;
        if (runs != m_step.isActive()) {
            runs ? m_step.start() : m_step.stop();
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        VbdMenu::plate(&painter, rect(), 3, VbdMenu::tint(this, 0.12));
        qreal from = 0, to = maximum() ? qreal(value()) / maximum() : 0;
        if (!maximum()) {
            from = qBound(0.0, m_offset - 0.3, 1.0);
            to = qMin(1.0, m_offset);
        }
        if (to <= from) {
            return;
        }
        if (isRightToLeft()) {
            std::swap(from, to);
            from = 1 - from;
            to = 1 - to;
        }
        QRectF bar(width() * from, 0, qMax(6.0, width() * (to - from)), height());
        if (isRightToLeft()) {
            bar.moveRight(width() * to);
        }
        VbdMenu::plate(&painter, bar, 3, m_quiet ? VbdMenu::tint(this, 0.35) : VbdMenu::styleColor("AccentFill", palette().color(QPalette::Highlight)));
    }

private:
    QTimer m_step;
    qreal m_offset = 0;
    bool m_quiet = false;
};

/** The button in the header that hides the window while the work goes on. It has the place and the size of "Close". */
class HideButton : public VbdSettings::PlainButton
{
public:
    explicit HideButton(QWidget *parent)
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
        if (underMouse()) {
            VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, isDown() ? 0.14 : 0.09));
        }
        painter.setPen(QPen(VbdMenu::tint(this, 1), 1.2, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(13.5, 12.5), QPointF(22.5, 12.5));
    }
};
}
