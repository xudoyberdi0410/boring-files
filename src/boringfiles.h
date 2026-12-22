/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef BORINGFILES_H
#define BORINGFILES_H

// Boring Files is a fork of Dolphin that can be installed next to it. These names keep the two apart.
// They are macros so that they can be parts of a string literal: QStringLiteral(BORING_ID "-%1").

// Names boringfilesrc, ~/.local/share/boringfiles, the D-Bus path and the folder of the toolbar layout.
// The .kcfg files, dolphin.qrc and boring/theme/generate.py repeat it.
#define BORING_NAME "boringfiles"
// Name of the .desktop file, of the icon and of the D-Bus service. Has to be the reversed BORING_DOMAIN and BORING_NAME.
#define BORING_ID "io.github.xudoyberdi0410.boringfiles"
#define BORING_DOMAIN "xudoyberdi0410.github.io"
#define BORING_BINARY "boring-files"
#define BORING_URL "https://github.com/xudoyberdi0410/boring-files"

#endif
