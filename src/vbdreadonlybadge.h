/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include "vbdmenus.h"

#include <QIcon>
#include <QPainter>
#include <QWidget>

/** VBD: the lock after the path of a folder in which the user cannot change anything. */
class VbdReadOnlyBadge : public QWidget
{
public:
    VbdReadOnlyBadge()
    {
        const QString text = i18nc("@info:tooltip of the lock after the path", "You can’t add, rename or delete files in this folder");
        setToolTip(text);
        setAccessibleName(text);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    }

    QSize sizeHint() const override
    {
        return QSize(24, 16);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        // A label with a pixmap would keep the color of the old theme
        QPainter painter(this);
        painter.setOpacity(0.65);
        QIcon::fromTheme(QStringLiteral("object-locked")).paint(&painter, QRect((width() - 16) / 2, (height() - 16) / 2, 16, 16));
    }
};
