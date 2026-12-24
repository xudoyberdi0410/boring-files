/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDNAMES_H
#define VBDNAMES_H

#include "dolphin_export.h"

#include <QUrl>

/** VBD: questions about names and folders, for the windows that ask for new names. */
namespace VbdNames
{
/** The place and the folders below it instead of the whole path, for example "Documents › Reports". */
DOLPHIN_EXPORT QString placeText(const QUrl &folder);

/**
 * Whether \a folder is on a disk with the rules of Windows: FAT, exFAT, NTFS or a phone.
 *
 * Some characters are not allowed there, and "A.txt" and "a.txt" are the same file.
 */
DOLPHIN_EXPORT bool isWindowsDisk(const QUrl &folder);

/** The characters of \a name that such a disk cannot store, with spaces between them. */
DOLPHIN_EXPORT QString forbiddenOnWindowsDisk(const QString &name);

/** Whether \a name is longer than file systems allow. */
DOLPHIN_EXPORT bool isTooLong(const QString &name);

/** The extension without the dot, for example "tar.gz". Empty for folders. */
DOLPHIN_EXPORT QString extension(const QString &name, bool isFolder);
}

#endif
