/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: which window buttons the desktop has, on which side, and how they look in its icon theme.
// Plasma keeps this in the settings of KWin. Other desktops offer the settings of GNOME through the portal.
#include <KConfig>
#include <KConfigGroup>
#include <KIconTheme>
#include <KSharedConfig>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QIcon>
#include <QList>
#include <QStandardPaths>

#include <array>
#include <optional>

namespace Darkly::VbdSystem
{
enum Button {
    Minimize,
    Maximize,
    Close
};

struct Layout {
    QList<Button> left;
    QList<Button> right;
};

inline bool desktopIs(const char *name)
{
    return qgetenv("XDG_CURRENT_DESKTOP").split(':').contains(name);
}

/** A setting of GNOME, empty when there is no portal or it does not know the setting. */
inline QString portalSetting(const QString &group, const QString &key)
{
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"),
                                                       QStringLiteral("/org/freedesktop/portal/desktop"),
                                                       QStringLiteral("org.freedesktop.portal.Settings"),
                                                       QStringLiteral("ReadOne"));
    call << group << key;
    // A connection of its own: the portal ties the common one to the first request, and Qt could not register the program
    // any more. The window waits for the answer, so a portal that hangs must not hold it up for long
    const QString name = QStringLiteral("vbd-window-buttons");
    const QDBusMessage reply = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name).call(call, QDBus::Block, 500);
    QDBusConnection::disconnectFromBus(name);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};
    return reply.arguments().constFirst().value<QDBusVariant>().variant().toString();
}

/** KWin has a letter for each button. We have no place for the others, such as the menu or "keep above". */
inline QList<Button> fromKWin(const QString &letters)
{
    QList<Button> buttons;
    for (const QChar letter : letters) {
        if (letter == QLatin1Char('I'))
            buttons << Minimize;
        else if (letter == QLatin1Char('A'))
            buttons << Maximize;
        else if (letter == QLatin1Char('X'))
            buttons << Close;
    }
    return buttons;
}

/** One side of a layout such as "icon:minimize,maximize,close". */
inline QList<Button> fromGnome(const QString &names)
{
    QList<Button> buttons;
    for (const QString &name : names.split(QLatin1Char(','))) {
        if (name.trimmed() == QLatin1String("minimize"))
            buttons << Minimize;
        else if (name.trimmed() == QLatin1String("maximize"))
            buttons << Maximize;
        else if (name.trimmed() == QLatin1String("close"))
            buttons << Close;
    }
    return buttons;
}

inline Layout readLayout()
{
    if (desktopIs("KDE")) {
        const KConfigGroup group = KSharedConfig::openConfig(QStringLiteral("kwinrc"))->group(QStringLiteral("org.kde.kdecoration2"));
        return {fromKWin(group.readEntry("ButtonsOnLeft", QStringLiteral("MS"))), fromKWin(group.readEntry("ButtonsOnRight", QStringLiteral("HIAX")))};
    }
    const QString names = portalSetting(QStringLiteral("org.gnome.desktop.wm.preferences"), QStringLiteral("button-layout"));
    if (names.contains(QLatin1Char(':')))
        return {fromGnome(names.section(QLatin1Char(':'), 0, 0)), fromGnome(names.section(QLatin1Char(':'), 1))};
    // Nobody has said anything. Hyprland does not minimize, and its usual config ignores maximizing too
    return {{}, desktopIs("Hyprland") ? QList<Button>{Close} : QList<Button>{Minimize, Maximize, Close}};
}

inline const Layout &layout()
{
    static const Layout found = readLayout();
    return found;
}

/** The icon theme of the desktop. The program itself has another one, and KConfig would answer with that. */
inline QString iconThemeName()
{
    if (!desktopIs("KDE")) {
        const QString name = portalSetting(QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("icon-theme"));
        if (!name.isEmpty())
            return name;
    }
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    // Plasma puts what comes from the global theme into kdedefaults
    for (const char *file : {"/kdeglobals", "/kdedefaults/kdeglobals"}) {
        const QString name = KConfig(config + QLatin1String(file), KConfig::SimpleConfig).group(QStringLiteral("Icons")).readEntry("Theme");
        if (!name.isEmpty())
            return name;
    }
    return QStringLiteral("breeze");
}

/** The file of the first of \a names that \a theme or one of its parents has. */
inline QString iconFile(const QString &theme, const QStringList &names)
{
    QStringList themes{theme};
    for (int i = 0; i < themes.size(); ++i) {
        const KIconTheme candidate(themes.at(i));
        if (!candidate.isValid())
            continue;
        for (const QString &name : names) {
            const QString path = candidate.iconPathByName(name, 16, KIconLoader::MatchBest);
            if (!path.isEmpty())
                return path;
        }
        for (const QString &parent : candidate.inherits()) {
            if (!themes.contains(parent))
                themes << parent;
        }
    }
    return {};
}

struct Icons {
    QIcon minimize, maximize, restore, close;
};

/** Nothing if one of the icons is missing: icons of two kinds next to each other look broken. */
inline const std::optional<Icons> &icons()
{
    static const std::optional<Icons> found = []() -> std::optional<Icons> {
        const QString theme = iconThemeName();
        std::array<QIcon, 4> icons;
        const std::array names{"window-minimize", "window-maximize", "window-restore", "window-close"};
        for (size_t i = 0; i < names.size(); ++i) {
            const QString name = QLatin1String(names[i]);
            // the symbolic ones are made to be painted in one color
            const QString file = iconFile(theme, {name + QLatin1String("-symbolic"), name});
            if (file.isEmpty())
                return std::nullopt;
            icons[i] = QIcon(file);
        }
        return Icons{icons[0], icons[1], icons[2], icons[3]};
    }();
    return found;
}
}
