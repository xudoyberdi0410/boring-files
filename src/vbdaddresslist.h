/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include "vbdmenus.h"

#include <KCompletionBox>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KProtocolInfo>
#include <KProtocolManager>
#include <KSharedConfig>
#include <KUrlComboBox>
#include <KUrlNavigator>

#include <QDir>
#include <QIcon>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QStyleOption>
#include <QStyledItemDelegate>

/**
 * VBD: the list below the address field.
 *
 * It replaces three controls of KUrlNavigator: the button with the schemes, the arrow with the history and the list with the
 * completions. As long as the user has not typed anything, it has recent folders and common servers. When the field is empty,
 * it has all kinds of addresses. While the user types, KLineEdit fills it with the folders that match.
 */
class VbdAddressList : public KCompletionBox
{
public:
    /** How an address is shown. */
    struct Row {
        QString label;
        QString detail;
        QString icon; // without "vbd-place-"
        QString section; // the title above the row, only for the first row of a section
    };

    explicit VbdAddressList(KUrlNavigator *navigator)
        : KCompletionBox(navigator->editor()->lineEdit())
        , m_navigator(navigator)
    {
        setObjectName(QStringLiteral("vbd address list"));
        setItemDelegate(new Delegate(this));
        setUniformItemSizes(false);
        setMouseTracking(true);
        // It looks like a menu. event() paints the panel, and the rows are transparent
        setAttribute(Qt::WA_TranslucentBackground);
        setFrameShape(QFrame::NoFrame);
        setViewportMargins(0, Pad - 1, 0, Pad - 1); // the highlight is a pixel shorter than its row
        viewport()->setAutoFillBackground(false);
        setTabHandling(true);
        setVerticalScrollMode(ScrollPerPixel);
        for (auto signal : {&QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved}) {
            connect(model(), signal, this, &VbdAddressList::fit);
        }
        connect(model(), &QAbstractItemModel::modelReset, this, &VbdAddressList::fit);
    }

    /** Opens the list for a field in which the user has not typed yet, or which is empty. */
    void showStart()
    {
        const bool empty = m_navigator->editor()->lineEdit()->text().isEmpty();
        clearRows();
        addRecent(empty ? 4 : 6);
        addServers(empty);
        if (empty) {
            addOther();
        }
        setCurrentRow(-1);
        popup();
        scrollToTop();
    }

    /** Whether the list has the rows from showStart() and not completions. */
    bool isStart() const
    {
        return !m_rows.isEmpty();
    }

    void clearRows()
    {
        const QSignalBlocker blocker(this);
        m_rows.clear();
        clear();
    }

    /** Adds an address that was opened from the field to the recent ones. */
    static void remember(const QUrl &url)
    {
        if (!isPlace(url)) {
            return;
        }
        QStringList list = saved().readEntry("Recent", QStringList());
        const QString text = addressOf(url);
        list.removeAll(text);
        list.prepend(text);
        saved().writeEntry("Recent", list.mid(0, 10));
    }

    static QString addressOf(QUrl url)
    {
        url = url.adjusted(QUrl::RemovePassword | QUrl::StripTrailingSlash);
        return url.isLocalFile() ? url.toLocalFile() : url.toDisplayString();
    }

protected:
    QPoint globalPositionHint() const override
    {
        return m_navigator->mapToGlobal(QPoint(0, m_navigator->height() + 2));
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::Paint) {
            QPainter painter(this);
            QStyleOption option;
            option.initFrom(this);
            style()->drawPrimitive(QStyle::PE_PanelMenu, &option, &painter, this);
            return true;
        }
        return KCompletionBox::event(event);
    }

    void showEvent(QShowEvent *event) override
    {
        fit();
        KCompletionBox::showEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (!onHeader(event->pos())) {
            KCompletionBox::mousePressEvent(event);
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!onHeader(event->pos())) {
            KCompletionBox::mouseReleaseEvent(event);
        }
    }

    bool eventFilter(QObject *object, QEvent *event) override
    {
        auto *widget = qobject_cast<QWidget *>(object);
        if (widget && widget != this && !isAncestorOf(widget)) {
            // KCompletionBox closes with a click anywhere else, but keeps that click for itself. Let it do its work too
            if (event->type() == QEvent::MouseButtonPress) {
                if (widget != parentWidget()) {
                    hide();
                }
                return false;
            }
            if (event->type() == QEvent::KeyPress && widget == m_navigator->editor()) {
                const int key = static_cast<QKeyEvent *>(event)->key();
                if (key == Qt::Key_Escape) {
                    return false; // DolphinUrlNavigator handles it
                }
                if ((key == Qt::Key_Return || key == Qt::Key_Enter) && currentItem() && currentItem()->text().endsWith(QLatin1String("://"))) {
                    hide(); // the field has the kind of the server now, and the user can type its name
                    return true;
                }
            }
        }
        return KCompletionBox::eventFilter(object, event);
    }

private:
    static constexpr int RowHeight = 32, HeaderHeight = 28, Pad = 4;

    class Delegate : public QStyledItemDelegate
    {
    public:
        explicit Delegate(VbdAddressList *list)
            : QStyledItemDelegate(list)
            , m_list(list)
        {
        }

        QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override
        {
            return QSize(0, RowHeight + (m_list->hasHeader(index) ? HeaderHeight : 0));
        }

        void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
        {
            const Row row = m_list->rowFor(index);
            const QColor text = m_list->palette().color(QPalette::Active, QPalette::Text);
            const auto faded = [&text](qreal alpha) {
                QColor color = text;
                color.setAlphaF(alpha);
                return color;
            };
            const auto flip = [&option](const QRect &rect) {
                return QStyle::visualRect(option.direction, option.rect, rect);
            };
            const int left = Qt::AlignVCenter | Qt::AlignAbsolute | (option.direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft);

            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            QRect line = option.rect;
            if (!row.section.isEmpty()) {
                QFont font = option.font;
                font.setPixelSize(11);
                font.setWeight(QFont::DemiBold);
                painter->setFont(font);
                painter->setPen(faded(0.5));
                painter->drawText(flip(QRect(line.left() + Pad + 10, line.top() + 4, line.width() - 2 * Pad - 20, HeaderHeight - 4)), left, row.section);
                line.setTop(line.top() + HeaderHeight);
            }

            const QRect plate = line.adjusted(Pad, 1, -Pad, -1);
            const bool hover = m_list->viewport()->underMouse() && line.contains(m_list->viewport()->mapFromGlobal(QCursor::pos()));
            if (hover || (option.state & QStyle::State_Selected)) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(faded(option.state & QStyle::State_Selected ? 0.1 : 0.05));
                painter->drawRoundedRect(plate, 6, 6);
            }

            const QRect iconRect(plate.left() + 10, plate.center().y() - 7, 16, 16);
            const QIcon icon = QIcon::fromTheme(QLatin1String("vbd-place-") + row.icon);
            if (icon.isNull()) {
                QIcon::fromTheme(QStringLiteral("folder")).paint(painter, flip(iconRect));
            } else {
                painter->drawPixmap(flip(iconRect), VbdMenu::tintedIcon(icon, iconRect.size(), painter->device()->devicePixelRatio(), faded(0.75)));
            }

            painter->setFont(option.font);
            const QFontMetrics metrics(option.font);
            QRect label(iconRect.right() + 11, plate.top(), 0, plate.height());
            label.setRight(plate.right() - 10);
            const QString name = metrics.elidedText(row.label, Qt::ElideMiddle, label.width());
            painter->setPen(text);
            painter->drawText(flip(label), left, name);
            label.setLeft(label.left() + metrics.horizontalAdvance(name) + 10);
            if (!row.detail.isEmpty() && label.width() > 40) {
                painter->setPen(faded(0.5));
                painter->drawText(flip(label), left, metrics.elidedText(row.detail, Qt::ElideMiddle, label.width()));
            }
            painter->restore();
        }

    private:
        VbdAddressList *m_list;
    };

    static KConfigGroup saved()
    {
        return KSharedConfig::openStateConfig()->group(QStringLiteral("AddressBar"));
    }

    /** Whether \a url can be opened again. The results of a search cannot. */
    static bool isPlace(const QUrl &url)
    {
        return url.isValid() && !url.isEmpty() && !url.scheme().contains(QLatin1String("search"));
    }

    bool hasHeader(const QModelIndex &index) const
    {
        const auto row = m_rows.constFind(index.data().toString());
        return row != m_rows.constEnd() && !row->section.isEmpty();
    }

    /** Whether \a pos is on the title of a section, where a click does nothing. */
    bool onHeader(const QPoint &pos) const
    {
        const QModelIndex index = indexAt(pos);
        return index.isValid() && hasHeader(index) && pos.y() < visualRect(index).top() + HeaderHeight;
    }

    Row rowFor(const QModelIndex &index) const
    {
        const QString text = index.data().toString();
        const auto row = m_rows.constFind(text);
        return row != m_rows.constEnd() ? *row : folderRow(text);
    }

    /** The row of a folder. For example, "/home/me/Documents/" is shown as "Documents". */
    static Row folderRow(const QString &text)
    {
        const QString path = text.endsWith(QLatin1Char('/')) ? text.chopped(1) : text;
        const QString name = path.section(QLatin1Char('/'), -1);
        return {name.isEmpty() ? text : name, {}, QStringLiteral("folder"), {}};
    }

    /** Adds a row, unless the list has \a text already. The first row that is added gets \a section as its title. */
    void add(const QString &text, Row row, QString &section)
    {
        if (m_rows.contains(text)) {
            return;
        }
        row.section = std::exchange(section, QString());
        m_rows.insert(text, row); // before addItem(), which asks for the height of the row
        addItem(text);
    }

    void addRecent(int max)
    {
        QStringList list;
        for (int i = 0; i < m_navigator->historySize(); ++i) {
            if (const QUrl url = m_navigator->locationUrl(i); isPlace(url)) {
                list << addressOf(url);
            }
        }
        list << saved().readEntry("Recent", QStringList());
        list.removeDuplicates();
        list.removeAll(addressOf(m_navigator->locationUrl()));

        QString section = i18nc("@title:group addresses opened before", "Recent");
        const QString home = QDir::homePath();
        for (const QString &text : std::as_const(list)) {
            if (max-- == 0) {
                break;
            }
            Row row = folderRow(text);
            if (text == home) {
                row = {i18nc("@item the home folder", "Home"), {}, QStringLiteral("home"), {}};
            } else if (text.startsWith(QLatin1Char('/'))) {
                const QString parent = text.section(QLatin1Char('/'), 0, -2);
                row.detail = parent == home || parent.startsWith(home + QLatin1Char('/')) ? QLatin1Char('~') + parent.mid(home.size())
                    : text == QLatin1String("/")                                          ? QString()
                    : parent.isEmpty()                                                    ? QStringLiteral("/")
                                                                                          : parent;
            } else {
                row = {text, {}, text.startsWith(QLatin1String("trash:")) ? QStringLiteral("trash") : QStringLiteral("network"), {}};
            }
            add(text, row, section);
        }
    }

    /** The kinds of servers. Without \a all only the common ones. */
    void addServers(bool all)
    {
        QString section = i18nc("@title:group kinds of servers", "Connect to");
        const auto server = [&](const char *scheme, const QString &label) {
            if (KProtocolInfo::isKnownProtocol(QLatin1String(scheme))) {
                const QString text = QLatin1String(scheme) + QLatin1String("://");
                add(text, {label, text, QStringLiteral("network"), {}}, section);
            }
        };
        server("smb", i18nc("@item kind of server", "Windows share"));
        server("sftp", i18nc("@item kind of server", "SSH server"));
        server("ftp", i18nc("@item kind of server", "FTP server"));
        server("webdav", i18nc("@item kind of server", "WebDAV"));
        if (all) {
            server("nfs", i18nc("@item kind of server", "NFS"));
            server("fish", i18nc("@item kind of server", "SSH without SFTP"));
        }
    }

    /** Special folders and all other schemes that KUrlNavigator would show in its menu. */
    void addOther()
    {
        QString section = i18nc("@title:group addresses of special folders", "Other places");
        add(QStringLiteral("/"), {i18nc("@item the root folder", "File system"), QStringLiteral("/"), QStringLiteral("drive"), {}}, section);
        const auto place = [&](const char *scheme, const QString &label, const char *icon) {
            if (KProtocolInfo::isKnownProtocol(QLatin1String(scheme))) {
                const QString text = QLatin1String(scheme) + QLatin1String(":/");
                add(text, {label, text, QLatin1String(icon), {}}, section);
            }
        };
        place("trash", i18nc("@item", "Trash"), "trash");
        place("desktop", i18nc("@item", "Desktop"), "desktop");
        place("fonts", i18nc("@item", "Fonts"), "documents");
        place("programs", i18nc("@item", "Programs"), "folder");

        QStringList schemes = KProtocolInfo::protocols();
        schemes.sort();
        for (const QString &scheme : std::as_const(schemes)) {
            QUrl url;
            url.setScheme(scheme);
            if (scheme == QLatin1String("file") || !KProtocolManager::supportsListing(url)) {
                continue;
            }
            const bool local = KProtocolInfo::protocolClass(scheme) == QLatin1String(":local");
            const QString text = scheme + (local ? QLatin1String(":/") : QLatin1String("://"));
            add(text, {text, {}, local ? QStringLiteral("folder") : QStringLiteral("network"), {}}, section);
        }
    }

    /**
     * Sets a fixed size that fits the rows. KCompletionBox would compute a wrong one, because it expects that all rows have the
     * same height and that the list is as wide as the field.
     */
    void fit()
    {
        int height = 0;
        for (int row = 0; row < count(); ++row) {
            height += sizeHintForRow(row);
        }
        const QSize size(qMax(m_navigator->width(), 340), qMin(height, 14 * RowHeight) + 2 * (Pad - 1));
        if (height > 0 && size != this->size()) {
            setFixedSize(size);
        }
    }

    KUrlNavigator *m_navigator;
    QHash<QString, Row> m_rows; // by the text of the item. Completions are not in it
};
