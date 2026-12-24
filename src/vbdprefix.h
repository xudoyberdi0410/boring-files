/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDPREFIX_H
#define VBDPREFIX_H

namespace VbdPrefix
{
/**
 * VBD: lets a program that is installed outside of /usr find the files that were installed with it: the style, the
 * translations and, if there is one, the theme in etc/xdg. It has to be the first call in main().
 *
 * The environment itself does not change, so our theme has no effect on the programs that are started from here.
 */
void activate();
}

#endif
