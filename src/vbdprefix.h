/*
 * SPDX-FileCopyrightText: 2026 Very Boring Desktop
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDPREFIX_H
#define VBDPREFIX_H

namespace VbdPrefix
{
/**
 * Lets a Dolphin that is installed outside of /usr find what was installed next to it: the style, the translations
 * and, if there is one, the theme in etc/xdg. Has to be the first call in main().
 *
 * The environment itself stays as it was, so programs started from Dolphin know nothing about our theme.
 */
void activate();
}

#endif
