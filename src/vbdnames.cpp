/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdnames.h"

#include <KFilePlacesModel>
#include <KFileSystemType>
#include <KLocalizedString>

#include <QDir>
#include <QFile>
#include <QMimeDatabase>

QString VbdNames::placeText(const QUrl &folder)
{
    const QUrl url = folder.adjusted(QUrl::StripTrailingSlash | QUrl::NormalizePathSegments);
    static const KFilePlacesModel places;
    const QModelIndex place = places.closestItem(url);
    QStringList parts;
    QString rest = url.path();
    if (place.isValid() && places.url(place).scheme() == url.scheme()) {
        parts << places.text(place);
        rest = rest.mid(places.url(place).adjusted(QUrl::StripTrailingSlash).path().size());
    } else if (!url.isLocalFile()) {
        parts << (url.host().isEmpty() ? url.scheme() : url.host());
    }
    parts += rest.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return i18nc("@info the top folder of the disk", "The whole disk");
    }
    if (parts.size() > 4) { // keep the place and the last two folders
        parts = QStringList{parts.first(), QStringLiteral("…")} + parts.last(2);
    }
    return parts.join(QStringLiteral(" › "));
}

bool VbdNames::isWindowsDisk(const QUrl &folder)
{
    if (!folder.isLocalFile()) {
        return folder.scheme() == QLatin1String("mtp");
    }
    const KFileSystemType::Type type = KFileSystemType::fileSystemType(folder.toLocalFile());
    return type == KFileSystemType::Fat || type == KFileSystemType::Exfat || type == KFileSystemType::Ntfs;
}

QString VbdNames::forbiddenOnWindowsDisk(const QString &name)
{
    QString found;
    for (const QChar c : name) {
        if (QStringLiteral("<>:\"\\|?*").contains(c) && !found.contains(c)) {
            found += found.isEmpty() ? QString(c) : QLatin1Char(' ') + c;
        }
    }
    return found;
}

bool VbdNames::isTooLong(const QString &name)
{
    return QFile::encodeName(name).size() > 255; // bytes, not characters
}

QString VbdNames::extension(const QString &name, bool isFolder)
{
    return isFolder ? QString() : QMimeDatabase().suffixForFileName(name);
}
