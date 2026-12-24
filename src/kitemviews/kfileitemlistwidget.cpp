/*
 * SPDX-FileCopyrightText: 2011 Peter Penz <peter.penz19@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kfileitemlistwidget.h"
#include "kfileitemlistview.h"
#include "kfileitemmodel.h"
#include "kitemlistview.h"

#include "dolphin_contentdisplaysettings.h"

#include <KFormat>
#include <KLocalizedString>

#include <QGraphicsScene>
#include <QGraphicsView>
#include <QMimeDatabase>

#include <cmath>

KFileItemListWidgetInformant::KFileItemListWidgetInformant()
    : KStandardItemListWidgetInformant()
{
}

KFileItemListWidgetInformant::~KFileItemListWidgetInformant() = default;

qreal KFileItemListWidgetInformant::preferredRoleColumnWidth(const QByteArray &role, int index, const KItemListView *view) const
{
    const qreal textWidth = fixedTextWidth(role, view->styleOption().font);
    if (textWidth > 0) {
        return textWidth + KStandardItemListWidget::columnPadding(view->styleOption());
    }
    return KStandardItemListWidgetInformant::preferredRoleColumnWidth(role, index, view);
}

qreal KFileItemListWidgetInformant::fixedTextWidth(const QByteArray &role, const QFont &font) const
{
    const bool isDate = role == "modificationtime" || role == "creationtime" || role == "accesstime" || role == "deletiontime" || role == "imageDateTime";
    if (!isDate && role != "size" && role != "type") {
        return 0;
    }

    // The date of today is not part of the key, because the width of "Today" and "Yesterday" is the same on every day
    const QString key = QString::fromLatin1(isDate ? QByteArrayLiteral("date") : role) + QLatin1Char('|') + font.key()
        + (ContentDisplaySettings::useShortRelativeDates() ? QLatin1String("|short") : QLatin1String("|full"));
    if (const auto it = m_fixedTextWidths.constFind(key); it != m_fixedTextWidths.constEnd()) {
        return it.value();
    }

    const QFontMetricsF metrics(font);
    const QFontMetricsF linkMetrics(customizedFontForLinks(font));
    qreal width = 0;
    const auto fit = [&](const QString &text) {
        width = qMax(width, std::ceil(qMax(metrics.horizontalAdvance(text), linkMetrics.horizontalAdvance(text))) + 1);
    };

    if (role == "type") {
        width = std::ceil(metrics.averageCharWidth() * 31); // the view makes it smaller when there is not enough space
    } else if (role == "size") {
        fit(i18ncp("@item:intable", "%1 item", "%1 items", 88888));
        fit(KFormat(QLocale()).formatByteSize(1022.8 * 1024 * 1024));
    } else {
        // All months, in the morning and in the evening, because their names and "AM" or "PM" have different widths
        SmallHash values;
        const auto fitDate = [&](const QDate &date) {
            for (const int hour : {10, 22}) {
                values.insert("modificationtime", QDateTime(date, QTime(hour, 58)).toSecsSinceEpoch());
                fit(roleText("modificationtime", values));
            }
        };
        const QDate today = QDate::currentDate();
        fitDate(today);
        fitDate(today.addDays(-1));
        for (int month = 1; month <= 12; ++month) {
            fitDate(QDate(today.year(), month, 28));
            fitDate(QDate(today.year() - 1, month, 28));
        }
    }
    m_fixedTextWidths.insert(key, width);
    return width;
}

QString KFileItemListWidgetInformant::itemText(int index, const KItemListView *view) const
{
    Q_ASSERT(qobject_cast<KFileItemModel *>(view->model()));
    KFileItemModel *fileItemModel = static_cast<KFileItemModel *>(view->model());

    const KFileItem item = fileItemModel->fileItem(index);
    return item.text();
}

bool KFileItemListWidgetInformant::itemIsLink(int index, const KItemListView *view) const
{
    Q_ASSERT(qobject_cast<KFileItemModel *>(view->model()));
    KFileItemModel *fileItemModel = static_cast<KFileItemModel *>(view->model());

    const KFileItem item = fileItemModel->fileItem(index);
    return item.isLink();
}

QString KFileItemListWidgetInformant::roleText(const QByteArray &role, const SmallHash &values, ForUsageAs forUsageAs) const
{
    QString text;
    const QVariant roleValue = values.value(role);
    QLocale local;
    KFormat formatter(local);

    // Implementation note: In case if more roles require a custom handling
    // use a hash + switch for a linear runtime.

    auto formatDate = [formatter, local, forUsageAs](const QDateTime &time) {
        if (forUsageAs == KStandardItemListWidgetInformant::ForUsageAs::DisplayedText && ContentDisplaySettings::useShortRelativeDates()) {
            // VBD: a short form for all dates, for example "Today, 14:07", "Nov 22, 15:36" or "Nov 22, 2025"
            const QDate date = time.date();
            const QDate today = QDate::currentDate();
            const QString clock = local.toString(time.time(), QLocale::ShortFormat);
            if (date == today || date == today.addDays(-1)) {
                return QString(formatter.formatRelativeDate(date, QLocale::ShortFormat) + QLatin1String(", ") + clock);
            }
            const bool monthFirst = local.dateFormat(QLocale::ShortFormat).startsWith(QLatin1Char('M'));
            const QString day = local.toString(date, monthFirst ? QStringLiteral("MMM d") : QStringLiteral("d MMM"));
            const QString separator = monthFirst ? QStringLiteral(", ") : QStringLiteral(" ");
            if (date.year() == today.year()) {
                return QString(day + QLatin1String(", ") + clock);
            }
            return QString(day + separator + QString::number(date.year()));
        }
        if (ContentDisplaySettings::useShortRelativeDates()) {
            return formatter.formatRelativeDateTime(time,
                                                    forUsageAs == KStandardItemListWidgetInformant::ForUsageAs::DisplayedText ? QLocale::ShortFormat
                                                                                                                              : QLocale::LongFormat);
        } else {
            return local.toString(time, forUsageAs == KStandardItemListWidgetInformant::ForUsageAs::DisplayedText ? QLocale::ShortFormat : QLocale::LongFormat);
        }
    };

    if (role == "size") {
        if (values.value("isDir").toBool()) {
            if (!roleValue.isNull() && roleValue != -1) {
                // The item represents a directory.
                if (ContentDisplaySettings::directorySizeMode() == ContentDisplaySettings::EnumDirectorySizeMode::ContentCount
                    || roleValue == -2 /* size is invalid */) {
                    //  Show the number of sub directories instead of the file size of the directory.
                    const int count = values.value("count").toInt();
                    text = i18ncp("@item:intable", "%1 item", "%1 items", count);
                } else {
                    // if we have directory size available
                    const KIO::filesize_t size = roleValue.value<KIO::filesize_t>();
                    text = formatter.formatByteSize(size);
                }
            }
        } else {
            const KIO::filesize_t size = roleValue.value<KIO::filesize_t>();
            text = formatter.formatByteSize(size);
        }
    } else if (role == "modificationtime" || role == "creationtime" || role == "accesstime") {
        bool ok;
        const long long time = roleValue.toLongLong(&ok);
        if (ok && time != -1) {
            const QDateTime dateTime = QDateTime::fromSecsSinceEpoch(time);
            text = formatDate(dateTime);
        }
    } else if (role == "deletiontime" || role == "imageDateTime") {
        const QDateTime dateTime = roleValue.toDateTime();
        if (dateTime.isValid()) {
            text = formatDate(dateTime);
        }
    } else if (role == "dimensions") {
        const auto dimensions = roleValue.toSize();
        if (dimensions.isValid()) {
            text = i18nc("width × height", "%1 × %2", dimensions.width(), dimensions.height());
        }
    } else if (role == "permissions") {
        const auto permissions = roleValue.value<QVariantList>();

        switch (ContentDisplaySettings::usePermissionsFormat()) {
        case ContentDisplaySettings::EnumUsePermissionsFormat::SymbolicFormat:
            text = permissions.at(0).toString();
            break;
        case ContentDisplaySettings::EnumUsePermissionsFormat::NumericFormat:
            text = QString::number(permissions.at(1).toInt(), 8);
            break;
        case ContentDisplaySettings::EnumUsePermissionsFormat::CombinedFormat:
            text = QLatin1String("%1 (%2)").arg(permissions.at(0).toString()).arg(permissions.at(1).toInt(), 0, 8);
            break;
        }
    } else {
        text = KStandardItemListWidgetInformant::roleText(role, values, forUsageAs);
    }

    return text;
}

QFont KFileItemListWidgetInformant::customizedFontForLinks(const QFont &baseFont) const
{
    // The customized font should be italic if the file is a symbolic link.
    QFont font(baseFont);
    font.setItalic(true);
    return font;
}

KFileItemListWidget::KFileItemListWidget(KItemListWidgetInformant *informant, QGraphicsItem *parent)
    : KStandardItemListWidget(informant, parent)
{
}

KFileItemListWidget::~KFileItemListWidget() = default;

KItemListWidgetInformant *KFileItemListWidget::createInformant()
{
    return new KFileItemListWidgetInformant();
}

bool KFileItemListWidget::isRoleRightAligned(const QByteArray &role) const
{
    return role == "size" || role == "permissions";
}

bool KFileItemListWidget::isHidden() const
{
    return data().value("isHidden").toBool();
}

QFont KFileItemListWidget::customizedFont(const QFont &baseFont) const
{
    // The customized font should be italic if the file is a symbolic link.
    QFont font(baseFont);
    font.setItalic(data().value("isLink").toBool());
    return font;
}

int KFileItemListWidget::selectionLength(const QString &text) const
{
    // If item is a directory, use the whole text length for
    // selection (ignore all points)
    if (data().value("isDir").toBool()) {
        return numberOfUnicodeCharactersIn(text);
    }

    int indexOfExtension = text.length();

    QMimeDatabase db;
    const QString extension = db.suffixForFileName(text);
    if (extension.isEmpty()) {
        // For an unknown extension just exclude the extension after
        // the last dot. This does not work for multiple extensions like
        // *.tar.gz but usually this is anyhow a known extension.
        indexOfExtension = text.lastIndexOf(QLatin1Char('.'));

        // if there either is no dot, or the last dot is the first or last char, treat as no extension.
        if (indexOfExtension < 1 || indexOfExtension == text.length() - 1) {
            indexOfExtension = text.length();
        }
    } else {
        indexOfExtension -= extension.length() + 1;
    }

    return numberOfUnicodeCharactersIn(text.left(indexOfExtension));
}

void KFileItemListWidget::hoverSequenceStarted()
{
    KFileItemListView *view = listView();

    if (!view) {
        return;
    }

    const QUrl itemUrl = data().value("url").toUrl();

    view->setHoverSequenceState(itemUrl, 0);
}

void KFileItemListWidget::forceUpdate()
{
    updateAdditionalInfoTextColor();
    // icon layout does not include the icons in the item selection rectangle
    // so its icon does not need updating
    if (listView()->itemLayout() != KStandardItemListView::ItemLayout::IconsLayout) {
        invalidateIconCache();
    }
    update();
}

void KFileItemListWidget::hoverSequenceIndexChanged(int sequenceIndex)
{
    KFileItemListView *view = listView();

    if (!view || !data().value("supportsSequencing").toBool()) {
        return;
    }

    const QUrl itemUrl = data().value("url").toUrl();

    view->setHoverSequenceState(itemUrl, sequenceIndex);

    // Force-update the displayed icon
    invalidateIconCache();
    update();
}

void KFileItemListWidget::hoverSequenceEnded()
{
    KFileItemListView *view = listView();

    if (!view) {
        return;
    }

    view->setHoverSequenceState(QUrl(), 0);
}

KFileItemListView *KFileItemListWidget::listView()
{
    return dynamic_cast<KFileItemListView *>(parentItem());
}

#include "moc_kfileitemlistwidget.cpp"
