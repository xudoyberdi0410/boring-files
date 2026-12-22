/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDNAMES_H
#define VBDNAMES_H

#include "dolphin_export.h"

#include <QUrl>

/** VBD: what the windows for new names have to know about names and folders. */
namespace VbdNames
{
/** The place and the folders below it, "Documents › Reports", and not the whole path. */
DOLPHIN_EXPORT QString placeText(const QUrl &folder);

/** FAT, exFAT, NTFS and phones: some characters cannot be stored, and "A.txt" and "a.txt" are one file. */
DOLPHIN_EXPORT bool isWindowsDisk(const QUrl &folder);

/** The characters of \a name that such a disk cannot store, with spaces between them. */
DOLPHIN_EXPORT QString forbiddenOnWindowsDisk(const QString &name);

/** Longer than any disk can store. */
DOLPHIN_EXPORT bool isTooLong(const QString &name);

/** The end of the name that says what kind of file it is, without the dot. Folders have none. */
DOLPHIN_EXPORT QString extension(const QString &name, bool isFolder);
}

#endif
