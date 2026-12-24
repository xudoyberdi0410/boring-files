/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdicondialog.h"

#include "vbdsettingsrows.h"

#include <KIconLoader>
#include <KIconTheme>
#include <KLocalizedString>
#include <KWindowConfig>

#include <QAbstractListModel>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QListView>
#include <QScrollBar>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QToolTip>
#include <QtConcurrentRun>

using namespace VbdSettings;

namespace
{
constexpr int CellWidth = 88, CellHeight = 88, IconSize = 32;
constexpr int GridWidth = 960;
constexpr int MaxRecent = 24;
constexpr int AllIcons = -2; // the same as VbdIconDialog::All, which is private
constexpr QLatin1String Symbolic("-symbolic");
enum Role {
    PathRole = Qt::UserRole,
    IconRole // what the caller of the window gets, see VbdIconModel::Item::icon()
};
/** The ids of the buttons that choose the kind of icons. */
enum Kind {
    AnyKind,
    Regular,
    OneColor
};

QString baseName(const QString &path)
{
    return QFileInfo(path).completeBaseName();
}

void sortByName(QStringList &paths)
{
    QList<std::pair<QString, QString>> sorted;
    sorted.reserve(paths.size());
    for (const QString &path : std::as_const(paths)) {
        sorted.emplace_back(baseName(path).toLower(), path);
    }
    std::sort(sorted.begin(), sorted.end());
    paths.clear();
    for (const auto &[name, path] : std::as_const(sorted)) {
        paths << path;
    }
}

/** What the thread needs to read the icons. */
using Themes = std::vector<std::shared_ptr<const KIconTheme>>;
/** The paths of the icons for each page. */
using Pages = QHash<int, QStringList>;

/** The current icon theme and the ones it inherits from, in the order in which KIconLoader looks through them. */
Themes usedThemes()
{
    Themes result;
    QStringList known;
    const std::function<void(const QString &)> add = [&](const QString &name) {
        if (name.isEmpty() || known.contains(name)) {
            return;
        }
        known << name;
        const auto theme = std::make_shared<const KIconTheme>(name, QCoreApplication::applicationName());
        if (!theme->isValid()) {
            return;
        }
        result.push_back(theme);
        const auto inherited = theme->inherits();
        for (const QString &parent : inherited) {
            if (parent != QLatin1String("hicolor")) {
                add(parent);
            }
        }
    };
    if (const KIconTheme *theme = KIconLoader::global()->theme()) {
        add(theme->internalName());
    }
    add(QIcon::fallbackThemeName());
    add(QStringLiteral("hicolor"));
    return result;
}

/**
 * Finds the icons of all pages.
 *
 * This runs in a thread because it can take long. KIconLoader could do the same, but only in the main thread, and the
 * program would not react for some seconds.
 */
Pages readThemes(const Themes &themes)
{
    Pages pages;
    // Returns the path of each icon by its name. The first theme that has the icon wins
    const auto read = [&themes](KIconLoader::Context context) {
        QHash<QString, QString> found;
        for (const auto &theme : themes) {
            const auto paths = theme->queryIconsByContext(IconSize, context);
            for (const QString &path : paths) {
                const QString name = baseName(path);
                if (!found.contains(name)) {
                    found.insert(name, path);
                }
            }
        }
        return found;
    };
    const QHash<QString, QString> used = read(KIconLoader::Any);
    pages[AllIcons] = used.values();
    for (const auto context : {KIconLoader::MimeType,
                               KIconLoader::Device,
                               KIconLoader::Application,
                               KIconLoader::Action,
                               KIconLoader::Category,
                               KIconLoader::StatusIcon,
                               KIconLoader::Emblem,
                               KIconLoader::Emote,
                               KIconLoader::Place}) {
        QStringList names = read(context).keys();
        if (context == KIconLoader::Place) {
            // Some themes have all their icons in this context. Leave out those that belong to another page in the themes
            // they inherit from
            QSet<QString> elsewhere;
            for (const int other : {KIconLoader::MimeType, KIconLoader::Device, KIconLoader::Application}) {
                for (const QString &path : std::as_const(pages[other])) {
                    elsewhere << baseName(path);
                }
            }
            names.removeIf([&elsewhere](const QString &name) {
                return elsewhere.contains(name);
            });
        }
        // Show the icon that KDE really uses for this name, even if its theme has it in another context
        for (QString &name : names) {
            name = used.value(name);
        }
        pages[context] = names;
    }
    for (QStringList &paths : pages) {
        sortByName(paths);
    }
    return pages;
}

/** What readThemes() has found. It stays until the icons change. */
struct Cache {
    Themes themes;
    Pages pages;
};
Q_GLOBAL_STATIC(Cache, cache)
}

/** The icons of a page. There are thousands of them, so a picture is loaded only when it becomes visible. */
class VbdIconModel : public QAbstractListModel
{
public:
    using QAbstractListModel::QAbstractListModel;

    struct Item {
        QString name;
        QString path;
        bool isFile; // a picture from the disk and not an icon of the theme

        /** The name of an icon or the path of a picture. */
        QString icon() const
        {
            return isFile ? path : name;
        }
    };

    void setItems(const QList<Item> &items)
    {
        beginResetModel();
        m_items = items;
        m_wanted.clear();
        endResetModel();
    }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : m_items.size();
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        const Item &item = m_items.at(index.row());
        switch (role) {
        case Qt::DisplayRole:
        case Qt::AccessibleTextRole:
            return item.name;
        case Qt::ToolTipRole:
            return item.icon();
        case PathRole:
            return item.path;
        case IconRole:
            return item.icon();
        default:
            return {};
        }
    }

    int rowOf(const QString &icon) const
    {
        for (int i = 0; i < m_items.size(); ++i) {
            if (m_items.at(i).icon() == icon) {
                return i;
            }
        }
        return -1;
    }

    /** Returns a null picture while it is not loaded yet. The model sends dataChanged() when it is. */
    QPixmap picture(int row, qreal ratio)
    {
        const QString &path = m_items.at(row).path;
        if (ratio != m_ratio) {
            m_pictures.clear();
            m_ratio = ratio;
        }
        const auto found = m_pictures.constFind(path);
        if (found != m_pictures.constEnd()) {
            return *found;
        }
        if (!m_wanted.contains(row)) {
            if (m_wanted.isEmpty()) {
                QTimer::singleShot(0, this, &VbdIconModel::load);
            }
            m_wanted << row;
        }
        return {};
    }

    int loaded() const
    {
        return m_pictures.size();
    }

private:
    /** Loads what is wanted in small parts, so that the window can react in between. */
    void load()
    {
        QElapsedTimer time;
        time.start();
        while (!m_wanted.isEmpty() && time.elapsed() < 10 /* ms */) {
            const int row = m_wanted.takeLast(); // the last one is most likely still visible
            const QString path = m_items.at(row).path;
            QPixmap picture =
                KIconLoader::global()
                    ->loadScaledIcon(path, KIconLoader::Desktop, m_ratio, QSize(IconSize, IconSize), KIconLoader::DefaultState, {}, nullptr, true);
            picture.setDevicePixelRatio(m_ratio);
            m_pictures.insert(path, picture);
            Q_EMIT dataChanged(index(row), index(row));
        }
        if (m_wanted.size() > 200) {
            m_wanted.remove(0, m_wanted.size() - 200); // these are no longer visible. If they are, paint() asks for them again
        }
        if (!m_wanted.isEmpty()) {
            QTimer::singleShot(0, this, &VbdIconModel::load);
        }
    }

    QList<Item> m_items;
    QHash<QString, QPixmap> m_pictures;
    QList<int> m_wanted; // the rows whose pictures have to be loaded
    qreal m_ratio = 1;
};

namespace
{
/** The property of the view that says whether to show the focus. It is only shown to those who use the keyboard. */
constexpr char RingProperty[] = "_vbd_ring";

class IconDelegate : public QStyledItemDelegate
{
public:
    IconDelegate(QListView *view, VbdIconModel *model, const QString &current)
        : QStyledItemDelegate(view)
        , m_view(view)
        , m_model(model)
        , m_current(current)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return m_view->gridSize();
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect cell = option.rect.adjusted(2, 2, -2, -2);
        const bool current = !m_current.isEmpty() && index.data(IconRole) == m_current;
        const bool hover = option.state & QStyle::State_MouseOver;
        if (current || hover) {
            VbdMenu::plate(painter, cell, 6, VbdMenu::tint(m_view, current ? 0.11 : 0.06));
        }
        const QPixmap picture = m_model->picture(index.row(), m_view->devicePixelRatioF());
        if (!picture.isNull()) {
            const QSizeF size = picture.deviceIndependentSize();
            painter->drawPixmap(QPointF(cell.center().x() + 0.5 - size.width() / 2, cell.top() + 10 + (IconSize - size.height()) / 2), picture);
        }
        painter->setFont(pixelFont(m_view, 11));
        painter->setPen(VbdMenu::tint(m_view, current || hover ? 1 : 0.7));
        paintName(painter, QRect(cell.left() + 4, cell.top() + 10 + IconSize + 6, cell.width() - 8, 15), index.data().toString());
        if (current) {
            QPixmap mark = QIcon::fromTheme(QStringLiteral("dialog-ok")).pixmap(QSize(16, 16), m_view->devicePixelRatioF());
            QPainter ink(&mark);
            ink.setCompositionMode(QPainter::CompositionMode_SourceIn);
            ink.fillRect(mark.rect(), VbdMenu::styleColor("BorderFocus", m_view->palette().color(QPalette::Link)));
            ink.end();
            painter->drawPixmap(QStyle::visualRect(option.direction, cell, QRect(cell.right() - 19, cell.top() + 4, 16, 16)).topLeft(), mark);
        }
        if (m_view->property(RingProperty).toBool() && m_view->hasFocus() && index == m_view->currentIndex()) {
            VbdMenu::plate(painter, cell, 6, Qt::transparent, VbdMenu::styleColor("BorderFocus", m_view->palette().color(QPalette::Highlight)), 2);
        }
        painter->restore();
    }

private:
    /**
     * Paints \a name in two lines, the first one at \a line. Only the second line is shortened, in the middle: many names are
     * long and differ only at the end.
     */
    static void paintName(QPainter *painter, QRect line, const QString &name)
    {
        QTextLayout text(name, painter->font());
        QTextOption wrap(Qt::AlignHCenter);
        wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        text.setTextOption(wrap);
        text.beginLayout();
        QTextLine first = text.createLine();
        first.setLineWidth(line.width());
        const int length = first.textLength();
        text.endLayout();
        painter->drawText(line, Qt::AlignCenter, name.left(length));
        if (length < name.size()) {
            line.translate(0, 14);
            painter->drawText(line, Qt::AlignCenter, painter->fontMetrics().elidedText(name.mid(length), Qt::ElideMiddle, line.width()));
        }
    }

    QListView *m_view;
    VbdIconModel *m_model;
    const QString m_current;
};

/** Where the size of the window and the recent icons are saved. */
KConfigGroup state()
{
    return KConfigGroup(KSharedConfig::openStateConfig(), QStringLiteral("IconWindow"));
}
}

void VbdIconDialog::choose(QWidget *parent, const QString &current, std::function<void(const QString &)> done)
{
    choose(parent, current, std::move(done), nullptr);
}

void VbdIconDialog::choose(QWidget *parent, const QString &current, std::function<void(const QString &)> done, std::function<void()> reset)
{
    auto *dialog = new VbdIconDialog(parent, current, std::move(done), std::move(reset));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

VbdIconDialog::VbdIconDialog(QWidget *parent, const QString &current, std::function<void(const QString &)> done, std::function<void()> reset)
    : QDialog(parent)
    , m_current(current)
    , m_done(std::move(done))
    , m_recent(state().readEntry("Recent", QStringList()))
    , m_nav(new QButtonGroup(this))
    , m_model(new VbdIconModel(this))
{
    setWindowTitle(markedTitle(i18nc("@title:window", "Choose an Icon")));
    if (QFileInfo(m_current).isAbsolute()) {
        m_recent.removeAll(m_current);
        m_recent.prepend(m_current); // no other page shows a picture from the disk
    }
    m_recent.removeIf([](const QString &icon) {
        return QFileInfo(icon).isAbsolute() && !QFileInfo::exists(icon);
    });

    KIconLoader::global()->iconPath(QStringLiteral("folder"), -IconSize, true); // KIconLoader loads the themes at the first question
    auto *layout = bareLayout<QVBoxLayout>(this);
    addHeader(layout);
    auto *body = new QHBoxLayout;
    body->setContentsMargins(8, 0, 8, 8);
    body->setSpacing(8);
    addSidebar(body, reset);
    addIcons(body);
    layout->addLayout(body, 1);

    connect(m_nav, &QButtonGroup::idClicked, this, &VbdIconDialog::showPage);
    connect(m_kinds->group(), &QButtonGroup::idClicked, this, &VbdIconDialog::fill);
    connect(m_search, &QLineEdit::textChanged, this, &VbdIconDialog::fill);
    connect(m_view, &QAbstractItemView::clicked, this, [this](const QModelIndex &index) {
        take(index.data(IconRole).toString());
    });

    setMinimumSize(520, 420);
    resize(820, 620);
    create();
    KWindowConfig::restoreWindowSize(windowHandle(), state());
    resize(windowHandle()->size());
    m_search->setFocus();
    readIcons();
}

void VbdIconDialog::addHeader(QVBoxLayout *layout)
{
    auto *header = new Header(this);
    header->setFixedHeight(46);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(8, 0, 6, 0);
    headerLayout->setSpacing(0);
    m_search = createSearchField(i18nc("@info:placeholder", "Search icons"), header);
    m_search->setFixedWidth(SidebarWidth);
    m_search->installEventFilter(this);
    headerLayout->addWidget(m_search);
    headerLayout->addSpacing(20);
    m_title = new QLabel(header);
    m_title->setFont(pixelFont(this, 15, QFont::DemiBold));
    headerLayout->addWidget(m_title, 1);
    addCloseButton(headerLayout, this, &QWidget::close);
    layout->addWidget(header);
}

/** The list of pages and the buttons below it. */
void VbdIconDialog::addSidebar(QHBoxLayout *body, const std::function<void()> &reset)
{
    auto *card = new Card(this);
    card->setFixedWidth(SidebarWidth);
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(4, 4, 4, 4);
    cardLayout->setSpacing(0);
    const auto addPage = [&](int id, const QString &title, const char *icon) {
        auto *button = new NavButton(title, QLatin1String(icon), card);
        m_nav->addButton(button);
        m_nav->setId(button, id);
        cardLayout->addWidget(button);
    };
    if (!m_recent.isEmpty()) {
        addPage(Recent, i18nc("@title:group of icons", "Recent"), "document-open-recent");
    }
    addPage(All, i18nc("@title:group of icons", "All icons"), "view-list-icons");
    const struct {
        KIconLoader::Context context;
        QString title;
        const char *icon;
    } contexts[]{{KIconLoader::Place, i18nc("@title:group of icons", "Folders & places"), "vbd-place-folder"},
                 {KIconLoader::MimeType, i18nc("@title:group of icons", "File types"), "vbd-place-documents"},
                 {KIconLoader::Application, i18nc("@title:group of icons", "Programs"), "window-new"},
                 {KIconLoader::Action, i18nc("@title:group of icons", "Actions"), "document-edit"},
                 {KIconLoader::Device, i18nc("@title:group of icons", "Devices"), "vbd-place-drive"},
                 {KIconLoader::Category, i18nc("@title:group of icons", "Categories"), "tag"},
                 {KIconLoader::StatusIcon, i18nc("@title:group of icons", "Status"), "help-about"},
                 {KIconLoader::Emblem, i18nc("@title:group of icons", "Badges"), "favorite"},
                 {KIconLoader::Emote, i18nc("@title:group of icons", "Faces"), "help-donate"}};
    for (const auto &context : contexts) {
        if (KIconLoader::global()->hasContext(context.context)) {
            addPage(context.context, context.title, context.icon);
        }
    }
    if (!paths(Other).isEmpty()) {
        addPage(Other, i18nc("@title:group of icons", "Other"), "view-more-horizontal-symbolic");
    }
    cardLayout->addStretch(1);
    if (reset) {
        auto *usual = new FootButton(i18nc("@action:button", "Usual icon"), card);
        usual->setToolTip(i18nc("@info:tooltip", "Take the chosen icon away"));
        connect(usual, &QAbstractButton::clicked, this, [this, reset] {
            m_taken = true;
            reset();
            accept();
        });
        cardLayout->addWidget(usual);
        cardLayout->addSpacing(4);
    }
    auto *browseButton = new FootButton(i18nc("@action:button choose a file", "Browse…"), card);
    browseButton->setToolTip(i18nc("@info:tooltip", "Take a picture from the disk"));
    connect(browseButton, &QAbstractButton::clicked, this, &VbdIconDialog::browse);
    cardLayout->addWidget(browseButton);
    body->addWidget(card);
}

/** The icons of the current page and the choice of their kind above them. */
void VbdIconDialog::addIcons(QHBoxLayout *body)
{
    auto *content = new QWidget(this);
    content->setMaximumWidth(GridWidth);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(8, 0, 0, 0);
    contentLayout->setSpacing(6);
    auto *top = new QHBoxLayout;
    top->setContentsMargins(4, 0, 4, 0);
    auto *hint = new Caption(i18nc("@info", "Click an icon to use it"), 12, content);
    top->addWidget(hint, 1);
    m_kinds =
        new Segments({i18nc("@option kind of icons", "All"), i18nc("@option kind of icons", "Regular"), i18nc("@option kind of icons", "One color")}, content);
    m_kinds->group()->button(AnyKind)->setChecked(true);
    m_kinds->setAccessibleName(i18nc("@label", "Kind of icons"));
    QSizePolicy policy = m_kinds->sizePolicy();
    policy.setRetainSizeWhenHidden(true); // or the icons would move up when it is hidden
    policy.setHorizontalPolicy(QSizePolicy::Fixed);
    m_kinds->setSizePolicy(policy);
    top->addWidget(m_kinds);
    contentLayout->addLayout(top);
    auto *nothing = new Caption(i18nc("@info", "Nothing found. Try another word."), 13, content);
    nothing->setContentsMargins(4, 8, 12, 8);
    nothing->hide();
    m_nothing = nothing;
    contentLayout->addWidget(nothing);
    m_view = new QListView(content);
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->viewport()->setAutoFillBackground(false);
    m_view->setViewMode(QListView::IconMode);
    m_view->setMovement(QListView::Static);
    m_view->setResizeMode(QListView::Adjust);
    m_view->setUniformItemSizes(true);
    m_view->setGridSize(QSize(CellWidth, CellHeight));
    m_view->setSelectionMode(QAbstractItemView::SingleSelection);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn); // so that the cells are equally wide on every page
    m_view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_view->setMouseTracking(true);
    m_view->setAccessibleName(i18nc("@label", "Icons"));
    m_view->setItemDelegate(new IconDelegate(m_view, m_model, m_current));
    m_view->setModel(m_model);
    m_view->installEventFilter(this);
    m_view->viewport()->installEventFilter(this);
    contentLayout->addWidget(m_view, 1);
    body->addWidget(content, 1000);
    body->addStretch(1); // takes the rest of a wide window
}

void VbdIconDialog::readIcons()
{
    if (!cache->pages.isEmpty()) {
        showFirst();
        return;
    }
    if (m_recent.contains(m_current)) {
        showPage(Recent); // this page does not need the themes
    }
    connect(KIconLoader::global(), &KIconLoader::iconChanged, qApp, [] {
        cache->pages.clear();
    });
    cache->themes = usedThemes();
    QtConcurrent::run(readThemes, cache->themes).then(this, [this](const Pages &pages) {
        cache->pages = pages;
        m_paths.clear();
        const bool untouched = m_nav->checkedId() == -1 && m_search->text().isEmpty();
        if (untouched) {
            showFirst();
        } else {
            fill();
        }
    });
}

void VbdIconDialog::showFirst()
{
    int first = m_recent.contains(m_current) ? Recent : All;
    const auto pages = m_nav->buttons();
    for (QAbstractButton *button : pages) {
        const int page = m_nav->id(button);
        if (first == All && !m_current.isEmpty() && page >= 0) {
            const QStringList &icons = paths(page);
            if (std::any_of(icons.cbegin(), icons.cend(), [this](const QString &path) {
                    return baseName(path) == m_current;
                })) {
                first = page;
            }
        }
    }
    showPage(first);
}

VbdIconDialog::~VbdIconDialog()
{
    KConfigGroup group = state();
    KWindowConfig::saveWindowSize(windowHandle(), group);
}

const QStringList &VbdIconDialog::paths(int page)
{
    const auto known = m_paths.constFind(page);
    if (known != m_paths.constEnd()) {
        return *known;
    }
    QStringList result;
    if (page == Recent) {
        for (const QString &icon : std::as_const(m_recent)) {
            const QString path = QFileInfo(icon).isAbsolute() ? icon : KIconLoader::global()->iconPath(icon, -IconSize, true);
            if (!path.isEmpty()) {
                result << path;
            }
        }
    } else if (page == Other) {
        // Some programs put their pictures beside the themes, and these have no context
        const auto places = KIconLoader::global()->searchPaths();
        for (const QString &place : places) {
            const auto dirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, place, QStandardPaths::LocateDirectory);
            for (const QString &dir : dirs) {
                const auto files = QDir(dir).entryList({QStringLiteral("*.png")}, QDir::Files);
                for (const QString &file : files) {
                    result << dir + QLatin1Char('/') + file;
                }
            }
        }
        sortByName(result);
    } else {
        return *m_paths.insert(page, cache->pages.value(page));
    }
    return *m_paths.insert(page, result);
}

void VbdIconDialog::showPage(int page)
{
    m_page = page;
    m_nav->button(page)->setChecked(true);
    if (m_search->text().isEmpty()) {
        fill();
    } else {
        m_search->clear();
    }
}

void VbdIconDialog::fill()
{
    const QStringList words = m_search->text().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<VbdIconModel::Item> items;
    QList<VbdIconModel::Item> bestItems; // their names begin with the first word, so they come first
    bool regular = false, oneColor = false;
    const int kind = m_kinds->group()->checkedId();
    const auto collect = [&](int page) {
        for (const QString &path : paths(page)) {
            const bool isFile = page == Other || (page == Recent && m_recent.contains(path));
            const VbdIconModel::Item item{baseName(path), path, isFile};
            if (!std::all_of(words.cbegin(), words.cend(), [&item](const QString &word) {
                    return item.name.contains(word, Qt::CaseInsensitive);
                })) {
                continue;
            }
            const bool symbolic = item.name.endsWith(Symbolic);
            (symbolic ? oneColor : regular) = true;
            if ((kind == Regular && symbolic) || (kind == OneColor && !symbolic)) {
                continue;
            }
            (!words.isEmpty() && item.name.startsWith(words.first(), Qt::CaseInsensitive) ? bestItems : items) << item;
        }
    };
    if (words.isEmpty()) {
        collect(m_page);
        m_title->setText(m_nav->button(m_page)->text());
    } else {
        collect(All);
        collect(Other);
        m_title->setText(i18nc("@title", "Search"));
    }
    if (regular != oneColor && bestItems.isEmpty() && items.isEmpty()) {
        // All icons here are of the kind that is not chosen. The buttons for the kind will be hidden, so the user could not
        // find out why there are no icons
        m_kinds->group()->button(AnyKind)->setChecked(true);
        fill();
        return;
    }
    m_kinds->setVisible(regular && oneColor);
    // During a search no page is marked. A click on the last one leads back to it
    m_nav->setExclusive(false);
    m_nav->button(m_page)->setChecked(words.isEmpty());
    m_nav->setExclusive(true);
    m_model->setItems(bestItems + items);
    m_nothing->setVisible(m_model->rowCount() == 0 && !cache->pages.isEmpty()); // without the pages the icons are still being read
    const int row = words.isEmpty() ? m_model->rowOf(m_current) : -1;
    if (row >= 0) {
        m_view->setCurrentIndex(m_model->index(row));
        m_view->doItemsLayout();
        m_view->scrollTo(m_model->index(row), QAbstractItemView::PositionAtCenter);
    } else {
        m_view->scrollToTop();
    }
}

void VbdIconDialog::take(const QString &icon)
{
    if (icon.isEmpty() || std::exchange(m_taken, true)) {
        return;
    }
    QStringList recent = state().readEntry("Recent", QStringList());
    recent.removeAll(icon);
    recent.prepend(icon);
    KConfigGroup group = state();
    group.writeEntry("Recent", recent.mid(0, MaxRecent));
    if (m_done) {
        m_done(icon);
    }
    accept();
}

void VbdIconDialog::browse()
{
    const QString start =
        QFileInfo(m_current).isAbsolute() ? QFileInfo(m_current).absolutePath() : QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    auto *files = new QFileDialog(this,
                                  i18nc("@title:window", "Choose a Picture"),
                                  start,
                                  i18nc("@item:inlistbox", "Pictures") + QStringLiteral(" (*.png *.svg *.svgz *.xpm *.ico)"));
    files->setAttribute(Qt::WA_DeleteOnClose);
    files->setFileMode(QFileDialog::ExistingFile);
    connect(files, &QFileDialog::fileSelected, this, &VbdIconDialog::take);
    files->open();
}

void VbdIconDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Find)) {
        m_search->setFocus(Qt::ShortcutFocusReason);
        m_search->selectAll();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        return; // or QDialog would click some button
    }
    QDialog::keyPressEvent(event);
}

bool VbdIconDialog::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_view->viewport() && event->type() == QEvent::Resize) {
        fitCells();
    } else if (object == m_view && event->type() == QEvent::FocusIn) {
        const auto reason = static_cast<QFocusEvent *>(event)->reason();
        m_view->setProperty(RingProperty, reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason);
        if (!m_view->currentIndex().isValid() && m_model->rowCount()) {
            m_view->setCurrentIndex(m_model->index(0));
        }
        m_view->viewport()->update();
    } else if (event->type() == QEvent::KeyPress && (object == m_view || object == m_search)) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
        if (object == m_view) {
            m_view->setProperty(RingProperty, true);
            if (enter || key == Qt::Key_Space) {
                take(m_view->currentIndex().data(IconRole).toString());
                return true;
            }
        } else if (key == Qt::Key_Escape && !m_search->text().isEmpty()) {
            m_search->clear();
            return true;
        } else if (key == Qt::Key_Down) {
            m_view->setFocus(Qt::TabFocusReason);
            return true;
        } else if (enter) {
            if (!m_search->text().isEmpty()) {
                take(m_model->index(0).data(IconRole).toString());
            }
            return true;
        }
    }
    return QDialog::eventFilter(object, event);
}

/** Makes the cells a little wider, so that they fill the whole width. */
void VbdIconDialog::fitCells()
{
    const int width = m_view->viewport()->width() - 1;
    const QSize cell(width / qMax(1, width / CellWidth), CellHeight);
    if (cell == m_view->gridSize()) {
        return;
    }
    // With another number of icons in a row they all move. Scroll so that the current icon, or the one that was at the top,
    // stays visible
    const QModelIndex current = m_view->currentIndex();
    const bool currentIsVisible = current.isValid() && m_view->viewport()->rect().intersects(m_view->visualRect(current));
    const QPersistentModelIndex keep = currentIsVisible ? current : m_view->indexAt(QPoint(m_view->viewport()->width() / 2, CellHeight / 2));
    m_view->setGridSize(cell);
    QTimer::singleShot(0, m_view, [this, keep, currentIsVisible] {
        if (keep.isValid()) {
            m_view->scrollTo(keep, currentIsVisible ? QAbstractItemView::PositionAtCenter : QAbstractItemView::PositionAtTop);
        }
    });
}

#include "moc_vbdicondialog.cpp"
