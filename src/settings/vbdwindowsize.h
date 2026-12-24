/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
// VBD: our windows remember their size. This is not in vbdsettingsrows.h, because a plugin that uses it has no KWindowConfig.
#include <KConfigGroup>
#include <KSharedConfig>
#include <KWindowConfig>

#include <QWidget>
#include <QWindow>

namespace VbdSettings
{
/** Gives \a window the size it had when it was closed last time. create() has to be called before. \a name is the group in the config. */
inline void restoreWindowSize(QWidget *window, const QString &name)
{
    KWindowConfig::restoreWindowSize(window->windowHandle(), KConfigGroup(KSharedConfig::openStateConfig(), name));
    window->resize(window->windowHandle()->size());
}

inline void saveWindowSize(QWidget *window, const QString &name)
{
    KConfigGroup size(KSharedConfig::openStateConfig(), name);
    KWindowConfig::saveWindowSize(window->windowHandle(), size);
}
}
