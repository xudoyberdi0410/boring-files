/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdquestions.h"

#include "vbdjobparts.h"
#include "vbdtransfers.h"

#include <KConfigGroup>
#include <KDialogJobUiDelegate>
#include <KFileItem>
#include <KFileUtils>
#include <KIO/ApplicationLauncherJob>
#include <KIO/CopyJob>
#include <KIO/DeleteJob>
#include <KIO/JobTracker>
#include <KIO/JobUiDelegate>
#include <KIO/JobUiDelegateFactory>
#include <KIO/PreviewJob>
#include <KIO/UDSEntry>
#include <KJob>
#include <KService>
#include <KSharedConfig>

#include <QAbstractListModel>
#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QListView>
#include <QMimeDatabase>
#include <QScrollBar>
#include <QStyledItemDelegate>

using namespace VbdSettings;

namespace VbdJobs
{
namespace
{
constexpr int Margin = 20;

/** A short word on a plate: "Newer". */
class Tag : public QWidget
{
public:
    Tag(const QString &text, QWidget *parent)
        : QWidget(parent)
        , m_text(text)
    {
        setFont(pixelFont(this, 11, QFont::Medium));
        setFixedSize(fontMetrics().horizontalAdvance(text) + 12, 18);
        setAccessibleName(text);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        VbdMenu::plate(&painter, rect(), 4, VbdMenu::tint(this, 0.12));
        painter.setPen(VbdMenu::tint(this, 1));
        painter.drawText(rect(), Qt::AlignCenter, m_text);
    }

private:
    QString m_text;
};

KFileItem itemOf(const Conflict::Side &side, bool folder)
{
    if (side.url.isLocalFile()) {
        return KFileItem(side.url);
    }
    KIO::UDSEntry entry;
    entry.fastInsert(KIO::UDSEntry::UDS_NAME, side.url.fileName());
    if (folder) {
        entry.fastInsert(KIO::UDSEntry::UDS_FILE_TYPE, S_IFDIR);
    }
    if (side.size != KIO::filesize_t(-1)) {
        entry.fastInsert(KIO::UDSEntry::UDS_SIZE, side.size);
    }
    if (side.modified.isValid()) {
        entry.fastInsert(KIO::UDSEntry::UDS_MODIFICATION_TIME, side.modified.toSecsSinceEpoch());
    }
    return KFileItem(entry, side.url);
}

enum class Sameness {
    Unknown,
    Same,
    LooksSame,
    Different,
};

/** Small files are read whole, of a large one the beginning, the middle and the end. */
Sameness compare(const QUrl &one, const QUrl &two)
{
    if (!one.isLocalFile() || !two.isLocalFile()) {
        return Sameness::Unknown;
    }
    QFile a(one.toLocalFile()), b(two.toLocalFile());
    if (!QFileInfo(a).isFile() || !QFileInfo(b).isFile() || a.size() != b.size() || !a.open(QFile::ReadOnly) || !b.open(QFile::ReadOnly)) {
        return Sameness::Unknown;
    }
    constexpr qint64 Whole = 1 << 20, Piece = 1 << 16;
    const qint64 size = a.size();
    if (size <= Whole) {
        return a.readAll() == b.readAll() ? Sameness::Same : Sameness::Different;
    }
    for (const qint64 position : {qint64(0), size / 2, size - Piece}) {
        if (!a.seek(position) || !b.seek(position) || a.read(Piece) != b.read(Piece)) {
            return Sameness::Different;
        }
    }
    return Sameness::LooksSame;
}

/** One of the two files: where it is, how it looks, its size and date. */
class SideCard : public Card
{
public:
    SideCard(const QString &title, const KFileItem &item, const QString &size, const QString &date, bool newer, bool larger, QWidget *parent)
        : Card(parent)
        , m_item(item)
    {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(12, 10, 12, 12);
        layout->setSpacing(0);
        auto *name = new Line(this);
        name->alignment = Qt::AlignHCenter;
        name->setFont(pixelFont(this, 13, QFont::DemiBold));
        name->setText(title);
        layout->addWidget(name);
        auto *place = new Line(this, Qt::ElideMiddle, 0.7);
        place->alignment = Qt::AlignHCenter;
        place->setText(shortPath(parentFolder(item.url())), fullPath(item.url()));
        layout->addWidget(place);
        layout->addSpacing(8);
        m_picture = new QLabel(this);
        m_picture->setAlignment(Qt::AlignCenter);
        m_picture->setFixedHeight(Side);
        layout->addWidget(m_picture);
        layout->addSpacing(8);
        const auto add = [this, layout](const QString &text, const QString &tag) {
            auto *line = new QHBoxLayout;
            line->setSpacing(6);
            line->addStretch(1);
            line->addWidget(new QLabel(text, this));
            if (!tag.isEmpty()) {
                line->addWidget(new Tag(tag, this));
            }
            line->addStretch(1);
            layout->addLayout(line);
            layout->addSpacing(2);
        };
        if (!size.isEmpty()) {
            add(size, larger ? i18nc("@info this file is larger than the other one", "Larger") : QString());
        }
        if (!date.isEmpty()) {
            add(date, newer ? i18nc("@info this file is newer than the other one", "Newer") : QString());
        }
        layout->addStretch(1);
        showIcon();

        KIO::PreviewJob *job = KIO::filePreview(KFileItemList{item}, QSize(200, Side));
        job->setDevicePixelRatio(devicePixelRatioF());
        job->setScaleType(KIO::PreviewJob::Scaled);
        connect(job, &KIO::PreviewJob::gotPreview, this, [this](const KFileItem &item, const QPixmap &pixmap) {
            m_picture->setPixmap(pixmap);
            known(item);
        });
        connect(job, &KIO::PreviewJob::failed, this, [this](const KFileItem &item) {
            m_item = item;
            showIcon();
            known(item);
        });
    }

    std::function<void(const KFileItem &)> known; // the type of the file

private:
    static constexpr int Side = 96;

    void showIcon()
    {
        m_picture->setPixmap(
            QIcon::fromTheme(m_item.iconName(), QIcon::fromTheme(QStringLiteral("application-octet-stream"))).pixmap(QSize(64, 64), devicePixelRatioF()));
    }

    KFileItem m_item;
    QLabel *m_picture;
};

/** The files to delete. Asks for an icon only when the row is seen, there may be thousands of them. */
class FileModel : public QAbstractListModel
{
public:
    FileModel(const QList<QUrl> &urls, bool paths, QObject *parent)
        : QAbstractListModel(parent)
        , m_urls(urls)
        , m_paths(paths)
    {
    }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : m_urls.size();
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        const QUrl &url = m_urls.at(index.row());
        switch (role) {
        case Qt::DisplayRole:
            return m_paths ? shortPath(url) : fileName(url);
        case Qt::ToolTipRole:
            return url.scheme() == QLatin1String("trash") ? fileName(url) : fullPath(url);
        case Qt::DecorationRole:
            return icon(url);
        default:
            return {};
        }
    }

    static QIcon icon(const QUrl &url)
    {
        const QString name =
            url.isLocalFile() ? KFileItem(url).iconName() : QMimeDatabase().mimeTypeForFile(fileName(url), QMimeDatabase::MatchExtension).iconName();
        return QIcon::fromTheme(name, QIcon::fromTheme(QStringLiteral("application-octet-stream")));
    }

private:
    const QList<QUrl> m_urls;
    const bool m_paths;
};

class FileDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(10, 26);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto flip = [&option](const QRect &rect) {
            return QStyle::visualRect(option.direction, option.rect, rect);
        };
        const QRect row = option.rect.adjusted(10, 0, -10, 0);
        index.data(Qt::DecorationRole).value<QIcon>().paint(painter, flip(QRect(row.x(), row.y() + 5, 16, 16)));
        painter->setFont(option.font);
        painter->setPen(VbdMenu::tint(option.widget, 1));
        painter->drawText(flip(row.adjusted(26, 0, 0, 0)),
                          Qt::AlignVCenter | Qt::AlignAbsolute | (option.direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft),
                          option.fontMetrics.elidedText(index.data().toString(), Qt::ElideMiddle, row.width() - 26));
    }
};
}

Question::Question(QWidget *host, KJob *job, const QString &windowTitle, int width)
    : QDialog(host)
    , m_host(host)
    , m_width(fittingWidth(host, width))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowModality(Qt::WindowModal);
    setWindowTitle(markedTitle(windowTitle));
    if (job) {
        connect(job, &KJob::finished, this, &QDialog::reject);
    }

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->setSizeConstraint(QLayout::SetFixedSize); // nothing to stretch, also not over the whole screen

    auto *header = new Header(this);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(Margin, 14, 6, 10);
    headerLayout->setSpacing(8);
    m_title = new QLabel(header);
    m_title->setFont(pixelFont(this, 15, QFont::DemiBold));
    m_title->setTextFormat(Qt::PlainText);
    m_title->setWordWrap(true);
    const bool ownHeader = hasOwnHeader();
    m_title->setFixedWidth(m_width - Margin - 6 - (ownHeader ? 44 : 14));
    headerLayout->addWidget(m_title);
    if (ownHeader) {
        auto *close = new CloseButton(header);
        close->setAccessibleName(i18nc("@action:button", "Close"));
        connect(close, &QAbstractButton::clicked, this, &QDialog::reject);
        headerLayout->addWidget(close, 0, Qt::AlignTop);
    }
    layout->addWidget(header);

    m_body = new QVBoxLayout;
    m_body->setContentsMargins(Margin, 0, Margin, 0);
    m_body->setSpacing(0);
    layout->addLayout(m_body);

    m_rows = new QVBoxLayout;
    m_rows->setContentsMargins(Margin - 12, 0, Margin - 12, 0);
    m_rows->setSpacing(0);
    layout->addLayout(m_rows);

    m_foot = new QHBoxLayout;
    m_foot->setContentsMargins(Margin, 16, Margin, 16);
    m_foot->setSpacing(6);
    m_foot->addStretch(1);
    layout->addLayout(m_foot);
}

Question::~Question()
{
    if (m_holding && Tracker::self()) {
        Tracker::self()->hold(m_host, false);
    }
    if (m_waiting && answered) {
        m_waiting = false;
        answered(KIO::Result_Cancel);
    }
}

void Question::done(int result)
{
    if (!m_waiting) {
        return;
    }
    m_waiting = false;
    if (m_holding && Tracker::self()) {
        m_holding = false;
        Tracker::self()->hold(m_host, false);
    }
    if (answered) {
        answered(result);
    }
    QDialog::done(result);
}

void Question::setTitle(const QString &before, const QString &name, const QUrl &url)
{
    // the name takes one line, whatever its length is
    m_title->setText(name.isEmpty() ? before : before.arg(breakable(elided(name, m_title->font(), m_title->width() - 40))));
    m_title->setToolTip(url.isValid() && url.scheme() != QLatin1String("trash") ? fullPath(url) : QString());
}

void Question::addText(const QString &text, bool strong)
{
    QLabel *label = strong ? new QLabel(this) : new Caption({}, 13, this);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setText(breakable(text));
    label->setFixedWidth(m_width - 2 * Margin);
    m_body->addWidget(label);
}

Button *Question::addButton(const QString &text, int tone, std::function<void()> action)
{
    auto *button = new Button(text, Button::Tone(tone), this);
    connect(button, &QAbstractButton::clicked, this, std::move(action));
    m_foot->addWidget(button);
    return button;
}

void Question::present(QWidget *focus)
{
    if (Tracker::self()) {
        m_holding = true;
        Tracker::self()->hold(m_host, true);
    }
    if (auto *button = qobject_cast<QPushButton *>(focus)) {
        button->setDefault(true);
    }
    focus->setFocus(Qt::OtherFocusReason);
    show();
}

ConflictDialog::ConflictDialog(QWidget *host, KJob *job, const Conflict &conflict)
    : Question(host, job, i18nc("@title:window", "Name Is Taken"), 560)
    , m_conflict(conflict)
{
    const auto options = conflict.options;
    const bool many = options & KIO::RenameDialog_MultipleItems, itself = options & KIO::RenameDialog_OverwriteItself;
    const bool resume = options & KIO::RenameDialog_Resume, overwrite = (options & KIO::RenameDialog_Overwrite) && !itself;
    const bool canRename = !(options & KIO::RenameDialog_NoRename), toFolder = options & KIO::RenameDialog_DestIsDirectory;
    const QUrl &source = conflict.source.url, &destination = conflict.destination.url;
    const QString name = fileName(destination), place = folderName(parentFolder(destination));

    // the name goes in last: a "%" in it must not be taken for a place to fill
    if (itself) {
        setTitle(i18nc("@title a file is copied to where it already is", "%1 is already here", QStringLiteral("%1")), name, destination);
    } else if (resume) {
        setTitle(i18nc("@title", "%1 was not copied to the end", QStringLiteral("%1")), name, destination);
    } else if (toFolder) {
        setTitle(i18nc("@title %1 is the name of a folder, %2 is where it is", "The folder %1 is already in %2", QStringLiteral("%1"), place),
                 name,
                 destination);
    } else {
        setTitle(i18nc("@title %1 is a file, %2 is a folder", "%1 is already in %2", QStringLiteral("%1"), place), name, destination);
    }

    if (itself) {
        addText(i18nc("@info", "It would be copied over itself. Give the copy another name."));
        m_body->addSpacing(14);
    } else {
        const KFileItem from = itemOf(conflict.source, options & KIO::RenameDialog_SourceIsDirectory), to = itemOf(conflict.destination, toFolder);
        const auto time = [](const Conflict::Side &side, const KFileItem &item) {
            return side.modified.isValid() ? side.modified : item.time(KFileItem::ModificationTime);
        };
        const QDateTime fromTime = time(conflict.source, from), toTime = time(conflict.destination, to);
        const auto bytes = [](const Conflict::Side &side, const KFileItem &item) {
            return side.size != KIO::filesize_t(-1) ? side.size : item.entry().contains(KIO::UDSEntry::UDS_SIZE) ? item.size() : KIO::filesize_t(-1);
        };
        const KIO::filesize_t fromSize = bytes(conflict.source, from), toSize = bytes(conflict.destination, to);
        const auto sizeText = [](const KFileItem &item, KIO::filesize_t size) {
            if (item.isDir()) {
                return item.isLocalFile()
                    ? i18ncp("@info", "%1 item", "%1 items", QDir(item.localPath()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).size())
                    : QString();
            }
            return size == KIO::filesize_t(-1) ? QString() : KFormat().formatByteSize(size);
        };
        QString fromDate = fromTime.isValid() ? shortDate(fromTime) : QString(), toDate = toTime.isValid() ? shortDate(toTime) : QString();
        const bool differ = fromTime.isValid() && toTime.isValid() && fromTime.toSecsSinceEpoch() != toTime.toSecsSinceEpoch();
        if (differ && fromDate == toDate) {
            fromDate = shortDate(fromTime, true);
            toDate = shortDate(toTime, true);
        }
        const bool files = !from.isDir() && !to.isDir() && fromSize != KIO::filesize_t(-1) && toSize != KIO::filesize_t(-1);
        auto *cards = new QHBoxLayout;
        cards->setSpacing(8);
        const bool moves = qobject_cast<KIO::CopyJob *>(job) && static_cast<KIO::CopyJob *>(job)->operationMode() == KIO::CopyJob::Move;
        auto *left = new SideCard(moves ? i18nc("@title:column the file that is being moved", "Being moved")
                                        : i18nc("@title:column the file that is being copied", "Being copied"),
                                  from,
                                  sizeText(from, fromSize),
                                  fromDate,
                                  differ && fromTime > toTime,
                                  files && fromSize > toSize && !resume,
                                  this);
        auto *right =
            new SideCard(resume ? i18nc("@title:column the part that has been copied before", "Copied so far") : i18nc("@title:column", "Already there"),
                         to,
                         sizeText(to, toSize),
                         toDate,
                         differ && toTime > fromTime,
                         files && toSize > fromSize && !resume,
                         this);
        cards->addWidget(left, 1);
        auto *arrow = new QLabel(this);
        arrow->setPixmap(
            QIcon::fromTheme(isRightToLeft() ? QStringLiteral("go-previous") : QStringLiteral("go-next")).pixmap(QSize(16, 16), devicePixelRatioF()));
        cards->addWidget(arrow);
        cards->addWidget(right, 1);
        m_body->addLayout(cards);

        const Sameness same = files && fromSize == toSize ? compare(source, destination) : Sameness::Unknown;
        const QString verdict = same == Sameness::Same ? i18nc("@info", "The files are exactly the same.")
            : same == Sameness::LooksSame              ? i18nc("@info", "The files look the same: their size, beginning, middle and end match.")
            : same == Sameness::Different              ? i18nc("@info", "The size is the same, the contents differ.")
            : from.isDir() && to.isDir() && overwrite
            ? i18nc("@info", "Merging adds the new files to the folder. You will be asked about files with the same name.")
            : !overwrite && !resume && canRename ? i18nc("@info", "It cannot be replaced, but both can be kept.")
                                                 : QString();
        if (!verdict.isEmpty()) {
            m_body->addSpacing(10);
            addText(verdict);
        }
        m_body->addSpacing(14);

        // the type of the file is known when its preview is ready
        const KService::Ptr kompare = files && same != Sameness::Same ? KService::serviceByDesktopName(QStringLiteral("org.kde.kompare")) : KService::Ptr();
        const auto offer = [this, kompare, source, destination, found = std::make_shared<bool>(false)](const KFileItem &item) {
            if (!kompare || *found || !item.currentMimeType().inherits(QStringLiteral("text/plain"))) {
                return;
            }
            *found = true;
            auto *button = new Button(i18nc("@action:button opens a program that shows the difference", "Compare"), Button::Quiet, this);
            m_foot->insertWidget(0, button);
            connect(button, &QAbstractButton::clicked, this, [this, kompare, source, destination] {
                auto *launch = new KIO::ApplicationLauncherJob(kompare);
                launch->setUrls({source, destination});
                launch->setUiDelegate(new KDialogJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, this));
                launch->start();
            });
        };
        left->known = offer;
        right->known = offer;
    }

    if (canRename) {
        const QUrl folder = destination.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
        const QString suggested = KFileUtils::suggestName(folder, destination.fileName());
        m_suggested = folder;
        m_suggested.setPath(folder.path() + (folder.path().endsWith(QLatin1Char('/')) ? QString() : QStringLiteral("/")) + suggested);
        m_nameLine = new QWidget(this);
        auto *line = new QHBoxLayout(m_nameLine);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(12);
        auto *label = new QLabel(i18nc("@label:textbox", "Name of the copy"), m_nameLine);
        if (qobject_cast<KIO::CopyJob *>(job) && static_cast<KIO::CopyJob *>(job)->operationMode() == KIO::CopyJob::Move) {
            label->setText(i18nc("@label:textbox", "New name"));
        }
        line->addWidget(label);
        m_name = new QLineEdit(KIO::decodeFileName(suggested), m_nameLine);
        label->setBuddy(m_name);
        line->addWidget(m_name, 1);
        const QString extension = QMimeDatabase().suffixForFileName(suggested);
        m_name->setSelection(0, m_name->text().size() - (extension.isEmpty() ? 0 : extension.size() + 1));
        connect(m_name, &QLineEdit::textChanged, this, &ConflictDialog::sync);
        m_body->addWidget(m_nameLine);
        m_nameHint = new Caption({}, 12, this);
        m_nameHint->setContentsMargins(0, 4, 0, 0);
        m_nameHint->hide();
        m_body->addWidget(m_nameHint);
        m_body->addSpacing(4);
    }

    if (many) {
        m_all = new Toggle(this);
        connect(m_all, &QAbstractButton::toggled, this, &ConflictDialog::sync);
        m_rows->addWidget(new Row(toFolder ? i18nc("@option", "Do the same with all folders whose names are taken")
                                           : i18nc("@option", "Do the same with all files whose names are taken"),
                                  {},
                                  m_all));
    }

    addButton(i18nc("@action:button", "Cancel"), Button::Quiet, [this] {
        reject();
    })->setToolTip(many ? i18nc("@info:tooltip", "Stops here. What is already done stays") : QString());
    QWidget *focus = nullptr;
    if (many && (options & KIO::RenameDialog_Skip)) {
        focus = addButton(i18nc("@action:button", "Skip"), Button::Quiet, [this] {
            answer(KIO::Result_Skip, KIO::Result_AutoSkip);
        });
        focus->setToolTip(i18nc("@info:tooltip", "Leave this one and go on with the rest"));
    }
    if (overwrite && many && !toFolder && conflict.source.modified.isValid() && conflict.destination.modified.isValid()) {
        m_older = addButton(i18nc("@action:button", "Replace older"), Button::DangerText, [this] {
            done(KIO::Result_OverwriteWhenOlder);
        });
        m_older->setToolTip(i18nc("@info:tooltip", "Replaces the files that are older than the new ones, skips the others"));
    }
    if (overwrite && !toFolder) {
        auto *button = addButton(resume ? i18nc("@action:button", "Start over") : i18nc("@action:button", "Replace"), Button::DangerText, [this] {
            answer(KIO::Result_Overwrite, KIO::Result_OverwriteAll);
        });
        button->setToolTip(i18nc("@info:tooltip", "The file that is already there will be lost"));
    }
    if (canRename) {
        const bool main = !overwrite || !toFolder;
        m_keepBoth =
            addButton(itself ? i18nc("@action:button", "Make a copy") : i18nc("@action:button", "Keep both"), main ? Button::Main : Button::Quiet, [this] {
                answer(KIO::Result_Rename, KIO::Result_AutoRename);
            });
        focus = main ? m_keepBoth : focus;
    }
    if (overwrite && toFolder) {
        focus = addButton(i18nc("@action:button puts the files of two folders together", "Merge"), Button::Main, [this] {
            answer(KIO::Result_Overwrite, KIO::Result_OverwriteAll);
        });
    }
    if (resume) {
        focus = addButton(i18nc("@action:button goes on with the copying from where it has stopped", "Continue"), Button::Main, [this] {
            answer(KIO::Result_Resume, KIO::Result_ResumeAll);
        });
    }
    sync();
    present(itself ? m_name : focus ? focus : m_foot->itemAt(m_foot->count() - 1)->widget());
    if (itself) {
        m_keepBoth->setDefault(true);
    }
}

bool ConflictDialog::forAll() const
{
    return m_all && m_all->isChecked();
}

void ConflictDialog::sync()
{
    if (m_older) {
        m_older->setVisible(forAll()); // for one file it is the same as "Replace"
    }
    if (!m_name) {
        return;
    }
    m_name->setEnabled(!forAll());
    const QString text = m_name->text();
    const QUrl url = newUrl();
    const bool taken = !text.isEmpty() && (url == m_conflict.destination.url || (url.isLocalFile() && QFileInfo::exists(url.toLocalFile())));
    m_nameHint->setText(forAll()    ? i18nc("@info", "Each one gets a number of its own at the end")
                            : taken ? i18nc("@info", "This name is taken too")
                                    : QString());
    m_nameHint->setVisible(!m_nameHint->text().isEmpty());
    m_keepBoth->setEnabled(forAll() || (!text.trimmed().isEmpty() && !taken && url.isValid()));
}

QUrl ConflictDialog::newUrl() const
{
    if (!m_name || forAll()) {
        return m_suggested;
    }
    QUrl url = m_conflict.destination.url.adjusted(QUrl::RemoveFilename);
    url.setPath(url.path() + KIO::encodeFileName(m_name->text()));
    return url;
}

void ConflictDialog::answer(KIO::RenameDialog_Result one, KIO::RenameDialog_Result all)
{
    done(forAll() ? all : one);
}

SkipDialog::SkipDialog(QWidget *host, KJob *job, KIO::SkipDialog_Options options, const QString &error)
    : Question(host,
               job,
               i18nc("@title:window", "Something Went Wrong"),
               // five buttons in a row, with the long words of some languages
               options & KIO::SkipDialog_MultipleItems && options & KIO::SkipDialog_Replace_Invalid_Chars ? 600 : 480)
{
    const bool many = options & KIO::SkipDialog_MultipleItems, characters = options & KIO::SkipDialog_Replace_Invalid_Chars;
    const bool retry = !characters && !(options & KIO::SkipDialog_Hide_Retry);
    const auto *copy = qobject_cast<KIO::CopyJob *>(job);
    if (characters) {
        setTitle(i18nc("@title", "This name cannot be used there"));
    } else if (qobject_cast<KIO::DeleteJob *>(job)) {
        setTitle(i18nc("@title", "This could not be deleted"));
    } else if (copy && copy->operationMode() == KIO::CopyJob::Move) {
        setTitle(i18nc("@title", "This could not be moved"));
    } else if (copy && copy->operationMode() == KIO::CopyJob::Copy) {
        setTitle(i18nc("@title", "This could not be copied"));
    } else {
        setTitle(i18nc("@title", "Something went wrong"));
    }
    addText(error, true);
    if (characters) {
        m_body->addSpacing(8);
        addText(i18nc("@info", "The characters that are not allowed can be replaced with “_”."));
    }

    const auto add = [this](const QString &text, int tone, KIO::SkipDialog_Result result) {
        return addButton(text, tone, [this, result] {
            done(result);
        });
    };
    if (!many && !retry && !characters) {
        present(add(i18nc("@action:button", "OK"), Button::Main, KIO::Result_Cancel));
        return;
    }
    QPushButton *focus = add(i18nc("@action:button", "Cancel"), Button::Quiet, KIO::Result_Cancel);
    if (many) {
        focus->setToolTip(i18nc("@info:tooltip", "Stops here. What is already done stays"));
        auto *all = add(i18nc("@action:button", "Skip all"), Button::Quiet, KIO::Result_AutoSkip);
        all->setToolTip(i18nc("@info:tooltip", "Leave everything that causes an error and do not ask again"));
        focus = add(i18nc("@action:button", "Skip"), retry || characters ? Button::Quiet : Button::Main, KIO::Result_Skip);
        focus->setToolTip(i18nc("@info:tooltip", "Leave this one and go on with the rest"));
    }
    if (characters) {
        if (many) {
            add(i18nc("@action:button replaces the characters in all names", "Replace all"), Button::Quiet, KIO::Result_ReplaceAllInvalidChars);
        }
        focus = add(i18nc("@action:button replaces the characters in the name", "Replace"), Button::Main, KIO::Result_ReplaceInvalidChars);
    }
    if (retry) {
        focus = add(i18nc("@action:button", "Try again"), Button::Main, KIO::Result_Retry);
    }
    present(focus);
}

DeleteDialog::DeleteDialog(QWidget *host, const QList<QUrl> &urls, Type type, bool canBeSilenced)
    : Question(host, nullptr, type == Type::Trash ? i18nc("@title:window", "Move to Trash") : i18nc("@title:window", "Delete"), 440)
{
    const bool one = urls.size() == 1, trash = type == Type::Trash, empty = type == Type::EmptyTrash;
    if (empty) {
        setTitle(i18nc("@title", "Empty the trash?"));
        addText(i18nc("@info", "Everything in it will be deleted, on all disks."));
    } else if (one) {
        setTitle(trash ? i18nc("@title", "Move this to the trash?") : i18nc("@title", "Delete this permanently?"));
    } else {
        setTitle(trash ? i18ncp("@title", "Move %1 item to the trash?", "Move %1 items to the trash?", urls.size())
                       : i18ncp("@title", "Delete %1 item permanently?", "Delete %1 items permanently?", urls.size()));
    }

    if (one) {
        const QUrl &url = urls.constFirst();
        const bool trashed = url.scheme() == QLatin1String("trash");
        auto *card = new Card(this);
        auto *layout = new QHBoxLayout(card);
        layout->setContentsMargins(12, 12, 12, 12);
        layout->setSpacing(12);
        auto *picture = new QLabel(card);
        picture->setPixmap(FileModel::icon(url).pixmap(QSize(32, 32), devicePixelRatioF()));
        layout->addWidget(picture, 0, Qt::AlignTop);
        auto *texts = new QVBoxLayout;
        texts->setSpacing(1);
        auto *name = new QLabel(card);
        name->setTextFormat(Qt::PlainText);
        name->setWordWrap(true);
        name->setText(breakable(fileName(url)));
        name->setFixedWidth(m_width - 2 * Margin - 24 - 32 - 12);
        texts->addWidget(name);
        if (!trashed) {
            auto *place = new Line(card, Qt::ElideMiddle, 0.7);
            place->setText(shortPath(parentFolder(url)), fullPath(url));
            texts->addWidget(place);
        }
        layout->addLayout(texts, 1);
        m_body->addWidget(card);
    } else if (!empty) {
        const QUrl folder = parentFolder(urls.constFirst());
        const bool together = std::all_of(urls.cbegin(), urls.cend(), [&folder](const QUrl &url) {
            return parentFolder(url) == folder;
        });
        const bool trashed = folder.scheme() == QLatin1String("trash");
        if (together && !trashed) {
            auto *place = new Line(this, Qt::ElideMiddle, 0.7);
            place->setText(i18nc("@info the folder the files are in", "From %1", shortPath(folder)), fullPath(folder));
            m_body->addWidget(place);
            m_body->addSpacing(8);
        }
        auto *card = new Card(this);
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(0, 4, 2, 4);
        auto *list = new QListView(card);
        list->setFrameShape(QFrame::NoFrame);
        list->setUniformItemSizes(true);
        list->setSelectionMode(QAbstractItemView::NoSelection);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->viewport()->setAutoFillBackground(false);
        list->setAccessibleName(windowTitle());
        list->setItemDelegate(new FileDelegate(list));
        list->setModel(new FileModel(urls, !together, list));
        list->setFixedHeight(26 * qMin<int>(8, urls.size()) + (urls.size() > 8 ? 13 : 0)); // half a row shows that there is more
        layout->addWidget(list);
        m_body->addWidget(card);
    }

    if (type == Type::DeleteInsteadOfTrash) {
        m_body->addSpacing(12);
        addText(i18ncp("@info", "It does not fit in the trash.", "They do not fit in the trash.", urls.size()), true);
    } else if (type == Type::DeleteNoTrashAvailable) {
        m_body->addSpacing(12);
        addText(i18nc("@info", "There is no trash on this disk."), true);
    } else if (!empty) {
        m_body->addSpacing(8);
    }
    m_body->addSpacing(4);
    addText(trash ? i18ncp("@info", "You can bring it back from the trash later.", "You can bring them back from the trash later.", urls.size())
                  : i18nc("@info", "This cannot be undone."));

    if (canBeSilenced) {
        m_body->addSpacing(8);
        m_silence = new Toggle(this);
        m_rows->addWidget(new Row(i18nc("@option", "Do not ask again"), i18nc("@info", "You can change it in Settings, Confirmations"), m_silence));
    }

    auto *cancel = addButton(i18nc("@action:button", "Cancel"), Button::Quiet, [this] {
        reject();
    });
    auto *accept = addButton(trash       ? i18nc("@action:button", "Move to trash")
                                 : empty ? i18nc("@action:button", "Empty trash")
                                         : i18nc("@action:button", "Delete"),
                             trash ? Button::Main : Button::Danger,
                             [this] {
                                 this->accept();
                             });
    present(trash ? accept : cancel); // docs/02-design-system/components/06-overlays-and-menus.md
}

bool DeleteDialog::dontAskAgain() const
{
    return m_silence && m_silence->isChecked();
}

void AskHandler::askUserRename(KJob *job,
                               const QString &,
                               const QUrl &src,
                               const QUrl &dest,
                               KIO::RenameDialog_Options options,
                               KIO::filesize_t sizeSrc,
                               KIO::filesize_t sizeDest,
                               const QDateTime &,
                               const QDateTime &,
                               const QDateTime &mtimeSrc,
                               const QDateTime &mtimeDest)
{
    const Conflict conflict{{src, sizeSrc, mtimeSrc}, {dest, sizeDest, mtimeDest}, options};
    QMetaObject::invokeMethod(qApp, [this, guard = QPointer(this), job, conflict] {
        if (!guard) {
            return;
        }
        auto *dialog = new ConflictDialog(Tracker::hostOf(job), job, conflict);
        dialog->answered = [this, guard, job, dialog](int result) {
            if (guard) {
                Q_EMIT askUserRenameResult(KIO::RenameDialog_Result(result), result ? dialog->newUrl() : QUrl(), job);
            }
        };
    });
}

void AskHandler::askUserSkip(KJob *job, KIO::SkipDialog_Options options, const QString &errorText)
{
    QMetaObject::invokeMethod(qApp, [this, guard = QPointer(this), job, options, errorText] {
        if (!guard) {
            return;
        }
        auto *dialog = new SkipDialog(Tracker::hostOf(job), job, options, errorText);
        dialog->answered = [this, guard, job](int result) {
            if (guard) {
                Q_EMIT askUserSkipResult(KIO::SkipDialog_Result(result), job);
            }
        };
    });
}

void AskHandler::askUserDelete(const QList<QUrl> &urls, DeletionType deletionType, ConfirmationType confirmationType, QWidget *parent)
{
    // the names and the usual values are those of KIO, the page "Confirmations" of the settings has them too
    const bool forced = confirmationType == ForceConfirmation;
    const QString key = deletionType == Trash ? QStringLiteral("ConfirmTrash")
        : deletionType == EmptyTrash          ? QStringLiteral("ConfirmEmptyTrash")
                                              : QStringLiteral("ConfirmDelete");
    const auto settings = [] {
        return KSharedConfig::openConfig(QStringLiteral("kiorc"), KConfig::NoGlobals)->group(QStringLiteral("Confirmations"));
    };
    if (!forced && !settings().readEntry(key, deletionType != Trash)) {
        Q_EMIT askUserDeleteResult(true, urls, deletionType, parent);
        return;
    }
    QMetaObject::invokeMethod(qApp, [=, this, guard = QPointer(this), window = QPointer(parent)] {
        if (!guard) {
            return;
        }
        QWidget *host = window ? window->window() : Tracker::hostOf(nullptr);
        auto *dialog = new DeleteDialog(host, urls, deletionType, !forced);
        dialog->answered = [=, this](int result) {
            if (result == QDialog::Accepted && !forced) {
                KConfigGroup group = settings();
                group.writeEntry(key, !dialog->dontAskAgain());
                group.syncNow();
            }
            if (guard) {
                Q_EMIT askUserDeleteResult(result == QDialog::Accepted, urls, deletionType, window);
            }
        };
    });
}

namespace
{
class Delegate : public KIO::JobUiDelegate
{
public:
    explicit Delegate(KJobUiDelegate::Flags flags = AutoHandlingDisabled, QWidget *window = nullptr)
        : JobUiDelegate(flags, window, {new AskHandler})
    {
    }
};

class DelegateFactory : public KIO::JobUiDelegateFactory
{
public:
    KJobUiDelegate *createDelegate() const override
    {
        return new Delegate;
    }

    KJobUiDelegate *createDelegate(KJobUiDelegate::Flags flags, QWidget *window) const override
    {
        return new Delegate(flags, window);
    }
};
}

void install()
{
    static DelegateFactory factory;
    KIO::setDefaultJobUiDelegateFactory(&factory);
    if (!Tracker::self()) {
        KIO::setJobTracker(new Tracker(KIO::getJobTracker(), qApp));
    }
}
}

#include "moc_vbdquestions.cpp"
