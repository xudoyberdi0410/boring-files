/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include "vbdmenus.h"

#include <KFilePlacesModel>
#include <KIO/FileSystemFreeSpaceJob>
#include <Solid/Device>

#include <QAbstractItemView>
#include <QDateTime>
#include <QHash>
#include <QHelpEvent>
#include <QIcon>
#include <QListView>
#include <QPainter>
#include <QStorageInfo>
#include <QStyledItemDelegate>
#include <QToolTip>

/**
 * VBD: paints the places panel.
 *
 * The icons have one color, the place with the open folder is highlighted, and a disk has a second line with the used space.
 * This class only paints. KFilePlacesViewDelegate still finds out what was clicked, so the titles of the sections and the
 * button "Eject" have to be at the same positions as there.
 */
class VbdPlacesDelegate : public QStyledItemDelegate
{
public:
    explicit VbdPlacesDelegate(QListView *view)
        : QStyledItemDelegate(view)
        , m_view(view)
    {
    }

    /** Sets the folder that is open. */
    void setUrl(const QUrl &url)
    {
        m_url = url;
        m_view->viewport()->update();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        int height = index.data(KFilePlacesModel::CapacityBarRecommendedRole).toBool() ? DiskRow : Row;
        if (isSectionHeader(index)) {
            height += headerHeight();
        }
        return QSize(option.rect.width(), height);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto *model = static_cast<const KFilePlacesModel *>(index.model());
        const bool rtl = option.direction == Qt::RightToLeft;
        const QColor text = option.palette.color(QPalette::Active, QPalette::WindowText);
        const QColor accent = option.palette.color(QPalette::Active, QPalette::Link);
        const auto faded = [&option](qreal alpha) {
            return fadedText(option, alpha);
        };
        const auto flip = [&](const QRect &rect) {
            return QStyle::visualRect(option.direction, option.rect, rect);
        };

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);

        QRect row = option.rect;
        if (isSectionHeader(index)) {
            paintHeader(painter, option, index);
            row.setTop(row.top() + headerHeight());
        }
        if (model->isHidden(index)) {
            painter->setOpacity(0.5);
        }

        const QRect pill = row.adjusted(Inset, 1, -Inset, -1);
        const bool active = m_url.isValid() && model->closestItem(m_url) == index;
        const bool hover = (option.state & QStyle::State_MouseOver) && row.contains(m_view->viewport()->mapFromGlobal(QCursor::pos()));
        const bool focus = m_view->hasFocus() && m_view->currentIndex() == index;
        if (active || hover || focus) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(faded(active ? 0.10 : 0.05));
            painter->drawRoundedRect(pill, 6, 6);
        }
        if (active) {
            painter->setBrush(accent);
            painter->drawRoundedRect(flip(QRect(pill.left(), pill.center().y() - 7, 3, 16)), 1.5, 1.5);
        }

        const Space space = index.data(KFilePlacesModel::CapacityBarRecommendedRole).toBool() ? spaceFor(model->url(index)) : Space();
        const bool eject = model->isTeardownOverlayRecommended(index);
        QRect label(pill.left() + 12 + 16 + 10, pill.top(), 0, pill.height());
        label.setRight(pill.right() - (eject ? 28 : 10));
        const QRect iconRect(pill.left() + 12, pill.top() + (pill.height() - 16) / 2, 16, 16);

        drawIcon(painter, flip(iconRect), index, active, active ? accent : faded(0.75));
        if (eject) {
            QIcon::fromTheme(QStringLiteral("media-eject")).paint(painter, flip(QRect(option.rect.right() - 24, iconRect.top(), 16, 16)));
        }

        if (space.size > 0) {
            label.setBottom(pill.center().y() + 3);
            paintSpace(painter, option, flip(QRect(label.left(), label.bottom() + 5, pill.right() - 10 - label.left(), 4)), space);
        }

        QFont font = option.font;
        if (active) {
            font.setWeight(QFont::Medium);
        }
        painter->setFont(font);
        painter->setPen(text);
        painter->drawText(flip(label),
                          (rtl ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter | Qt::AlignAbsolute,
                          QFontMetrics(font).elidedText(nameOf(index), Qt::ElideRight, label.width()));
        painter->restore();
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        if (event->type() != QEvent::ToolTip || !index.isValid()) {
            return QStyledItemDelegate::helpEvent(event, view, option, index);
        }
        const auto *model = static_cast<const KFilePlacesModel *>(index.model());
        QRect row = m_view->visualRect(index);
        const int x = option.direction == Qt::RightToLeft ? row.right() - event->pos().x() : event->pos().x() - row.left();
        if (model->isTeardownOverlayRecommended(index) && x >= row.width() - 24) {
            return m_view->itemDelegate()->helpEvent(event, view, option, index); // "Eject", "Unmount"
        }
        if (isSectionHeader(index)) {
            row.setTop(row.top() + headerHeight());
        }
        QStringList lines;
        if (row.contains(event->pos())) {
            const QString name = nameOf(index);
            if (option.fontMetrics.horizontalAdvance(name) > row.width() - 2 * Inset - 48) {
                lines << name;
            }
            lines << index.data(Qt::ToolTipRole).toString();
            lines.removeAll(QString());
        }
        // With the rect the tooltip disappears as soon as the pointer leaves the row
        QToolTip::showText(event->globalPos(), lines.join(QLatin1Char('\n')), m_view->viewport(), row);
        event->accept();
        return true;
    }

private:
    static constexpr int Row = 32, DiskRow = 44; // the heights
    static constexpr int Inset = 8; // between the edge of the panel and the highlight

    struct Space {
        KIO::filesize_t size = 0;
        KIO::filesize_t available = 0;
        qint64 asked = 0; // when, in seconds
    };

    static QColor fadedText(const QStyleOptionViewItem &option, qreal alpha)
    {
        QColor color = option.palette.color(QPalette::Active, QPalette::WindowText);
        color.setAlphaF(alpha);
        return color;
    }

    /** The name of a place. Solid has none for a "/" that is not a disk, as in image-based systems, only a description. */
    static QString nameOf(const QModelIndex &index)
    {
        const QString name = index.data().toString();
        return name.isEmpty() ? static_cast<const KFilePlacesModel *>(index.model())->deviceForIndex(index).description() : name;
    }

    /** Paints the title of the section above the row. */
    void paintHeader(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
    {
        QFont font = option.font;
        font.setPixelSize(11);
        font.setWeight(QFont::DemiBold);
        painter->setFont(font);
        painter->setPen(fadedText(option, 0.5));
        const QRect row = option.rect;
        const QRect header(row.left() + Inset + 10, row.top(), row.width() - 2 * Inset - 20, headerHeight() - 6);
        painter->drawText(QStyle::visualRect(option.direction, row, header),
                          (option.direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignBottom | Qt::AlignAbsolute,
                          QFontMetrics(font).elidedText(index.data(KFilePlacesModel::GroupRole).toString(), Qt::ElideRight, header.width()));
    }

    /** Paints how much of a disk is used. The bar becomes yellow and then red when the disk is almost full. */
    static void paintSpace(QPainter *painter, const QStyleOptionViewItem &option, const QRect &track, const Space &space)
    {
        const qreal used = qBound(0.0, 1.0 - qreal(space.available) / qreal(space.size), 1.0);
        painter->setPen(Qt::NoPen);
        painter->setBrush(fadedText(option, 0.12));
        painter->drawRoundedRect(track, 2, 2);
        QRect fill = track;
        fill.setWidth(qMax(4, qRound(track.width() * used)));
        if (option.direction == Qt::RightToLeft) {
            fill.moveRight(track.right());
        }
        painter->setBrush(VbdMenu::fullnessColor(used, option.palette.color(QPalette::Active, QPalette::Link)));
        painter->drawRoundedRect(fill, 2, 2);
    }

    /** Whether the row is the first visible one of its section, so that it has the title above it. */
    bool isSectionHeader(const QModelIndex &index) const
    {
        const auto *model = static_cast<const KFilePlacesModel *>(index.model());
        for (int row = index.row() - 1; row >= 0; --row) {
            const QModelIndex previous = model->index(row, 0);
            if (!m_view->isRowHidden(row)) {
                return previous.data(KFilePlacesModel::GroupRole) != index.data(KFilePlacesModel::GroupRole);
            }
        }
        return true;
    }

    /** The same as in KFilePlacesViewDelegate. */
    int headerHeight() const
    {
        return m_view->fontMetrics().height() + 3 * (4 + m_view->spacing());
    }

    /** Paints our own icon in \a color if there is one for the place, or else the usual icon. */
    static void drawIcon(QPainter *painter, const QRect &rect, const QModelIndex &index, bool filled, const QColor &color)
    {
        // How the name of the icon begins, and the name of ours without "vbd-place-". The first match is used
        static const std::pair<QLatin1String, QLatin1String> names[] = {
            {QLatin1String("user-home"), QLatin1String("home")},
            {QLatin1String("user-desktop"), QLatin1String("desktop")},
            {QLatin1String("folder-documents"), QLatin1String("documents")},
            {QLatin1String("folder-downloads"), QLatin1String("downloads")},
            {QLatin1String("folder-music"), QLatin1String("music")},
            {QLatin1String("folder-pictures"), QLatin1String("pictures")},
            {QLatin1String("folder-videos"), QLatin1String("videos")},
            {QLatin1String("user-trash"), QLatin1String("trash")},
            {QLatin1String("network"), QLatin1String("network")},
            {QLatin1String("folder-network"), QLatin1String("network")},
            {QLatin1String("document-open-recent"), QLatin1String("recent")},
            {QLatin1String("folder-open-recent"), QLatin1String("recent-folders")},
            {QLatin1String("drive"), QLatin1String("drive")},
            {QLatin1String("folder"), QLatin1String("folder")},
        };
        const QString original = index.data(KFilePlacesModel::IconNameRole).toString();
        QIcon icon;
        for (const auto &[prefix, name] : names) {
            if (original.startsWith(prefix)) {
                const QString line = QLatin1String("vbd-place-") + name;
                icon = filled ? QIcon::fromTheme(line + QLatin1String("-filled"), QIcon::fromTheme(line)) : QIcon::fromTheme(line);
                break;
            }
        }
        if (icon.isNull()) {
            index.data(Qt::DecorationRole).value<QIcon>().paint(painter, rect);
            return;
        }
        painter->drawPixmap(rect, VbdMenu::tintedIcon(icon, rect.size(), painter->device()->devicePixelRatio(), color));
    }

    /** The space of a disk as far as it is known. It is read again at most once in a minute, and then the panel is painted anew. */
    Space spaceFor(const QUrl &url) const
    {
        if (!url.isValid()) {
            return {};
        }
        Space &space = m_space[url];
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        if (now - space.asked > 60) {
            space.asked = now;
            auto *job = KIO::fileSystemFreeSpace(url);
            connect(job, &KJob::result, this, [this, job, url] {
                // A DVD or the image of the system is always full, that is nothing to warn about
                const bool image = !job->error() && !job->availableSize() && url.isLocalFile() && QStorageInfo(url.toLocalFile()).isReadOnly();
                if (!job->error() && !image) {
                    m_space[url].size = job->size();
                    m_space[url].available = job->availableSize();
                    m_view->viewport()->update();
                }
            });
        }
        return space;
    }

    QListView *m_view;
    QUrl m_url;
    mutable QHash<QUrl, Space> m_space;
};
