/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdopenwith.h"

#include "settings/vbdsettingsrows.h"
#include "settings/vbdwindowsize.h"

#include <KApplicationTrader>
#include <KAuthorized>
#include <KBuildSycocaProgressDialog>
#include <KDialogJobUiDelegate>
#include <KHistoryComboBox>
#include <KIO/CommandLauncherJob>
#include <KIO/DesktopExecParser>
#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenWith>
#include <KJobWidgets>
#include <KLocalizedString>
#include <KMessageBox>
#include <KShell>
#include <KSqueezedTextLabel>
#include <KUrlCompletion>
#include <KUrlRequester>

#include <QApplication>
#include <QCollator>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeDatabase>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStyledItemDelegate>

using namespace VbdSettings;

namespace
{
constexpr int AppHeight = 36, TitleHeight = 32; // of the rows in the list
constexpr int ColumnWidth = 640;
enum Role {
    AppRole = Qt::UserRole,
    NoteRole, // the text at the end of the row
    CommandRole // for the row that runs a command instead of an app
};

/** \a name may also be the path of a picture. */
QIcon appIcon(const QString &name)
{
    const QIcon icon = QDir::isAbsolutePath(name) ? QIcon(name) : QIcon::fromTheme(name);
    return icon.isNull() ? QIcon::fromTheme(QStringLiteral("application-x-executable")) : icon;
}

/** Paints the apps and the titles above them. The titles are the rows that cannot be selected. */
class AppDelegate : public QStyledItemDelegate
{
public:
    explicit AppDelegate(QListWidget *list)
        : QStyledItemDelegate(list)
        , m_list(list)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override
    {
        return QSize(80, index.flags() & Qt::ItemIsSelectable ? AppHeight : TitleHeight);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect row = option.rect;
        const auto flip = [&option](const QRect &rect) {
            return QStyle::visualRect(option.direction, option.rect, rect);
        };
        const Qt::Alignment leading = Qt::AlignVCenter | Qt::AlignAbsolute | (option.direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft);
        const Qt::Alignment trailing = Qt::AlignVCenter | Qt::AlignAbsolute | (option.direction == Qt::RightToLeft ? Qt::AlignLeft : Qt::AlignRight);
        if (!(index.flags() & Qt::ItemIsSelectable)) {
            painter->setFont(pixelFont(m_list, 12, QFont::DemiBold));
            painter->setPen(VbdMenu::tint(m_list, 0.6));
            painter->drawText(flip(row.adjusted(12, 4, -12, 0)), leading, index.data().toString());
            painter->restore();
            return;
        }
        const bool selected = option.state & QStyle::State_Selected;
        if (selected || option.state & QStyle::State_MouseOver) {
            VbdMenu::plate(painter, row, 6, VbdMenu::tint(m_list, selected ? 0.12 : 0.05));
        }
        appIcon(index.data(Qt::DecorationRole).toString()).paint(painter, flip(QRect(row.left() + 12, row.top() + (row.height() - 24) / 2, 24, 24)));

        const QRect line = row.adjusted(48, 0, -12, 0);
        const QString text = index.data().toString();
        const int width = qMin(option.fontMetrics.horizontalAdvance(text) + 1, line.width());
        painter->setPen(VbdMenu::tint(m_list, 1));
        painter->drawText(flip(QRect(line.left(), line.top(), width, line.height())), leading, option.fontMetrics.elidedText(text, Qt::ElideRight, width));
        const QRect rest = line.adjusted(width + 24, 0, 0, 0);
        if (rest.width() > 40) {
            const QFont small = pixelFont(m_list, 12);
            painter->setFont(small);
            painter->setPen(VbdMenu::tint(m_list, 0.6));
            painter->drawText(flip(rest), trailing, QFontMetrics(small).elidedText(index.data(NoteRole).toString(), Qt::ElideRight, rest.width()));
        }
        if (selected && option.state & QStyle::State_HasFocus && option.state & QStyle::State_KeyboardFocusChange) {
            VbdMenu::plate(painter, row, 6, Qt::transparent, VbdMenu::styleColor("BorderFocus", m_list->palette().color(QPalette::Highlight)), 2);
        }
        painter->restore();
    }

private:
    QListWidget *m_list;
};

/** How well \a app fits the search. 0 is the best, 3 the worst, and -1 means that it does not fit. */
int rank(const KService::Ptr &app, const QString &words)
{
    const QString name = app->name();
    if (name.startsWith(words, Qt::CaseInsensitive)) {
        return 0;
    }
    if (name.contains(QLatin1Char(' ') + words, Qt::CaseInsensitive)) {
        return 1;
    }
    if (name.contains(words, Qt::CaseInsensitive)) {
        return 2;
    }
    const QStringList more = QStringList{app->genericName(), app->untranslatedName(), app->untranslatedGenericName(), app->desktopEntryName(), app->comment()}
        + app->keywords() + app->categories();
    for (const QString &text : more) {
        if (text.contains(words, Qt::CaseInsensitive)) {
            return 3;
        }
    }
    return KIO::DesktopExecParser::executableName(app->exec()).contains(words, Qt::CaseInsensitive) ? 3 : -1;
}

/**
 * Creates a type for files with \a extension and returns its name, or an empty name and an \a error.
 *
 * All files of an unknown type share one type. If an app was chosen for that one, it would open all of them. KIO has the same
 * code, but not in its public headers. The file is the same as the one that KIO and GLib write.
 */
QString createType(const QString &extension, QString *error)
{
    const QString type = QStringLiteral("application/x-extension-") + extension;
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/mime/packages");
    const QString fileName = folder + QStringLiteral("/user-extension-") + extension + QStringLiteral(".xml");
    if (QFileInfo::exists(fileName)) {
        return type;
    }
    QSaveFile file(fileName);
    if (!QDir().mkpath(folder) || !file.open(QIODevice::WriteOnly)) {
        *error = i18nc("@info", "The choice could not be saved: %1", file.errorString());
        return {};
    }
    file.write(QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                              "<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n"
                              " <mime-type type=\"%1\">\n"
                              "  <comment>%2 document</comment>\n"
                              "  <glob pattern=\"*.%2\"/>\n"
                              " </mime-type>\n"
                              "</mime-info>\n")
                   .arg(type, extension)
                   .toUtf8());
    const QString update = QStandardPaths::findExecutable(QStringLiteral("update-mime-database"));
    if (!file.commit() || update.isEmpty() || QProcess::execute(update, {QFileInfo(folder).path()}) != 0) {
        QFile::remove(fileName);
        *error = i18nc("@info", "The choice could not be saved for “.%1” files.", extension);
        return {};
    }
    return type;
}

/** The text of the switch that saves the choice, for example "Always use it for this type: PNG image". */
QString rememberText(const QString &mimeType, const QString &extension)
{
    if (mimeType.isEmpty()) {
        return i18nc("@option:check %1 is a file name extension", "Always use it for “.%1” files", extension);
    }
    if (mimeType == QLatin1String("inode/directory")) {
        return i18nc("@option:check", "Always use it for folders");
    }
    const QLatin1String scheme("x-scheme-handler/");
    if (mimeType.startsWith(scheme)) {
        return i18nc("@option:check %1 is a protocol such as mailto", "Always use it for “%1” links", mimeType.mid(scheme.size()));
    }
    const QMimeType type = QMimeDatabase().mimeTypeForName(mimeType);
    return i18nc("@option:check %1 is a type of file, for example PNG image",
                 "Always use it for this type: %1",
                 type.comment().isEmpty() ? mimeType : type.comment());
}
}

VbdOpenWithDialog::VbdOpenWithDialog(const QList<QUrl> &urls, const QString &mimeType, QWidget *parent)
    : QDialog(parent)
    , m_mimeType(mimeType)
{
    setObjectName(QStringLiteral("openwith"));
    setModal(true);
    setWindowTitle(markedTitle(i18nc("@title:window", "Open With")));

    findType(urls);
    findApps();

    auto *layout = bareLayout<QVBoxLayout>(this);
    addHeader(layout, urls);
    auto *column = new QWidget(this);
    column->setMaximumWidth(ColumnWidth);
    auto *columnLayout = new QVBoxLayout(column);
    columnLayout->setContentsMargins(8, 0, 8, 12);
    columnLayout->setSpacing(8);
    addCentered(layout, column);

    m_search = createSearchField(i18nc("@info:placeholder", "Search apps"), column);
    m_search->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, &VbdOpenWithDialog::fill);
    columnLayout->addWidget(m_search);
    addList(columnLayout);
    addRows(columnLayout, urls.isEmpty());

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel, column);
    m_open = buttons->button(QDialogButtonBox::Open);
    m_open->setText(urls.isEmpty() ? i18nc("@action:button an app", "Choose") : i18nc("@action:button", "Open"));
    m_open->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &VbdOpenWithDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    columnLayout->addWidget(buttons);

    fill();
    m_search->setFocus();

    setMinimumSize(400, 480);
    resize(520, 640);
    create();
    restoreWindowSize(this, QStringLiteral("OpenWithWindow"));
}

/** Finds out the type of the files. It stays empty when they have different types or when it is not known. */
void VbdOpenWithDialog::findType(const QList<QUrl> &urls)
{
    if (m_mimeType.isEmpty()) {
        for (const QUrl &url : urls) {
            const QString type = QMimeDatabase().mimeTypeForUrl(url).name();
            if (!m_mimeType.isEmpty() && type != m_mimeType) {
                m_mimeType.clear();
                break;
            }
            m_mimeType = type;
        }
    }
    if (QMimeDatabase().mimeTypeForName(m_mimeType).isDefault()) {
        m_mimeType.clear();
        static const QRegularExpression simple(QStringLiteral("^[a-z0-9_+-]+$"));
        const QString extension = urls.count() == 1 ? QFileInfo(urls.first().fileName()).suffix().toLower() : QString();
        if (simple.match(extension).hasMatch()) {
            m_extension = extension;
        }
    }
}

void VbdOpenWithDialog::findApps()
{
    if (!m_mimeType.isEmpty()) {
        m_suggested = KApplicationTrader::queryByMimeType(m_mimeType, [](const KService::Ptr &app) {
            return !app->exec().isEmpty();
        });
        // Some apps, for example Okular, have a hidden entry for each type of file, and all entries have the same name
        QSet<QString> seen;
        m_suggested.removeIf([&seen](const KService::Ptr &app) {
            const QString key = app->name() + QLatin1Char('\n') + KIO::DesktopExecParser::executableName(app->exec());
            if (seen.contains(key)) {
                return true;
            }
            seen.insert(key);
            return false;
        });
    }
    m_others = KApplicationTrader::query([this](const KService::Ptr &app) {
        return !app->noDisplay() && !app->exec().isEmpty() && std::none_of(m_suggested.cbegin(), m_suggested.cend(), [&app](const KService::Ptr &other) {
            return other->storageId() == app->storageId();
        });
    });
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(m_others.begin(), m_others.end(), [&collator](const KService::Ptr &a, const KService::Ptr &b) {
        return collator.compare(a->name(), b->name()) < 0;
    });
}

void VbdOpenWithDialog::addHeader(QVBoxLayout *layout, const QList<QUrl> &urls)
{
    auto *header = new Header(this);
    header->setFixedHeight(46);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(20, 0, hasOwnHeader() ? 6 : 20, 0);
    auto *title = new KSqueezedTextLabel(header);
    title->setTextElideMode(Qt::ElideMiddle);
    title->setFont(pixelFont(this, 15, QFont::DemiBold));
    if (urls.isEmpty()) {
        title->setText(i18nc("@title", "Choose an app"));
    } else if (urls.count() == 1) {
        const QString name = urls.first().fileName();
        title->setText(i18nc("@title %1 is a file name", "Open “%1” with", name.isEmpty() ? urls.first().toDisplayString() : name));
    } else {
        title->setText(i18ncp("@title", "Open %1 file with", "Open %1 files with", urls.count()));
    }
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    headerLayout->addWidget(title, 1);
    addCloseButton(headerLayout, this, &QDialog::reject);
    layout->addWidget(header);
}

void VbdOpenWithDialog::addList(QVBoxLayout *layout)
{
    auto *card = new Card(this);
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(4, 4, 4, 4);
    cardLayout->setSpacing(0);
    m_list = new QListWidget(card);
    m_list->setAccessibleName(i18nc("@title", "Apps"));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setItemDelegate(new AppDelegate(m_list));
    m_list->setMouseTracking(true);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->viewport()->setAutoFillBackground(false);
    m_list->setMinimumHeight(3 * AppHeight);
    connect(m_list, &QListWidget::currentItemChanged, this, &VbdOpenWithDialog::slotCurrentChanged);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](const QListWidgetItem *item) {
        if (item->flags() & Qt::ItemIsSelectable) {
            accept();
        }
    });
    auto *nothing = new Caption(i18nc("@info", "Nothing found. Try another word, or enter a command under “More options”."), 13, card);
    nothing->setContentsMargins(12, 8, 12, 8);
    nothing->setAlignment(Qt::AlignTop | Qt::AlignLeading);
    nothing->hide();
    m_nothing = nothing;
    cardLayout->addWidget(m_nothing, 1);
    cardLayout->addWidget(m_list, 1);
    layout->addWidget(card, 1);
}

/** Adds the switch that saves the choice, and the options. With \a onlyChoose there is no file to open, so it is always saved. */
void VbdOpenWithDialog::addRows(QVBoxLayout *layout, bool onlyChoose)
{
    auto *rows = new QVBoxLayout;
    rows->setSpacing(0);
    if (!m_mimeType.isEmpty() || !m_extension.isEmpty()) {
        m_remember = new Toggle(this);
        auto *row = new Row(rememberText(m_mimeType, m_extension), {}, m_remember);
        rows->addWidget(row);
        if (onlyChoose) {
            m_remember->setChecked(true);
            row->hide();
        }
    }
    if (QWidget *options = createOptions()) {
        options->hide();
        rows->addWidget(options);
        auto *more = createMoreButton(i18nc("@action:button", "More options"), i18nc("@action:button", "Fewer options"), this);
        connect(more, &QAbstractButton::toggled, options, &QWidget::setVisible);
        rows->addSpacing(4);
        rows->addWidget(more);
    }
    layout->addLayout(rows);
}

VbdOpenWithDialog::~VbdOpenWithDialog()
{
    saveWindowSize(this, QStringLiteral("OpenWithWindow"));
}

QWidget *VbdOpenWithDialog::createOptions()
{
    const bool canRunCommands = KAuthorized::authorize(KAuthorized::SHELL_ACCESS);
    const bool hasDiscover = !m_mimeType.isEmpty() && KService::serviceByDesktopName(QStringLiteral("org.kde.discover"));
    if (!canRunCommands && !hasDiscover) {
        return nullptr;
    }
    auto *options = new QWidget(this);
    auto *layout = bareLayout<QVBoxLayout>(options);
    if (canRunCommands) {
        m_command = new KHistoryComboBox;
        m_command->setMaxCount(15);
        m_command->setDuplicatesEnabled(false);
        m_command->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        const KConfigGroup config(KSharedConfig::openStateConfig(), QStringLiteral("Open-with settings"));
        m_command->setHistoryItems(config.readEntry("History", QStringList()), true);
        m_requester = new KUrlRequester(m_command, options);
        m_command->setCompletionObject(new KUrlCompletion(KUrlCompletion::ExeCompletion));
        m_command->setAutoDeleteCompletionObject(true);
        m_command->lineEdit()->setPlaceholderText(i18nc("@info:placeholder a program with its parameters", "Program or command"));
        m_command->clearEditText();
        m_command->setToolTip(i18nc("@info:tooltip",
                                    "The file is added at the end. To put it elsewhere, write %f for one file, %F for several files,\n"
                                    "%u or %U for addresses, %d or %D for the folder."));
        connect(m_requester, &KUrlRequester::textChanged, this, [this](const QString &text) {
            if (!text.isEmpty()) { // either a command or an app is used, never both
                m_list->setCurrentItem(nullptr);
            }
            updateButton();
        });
        connect(m_requester, &KUrlRequester::urlSelected, this, [this] {
            m_requester->setText(KShell::quoteArg(m_requester->text()));
        });
        layout->addWidget(new Row(i18nc("@label:textbox", "Own command"), {}, m_requester));

        m_terminal = new Toggle(options);
        layout->addWidget(new Row(i18nc("@option:check", "Run in a terminal"), {}, m_terminal));
        connect(m_terminal, &QAbstractButton::clicked, this, [this] {
            m_terminalTouched = true;
        });
        // This option is only known for Konsole
        const KConfigGroup general(KSharedConfig::openConfig(), QStringLiteral("General"));
        if (general.readPathEntry("TerminalApplication", QStringLiteral("konsole")) == QLatin1String("konsole")) {
            m_keepOpen = new Toggle(options);
            m_keepOpenRow = new Row(i18nc("@option:check", "Leave the terminal open when the program ends"), {}, m_keepOpen);
            m_keepOpenRow->hide();
            layout->addWidget(m_keepOpenRow);
            connect(m_terminal, &QAbstractButton::toggled, m_keepOpenRow, &QWidget::setVisible);
        }
    }
    if (hasDiscover) {
        auto *find = new LineButton(i18nc("@action:button", "Find more apps"), i18nc("@info the app store", "in Discover"), options);
        connect(find, &QAbstractButton::clicked, this, [this] {
            auto *job = new KIO::CommandLauncherJob(QStringLiteral("plasma-discover"), {QStringLiteral("--mime"), m_mimeType});
            job->setDesktopName(QStringLiteral("org.kde.discover"));
            job->start();
        });
        layout->addWidget(find);
    }
    return options;
}

KService::Ptr VbdOpenWithDialog::service() const
{
    return m_service;
}

void VbdOpenWithDialog::addApps(const QString &title, const KService::List &apps)
{
    if (apps.isEmpty()) {
        return;
    }
    if (!title.isEmpty()) {
        auto *item = new QListWidgetItem(title, m_list);
        item->setFlags(Qt::NoItemFlags);
    }
    for (const KService::Ptr &app : apps) {
        auto *item = new QListWidgetItem(app->name(), m_list);
        item->setData(Qt::DecorationRole, app->icon());
        item->setData(AppRole, QVariant::fromValue(app));
        const bool usual = !m_suggested.isEmpty() && app == m_suggested.first();
        const QString generic = app->genericName();
        item->setData(NoteRole,
                      usual                        ? i18nc("@info the app that opens this file on a double click", "Used now")
                          : generic == app->name() ? QString()
                                                   : generic);
        item->setToolTip(app->comment());
    }
}

void VbdOpenWithDialog::fill()
{
    const QString words = m_search->text().trimmed();
    const KService::Ptr before = currentApp();
    {
        const QSignalBlocker blocker(m_list);
        m_list->clear();
        if (words.isEmpty()) {
            addApps(i18nc("@title:group apps for this type of file", "Suggested"), m_suggested);
            addApps(m_suggested.isEmpty() ? i18nc("@title:group", "All apps") : i18nc("@title:group", "Other apps"), m_others);
        } else {
            QList<KService::List> found(4);
            for (const KService::Ptr &app : m_suggested + m_others) {
                if (const int place = rank(app, words); place >= 0) {
                    found[place] << app;
                }
            }
            for (const KService::List &apps : std::as_const(found)) {
                addApps({}, apps);
            }
            const QString program = KIO::DesktopExecParser::executablePath(words);
            if (m_list->count() == 0 && m_command && !QStandardPaths::findExecutable(program).isEmpty()) {
                auto *item = new QListWidgetItem(i18nc("@item:inlistbox %1 is a command", "Run “%1”", words), m_list);
                item->setData(Qt::DecorationRole, QStringLiteral("application-x-executable"));
                item->setData(NoteRole, i18nc("@info", "Command"));
                item->setData(CommandRole, words);
            }
        }
        const int row = rowToSelect(words.isEmpty() ? before : KService::Ptr());
        m_list->setCurrentRow(row);
        if (row >= 0) {
            m_list->scrollToItem(m_list->item(row <= 1 ? 0 : row)); // the title above the first app should be visible too
        }
    }
    m_nothing->setVisible(m_list->count() == 0);
    m_list->setVisible(m_list->count() > 0);
    slotCurrentChanged();
}

/** The row of \a previous, the app that was selected before, or else the first app. Returns -1 if nothing should be selected. */
int VbdOpenWithDialog::rowToSelect(const KService::Ptr &previous) const
{
    for (int i = m_list->count() - 1; previous && i >= 0; --i) {
        if (m_list->item(i)->data(AppRole).value<KService::Ptr>() == previous) {
            return i;
        }
    }
    if (m_search->text().trimmed().isEmpty()) {
        // The first app is a good choice only if it is known to open the file, and if there is no command yet
        const bool hasCommand = m_requester && !m_requester->text().isEmpty();
        if (m_suggested.isEmpty() || hasCommand) {
            return -1;
        }
    }
    for (int i = 0; i < m_list->count(); ++i) {
        if (m_list->item(i)->flags() & Qt::ItemIsSelectable) {
            return i;
        }
    }
    return -1;
}

void VbdOpenWithDialog::step(int by)
{
    int row = m_list->currentRow();
    const int direction = by > 0 ? 1 : -1;
    for (int left = qAbs(by); left > 0; --left) {
        int next = row + direction;
        while (next >= 0 && next < m_list->count() && !(m_list->item(next)->flags() & Qt::ItemIsSelectable)) {
            next += direction;
        }
        if (next < 0 || next >= m_list->count()) {
            break;
        }
        row = next;
    }
    if (row >= 0) {
        m_list->setCurrentRow(row);
        if (row <= 1) {
            m_list->scrollToTop(); // so that the title above the first app is visible too
        }
    }
}

bool VbdOpenWithDialog::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_search && event->type() == QEvent::KeyPress) {
        const int page = qMax(1, m_list->viewport()->height() / AppHeight - 1);
        switch (static_cast<QKeyEvent *>(event)->key()) {
        case Qt::Key_Down:
            step(1);
            return true;
        case Qt::Key_Up:
            step(-1);
            return true;
        case Qt::Key_PageDown:
            step(page);
            return true;
        case Qt::Key_PageUp:
            step(-page);
            return true;
        default:
            break;
        }
    }
    return QDialog::eventFilter(object, event);
}

KService::Ptr VbdOpenWithDialog::currentApp() const
{
    const QListWidgetItem *item = m_list->currentItem();
    return item ? item->data(AppRole).value<KService::Ptr>() : KService::Ptr();
}

QString VbdOpenWithDialog::command() const
{
    const QListWidgetItem *item = m_list->currentItem();
    if (item && item->data(CommandRole).isValid()) {
        return item->data(CommandRole).toString();
    }
    return item || !m_requester ? QString() : m_requester->text().trimmed();
}

void VbdOpenWithDialog::slotCurrentChanged()
{
    if (m_requester && m_list->currentItem()) {
        const QSignalBlocker blocker(m_requester);
        m_requester->clear();
    }
    const KService::Ptr app = currentApp();
    if (app && m_terminal && !m_terminalTouched) {
        m_terminal->setChecked(app->terminal());
        if (m_keepOpen) {
            m_keepOpen->setChecked(app->terminalOptions().contains(QLatin1String("--noclose")));
        }
    }
    updateButton();
}

void VbdOpenWithDialog::updateButton()
{
    m_open->setEnabled(currentApp() || !command().isEmpty());
}

void VbdOpenWithDialog::accept()
{
    KService::Ptr app = currentApp();
    const QString typed = app ? QString() : command();
    if (!app && typed.isEmpty()) {
        return;
    }
    const bool remember = m_remember && m_remember->isChecked();
    QString type = m_mimeType;
    if (remember && type.isEmpty()) {
        QString error;
        type = createType(m_extension, &error);
        if (type.isEmpty()) {
            KMessageBox::error(this, error);
            return;
        }
    }
    const bool terminal = m_terminal ? m_terminal->isChecked() : app->terminal();
    const auto result = KIO::OpenWith::accept(app, typed, remember, type, terminal, terminal && m_keepOpen && m_keepOpen->isChecked(), false);
    if (!result.accept) {
        KMessageBox::error(this, result.error);
        return;
    }
    if (result.rebuildSycoca) {
        KBuildSycocaProgressDialog::rebuildKSycoca(this);
    }
    if (!typed.isEmpty() && m_command) {
        m_command->addToHistory(typed);
        KConfigGroup config(KSharedConfig::openStateConfig(), QStringLiteral("Open-with settings"));
        config.writeEntry("History", m_command->historyItems());
        config.sync();
    }
    m_service = app;
    QDialog::accept();
}

// ---- KIO

void VbdOpenWithHandler::promptUserForApplication(KJob *job, const QList<QUrl> &urls, const QString &mimeType)
{
    QWidget *window = job ? KJobWidgets::window(job) : nullptr;
    if (auto *delegate = job ? qobject_cast<KDialogJobUiDelegate *>(job->uiDelegate()) : nullptr; delegate && !window) {
        window = delegate->window(); // KJobWidgets does not know the window if only the delegate got it
    }
    auto *dialog = new VbdOpenWithDialog(urls, mimeType, window ? window : QApplication::activeWindow());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, [this, dialog] {
        Q_EMIT serviceSelected(dialog->service());
    });
    connect(dialog, &QDialog::rejected, this, &VbdOpenWithHandler::canceled);
    dialog->show();
}

namespace
{
/** Makes delegates with \a base and gives them our handler. */
class Factory : public KIO::JobUiDelegateFactory
{
public:
    explicit Factory(KIO::JobUiDelegateFactory *base)
        : m_base(base)
    {
    }

    KJobUiDelegate *createDelegate() const override
    {
        return withHandler(m_base->createDelegate());
    }

    KJobUiDelegate *createDelegate(KJobUiDelegate::Flags flags, QWidget *window) const override
    {
        return withHandler(m_base->createDelegate(flags, window));
    }

private:
    static KJobUiDelegate *withHandler(KJobUiDelegate *delegate)
    {
        auto *handler = new VbdOpenWithHandler;
        // KIO uses the first handler among the children of the delegate, so the usual one must not be a direct child any more.
        // It cannot be deleted, because the delegate still has a pointer to it
        const auto usual = delegate->findChildren<KIO::OpenWithHandlerInterface *>(Qt::FindDirectChildrenOnly);
        for (auto *other : usual) {
            other->setParent(handler);
        }
        handler->setParent(delegate);
        return delegate;
    }

    KIO::JobUiDelegateFactory *m_base;
};
}

void VbdOpenWithHandler::install()
{
    if (auto *usual = KIO::defaultJobUiDelegateFactory(); usual && !dynamic_cast<Factory *>(usual)) {
        KIO::setDefaultJobUiDelegateFactory(new Factory(usual));
    }
}

#include "moc_vbdopenwith.cpp"
