/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdquestions.h"

#include "dolphinconfigsync.h"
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
constexpr KIO::filesize_t UnknownSize = KIO::filesize_t(-1);

/** A small label with a background, for example "Newer". */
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

/** \a isFolder is only needed for remote files, a local one is looked at on the disk. */
KFileItem itemOf(const Conflict::Side &side, bool isFolder)
{
    if (side.url.isLocalFile()) {
        return KFileItem(side.url);
    }
    KIO::UDSEntry entry;
    entry.fastInsert(KIO::UDSEntry::UDS_NAME, side.url.fileName());
    if (isFolder) {
        entry.fastInsert(KIO::UDSEntry::UDS_FILE_TYPE, S_IFDIR);
    }
    if (side.size != UnknownSize) {
        entry.fastInsert(KIO::UDSEntry::UDS_SIZE, side.size);
    }
    if (side.modified.isValid()) {
        entry.fastInsert(KIO::UDSEntry::UDS_MODIFICATION_TIME, side.modified.toSecsSinceEpoch());
    }
    return KFileItem(entry, side.url);
}

/** What is known about one of the two files. */
struct FileDetails {
    KFileItem item;
    KIO::filesize_t size;
    QDateTime modified;
};

/** KIO does not always tell the size and the date. Then they are taken from the file itself. */
FileDetails detailsOf(const Conflict::Side &side, bool isFolder)
{
    FileDetails details{itemOf(side, isFolder), side.size, side.modified};
    if (details.size == UnknownSize && details.item.entry().contains(KIO::UDSEntry::UDS_SIZE)) {
        details.size = details.item.size();
    }
    if (!details.modified.isValid()) {
        details.modified = details.item.time(KFileItem::ModificationTime);
    }
    return details;
}

/** The size of a file or the number of items in a folder. Empty if it is not known. */
QString sizeText(const FileDetails &file)
{
    if (!file.item.isDir()) {
        return file.size == UnknownSize ? QString() : KFormat().formatByteSize(file.size);
    }
    if (!file.item.isLocalFile()) {
        return {};
    }
    const auto entries = QDir(file.item.localPath()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    return i18ncp("@info", "%1 item", "%1 items", entries.size());
}

bool isMove(KJob *job)
{
    const auto *copy = qobject_cast<KIO::CopyJob *>(job);
    return copy && copy->operationMode() == KIO::CopyJob::Move;
}

enum class Sameness {
    Unknown,
    Same,
    LooksSame, // only parts of the files have been compared
    Different,
};

/** Compares two files of the same size. A large file is not read to the end, only its beginning, middle and end. */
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

/** Shows one of the two files: where it is, how it looks, its size and date. */
class SideCard : public Card
{
public:
    SideCard(const QString &title, const FileDetails &file, const QString &date, bool newer, bool larger, QWidget *parent)
        : Card(parent)
        , m_item(file.item)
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
        place->setText(shortPath(parentFolder(m_item.url())), fullPath(m_item.url()));
        layout->addWidget(place);
        layout->addSpacing(8);
        m_picture = new QLabel(this);
        m_picture->setAlignment(Qt::AlignCenter);
        m_picture->setFixedHeight(PictureHeight);
        layout->addWidget(m_picture);
        layout->addSpacing(8);
        if (const QString size = sizeText(file); !size.isEmpty()) {
            addLine(layout, size, larger ? i18nc("@info this file is larger than the other one", "Larger") : QString());
        }
        if (!date.isEmpty()) {
            addLine(layout, date, newer ? i18nc("@info this file is newer than the other one", "Newer") : QString());
        }
        layout->addStretch(1);
        showIcon();
        loadPreview();
    }

    /** Is called when the type of the file is known. It is found out together with the preview. */
    std::function<void(const KFileItem &)> typeFound;

private:
    static constexpr int PictureHeight = 96;

    /** \a tag may be empty. */
    void addLine(QVBoxLayout *layout, const QString &text, const QString &tag)
    {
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
    }

    void loadPreview()
    {
        KIO::PreviewJob *job = KIO::filePreview(KFileItemList{m_item}, QSize(200, PictureHeight));
        job->setDevicePixelRatio(devicePixelRatioF());
        job->setScaleType(KIO::PreviewJob::Scaled);
        connect(job, &KIO::PreviewJob::gotPreview, this, [this](const KFileItem &item, const QPixmap &pixmap) {
            m_picture->setPixmap(pixmap);
            typeFound(item);
        });
        connect(job, &KIO::PreviewJob::failed, this, [this](const KFileItem &item) {
            m_item = item;
            showIcon();
            typeFound(item);
        });
    }

    void showIcon()
    {
        m_picture->setPixmap(
            QIcon::fromTheme(m_item.iconName(), QIcon::fromTheme(QStringLiteral("application-octet-stream"))).pixmap(QSize(64, 64), devicePixelRatioF()));
    }

    KFileItem m_item;
    QLabel *m_picture;
};

/**
 * The files to delete.
 *
 * There may be thousands of them, so a file gets its icon only when its row is visible. With \a paths the rows show where
 * each file is, not only its name.
 */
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

    static constexpr int RowHeight = 26;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(10, RowHeight); // the view makes the rows as wide as it is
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

    auto *layout = bareLayout<QVBoxLayout>(this);
    layout->setSizeConstraint(QLayout::SetFixedSize); // nothing in the window can use more space
    auto *header = new Header(this);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(Margin, 14, 6, 10);
    headerLayout->setSpacing(8);
    m_title = new QLabel(header);
    m_title->setFont(pixelFont(this, 15, QFont::DemiBold));
    m_title->setTextFormat(Qt::PlainText);
    m_title->setWordWrap(true);
    m_title->setFixedWidth(m_width - Margin - 6 - (hasOwnHeader() ? 44 : 14)); // 44 is for the button "Close"
    headerLayout->addWidget(m_title);
    addCloseButton(headerLayout, this, &QDialog::reject, Qt::AlignTop);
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
    // A long name is cut, so that it takes about one line of the title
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

Button *Question::addButton(const QString &text, Button::Tone tone, std::function<void()> action)
{
    auto *button = new Button(text, tone, this);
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
    , m_many(conflict.options & KIO::RenameDialog_MultipleItems)
    , m_itself(conflict.options & KIO::RenameDialog_OverwriteItself)
    , m_canResume(conflict.options & KIO::RenameDialog_Resume)
    , m_canOverwrite((conflict.options & KIO::RenameDialog_Overwrite) && !m_itself)
    , m_canRename(!(conflict.options & KIO::RenameDialog_NoRename))
    , m_toFolder(conflict.options & KIO::RenameDialog_DestIsDirectory)
    , m_isMove(isMove(job))
{
    showTitle();
    if (m_itself) {
        addText(i18nc("@info", "It would be copied over itself. Give the copy another name."));
        m_body->addSpacing(14);
    } else {
        addComparison();
    }
    if (m_canRename) {
        addNameField();
    }
    if (m_many) {
        m_all = new Toggle(this);
        connect(m_all, &QAbstractButton::toggled, this, &ConflictDialog::updateControls);
        m_rows->addWidget(new Row(m_toFolder ? i18nc("@option", "Do the same with all folders whose names are taken")
                                             : i18nc("@option", "Do the same with all files whose names are taken"),
                                  {},
                                  m_all));
    }
    QWidget *focus = addButtons();
    updateControls();
    present(m_itself ? m_name : focus);
    if (m_itself) {
        m_keepBoth->setDefault(true);
    }
}

void ConflictDialog::showTitle()
{
    const QUrl &url = m_conflict.destination.url;
    const QString name = fileName(url), place = folderName(parentFolder(url));
    // "%1" stays in the text, and setTitle() puts the name there. If the name came first, a "%2" in it would be replaced
    const QString nameLater = QStringLiteral("%1");
    if (m_itself) {
        setTitle(i18nc("@title a file is copied to where it already is", "%1 is already here", nameLater), name, url);
    } else if (m_canResume) {
        setTitle(i18nc("@title", "%1 was not copied to the end", nameLater), name, url);
    } else if (m_toFolder) {
        setTitle(i18nc("@title %1 is the name of a folder, %2 is where it is", "The folder %1 is already in %2", nameLater, place), name, url);
    } else {
        setTitle(i18nc("@title %1 is a file, %2 is a folder", "%1 is already in %2", nameLater, place), name, url);
    }
}

/** Shows both files side by side and tells whether they are the same. */
void ConflictDialog::addComparison()
{
    const FileDetails source = detailsOf(m_conflict.source, m_conflict.options & KIO::RenameDialog_SourceIsDirectory);
    const FileDetails destination = detailsOf(m_conflict.destination, m_toFolder);
    const bool sizesKnown = !source.item.isDir() && !destination.item.isDir() && source.size != UnknownSize && destination.size != UnknownSize;
    const bool datesDiffer =
        source.modified.isValid() && destination.modified.isValid() && source.modified.toSecsSinceEpoch() != destination.modified.toSecsSinceEpoch();
    QString sourceDate = source.modified.isValid() ? shortDate(source.modified) : QString();
    QString destinationDate = destination.modified.isValid() ? shortDate(destination.modified) : QString();
    if (datesDiffer && sourceDate == destinationDate) { // the difference is less than a minute
        sourceDate = shortDate(source.modified, true);
        destinationDate = shortDate(destination.modified, true);
    }

    auto *cards = new QHBoxLayout;
    cards->setSpacing(8);
    auto *left = new SideCard(m_isMove ? i18nc("@title:column the file that is being moved", "Being moved")
                                       : i18nc("@title:column the file that is being copied", "Being copied"),
                              source,
                              sourceDate,
                              datesDiffer && source.modified > destination.modified,
                              sizesKnown && source.size > destination.size && !m_canResume,
                              this);
    auto *right =
        new SideCard(m_canResume ? i18nc("@title:column the part that has been copied before", "Copied so far") : i18nc("@title:column", "Already there"),
                     destination,
                     destinationDate,
                     datesDiffer && destination.modified > source.modified,
                     sizesKnown && destination.size > source.size && !m_canResume,
                     this);
    cards->addWidget(left, 1);
    auto *arrow = new QLabel(this);
    arrow->setPixmap(QIcon::fromTheme(isRightToLeft() ? QStringLiteral("go-previous") : QStringLiteral("go-next")).pixmap(QSize(16, 16), devicePixelRatioF()));
    cards->addWidget(arrow);
    cards->addWidget(right, 1);
    m_body->addLayout(cards);

    const Sameness sameness = sizesKnown && source.size == destination.size ? compare(m_conflict.source.url, m_conflict.destination.url) : Sameness::Unknown;
    QString verdict;
    if (sameness == Sameness::Same) {
        verdict = i18nc("@info", "The files are exactly the same.");
    } else if (sameness == Sameness::LooksSame) {
        verdict = i18nc("@info", "The files look the same: their size, beginning, middle and end match.");
    } else if (sameness == Sameness::Different) {
        verdict = i18nc("@info", "The size is the same, the contents differ.");
    } else if (source.item.isDir() && destination.item.isDir() && m_canOverwrite) {
        verdict = i18nc("@info", "Merging adds the new files to the folder. You will be asked about files with the same name.");
    } else if (!m_canOverwrite && !m_canResume && m_canRename) {
        verdict = i18nc("@info", "It cannot be replaced, but both can be kept.");
    }
    if (!verdict.isEmpty()) {
        m_body->addSpacing(10);
        addText(verdict);
    }
    m_body->addSpacing(14);

    // Kompare shows the difference between two texts. It is offered as soon as one of the files turns out to be a text
    const KService::Ptr kompare =
        sizesKnown && sameness != Sameness::Same ? KService::serviceByDesktopName(QStringLiteral("org.kde.kompare")) : KService::Ptr();
    const auto offerKompare = [this, kompare](const KFileItem &item) {
        if (kompare && !m_compare && item.currentMimeType().inherits(QStringLiteral("text/plain"))) {
            addCompareButton(kompare);
        }
    };
    left->typeFound = offerKompare;
    right->typeFound = offerKompare;
}

void ConflictDialog::addCompareButton(const KService::Ptr &program)
{
    m_compare = new Button(i18nc("@action:button opens a program that shows the difference", "Compare"), Button::Quiet, this);
    m_foot->insertWidget(0, m_compare);
    connect(m_compare, &QAbstractButton::clicked, this, [this, program] {
        auto *launch = new KIO::ApplicationLauncherJob(program);
        launch->setUrls({m_conflict.source.url, m_conflict.destination.url});
        launch->setUiDelegate(new KDialogJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, this));
        launch->start();
    });
}

void ConflictDialog::addNameField()
{
    const QUrl &destination = m_conflict.destination.url;
    const QUrl folder = destination.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
    const QString suggested = KFileUtils::suggestName(folder, destination.fileName());
    m_suggested = folder;
    m_suggested.setPath(folder.path() + (folder.path().endsWith(QLatin1Char('/')) ? QString() : QStringLiteral("/")) + suggested);

    auto *place = new QWidget(this);
    auto *line = bareLayout<QHBoxLayout>(place);
    line->setSpacing(12);
    auto *label = new QLabel(m_isMove ? i18nc("@label:textbox", "New name") : i18nc("@label:textbox", "Name of the copy"), place);
    line->addWidget(label);
    m_name = new QLineEdit(KIO::decodeFileName(suggested), place);
    label->setBuddy(m_name);
    line->addWidget(m_name, 1);
    const QString extension = QMimeDatabase().suffixForFileName(suggested);
    m_name->setSelection(0, m_name->text().size() - (extension.isEmpty() ? 0 : extension.size() + 1));
    connect(m_name, &QLineEdit::textChanged, this, &ConflictDialog::updateControls);
    m_body->addWidget(place);

    m_nameHint = new Caption({}, 12, this);
    m_nameHint->setContentsMargins(0, 4, 0, 0);
    m_nameHint->hide();
    m_body->addWidget(m_nameHint);
    m_body->addSpacing(4);
}

/** Returns the button that does what is most likely wanted and loses nothing. */
QWidget *ConflictDialog::addButtons()
{
    auto *cancel = addButton(i18nc("@action:button", "Cancel"), Button::Quiet, [this] {
        reject();
    });
    cancel->setToolTip(m_many ? i18nc("@info:tooltip", "Stops here. What is already done stays") : QString());
    QWidget *last = cancel;
    QWidget *focus = nullptr;
    if (m_many && (m_conflict.options & KIO::RenameDialog_Skip)) {
        focus = addButton(i18nc("@action:button", "Skip"), Button::Quiet, [this] {
            answer(KIO::Result_Skip, KIO::Result_AutoSkip);
        });
        focus->setToolTip(i18nc("@info:tooltip", "Leave this one and go on with the rest"));
        last = focus;
    }
    if (m_canOverwrite && !m_toFolder) {
        if (m_many && m_conflict.source.modified.isValid() && m_conflict.destination.modified.isValid()) {
            m_older = addButton(i18nc("@action:button", "Replace older"), Button::DangerText, [this] {
                done(KIO::Result_OverwriteWhenOlder);
            });
            m_older->setToolTip(i18nc("@info:tooltip", "Replaces the files that are older than the new ones, skips the others"));
        }
        last = addButton(m_canResume ? i18nc("@action:button", "Start over") : i18nc("@action:button", "Replace"), Button::DangerText, [this] {
            answer(KIO::Result_Overwrite, KIO::Result_OverwriteAll);
        });
        last->setToolTip(i18nc("@info:tooltip", "The file that is already there will be lost"));
    }
    const bool canMerge = m_canOverwrite && m_toFolder;
    if (m_canRename) {
        m_keepBoth = addButton(m_itself ? i18nc("@action:button", "Make a copy") : i18nc("@action:button", "Keep both"),
                               canMerge ? Button::Quiet : Button::Main,
                               [this] {
                                   answer(KIO::Result_Rename, KIO::Result_AutoRename);
                               });
        focus = canMerge ? focus : m_keepBoth;
        last = m_keepBoth;
    }
    if (canMerge) {
        focus = addButton(i18nc("@action:button puts the files of two folders together", "Merge"), Button::Main, [this] {
            answer(KIO::Result_Overwrite, KIO::Result_OverwriteAll);
        });
    }
    if (m_canResume) {
        focus = addButton(i18nc("@action:button goes on with the copying from where it has stopped", "Continue"), Button::Main, [this] {
            answer(KIO::Result_Resume, KIO::Result_ResumeAll);
        });
    }
    return focus ? focus : last;
}

bool ConflictDialog::forAll() const
{
    return m_all && m_all->isChecked();
}

void ConflictDialog::updateControls()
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

/** The title of the error that has stopped \a job. */
static QString errorTitle(KJob *job)
{
    if (qobject_cast<KIO::DeleteJob *>(job)) {
        return i18nc("@title", "This could not be deleted");
    }
    if (isMove(job)) {
        return i18nc("@title", "This could not be moved");
    }
    const auto *copy = qobject_cast<KIO::CopyJob *>(job);
    if (copy && copy->operationMode() == KIO::CopyJob::Copy) {
        return i18nc("@title", "This could not be copied");
    }
    return i18nc("@title", "Something went wrong");
}

SkipDialog::SkipDialog(QWidget *host, KJob *job, KIO::SkipDialog_Options options, const QString &error)
    : Question(host,
               job,
               i18nc("@title:window", "Something Went Wrong"),
               // Then there are five buttons in a row, and their texts are long in some languages
               options & KIO::SkipDialog_MultipleItems && options & KIO::SkipDialog_Replace_Invalid_Chars ? 600 : 480)
{
    const bool many = options & KIO::SkipDialog_MultipleItems;
    const bool badCharacters = options & KIO::SkipDialog_Replace_Invalid_Chars; // the name has some that the disk does not allow
    const bool canRetry = !badCharacters && !(options & KIO::SkipDialog_Hide_Retry);
    setTitle(badCharacters ? i18nc("@title", "This name cannot be used there") : errorTitle(job));
    addText(error, true);
    if (badCharacters) {
        m_body->addSpacing(8);
        addText(i18nc("@info", "The characters that are not allowed can be replaced with “_”."));
    }

    const auto add = [this](const QString &text, Button::Tone tone, KIO::SkipDialog_Result result) {
        return addButton(text, tone, [this, result] {
            done(result);
        });
    };
    if (!many && !canRetry && !badCharacters) {
        present(add(i18nc("@action:button", "OK"), Button::Main, KIO::Result_Cancel));
        return;
    }
    QPushButton *focus = add(i18nc("@action:button", "Cancel"), Button::Quiet, KIO::Result_Cancel);
    if (many) {
        focus->setToolTip(i18nc("@info:tooltip", "Stops here. What is already done stays"));
        auto *all = add(i18nc("@action:button", "Skip all"), Button::Quiet, KIO::Result_AutoSkip);
        all->setToolTip(i18nc("@info:tooltip", "Leave everything that causes an error and do not ask again"));
        focus = add(i18nc("@action:button", "Skip"), canRetry || badCharacters ? Button::Quiet : Button::Main, KIO::Result_Skip);
        focus->setToolTip(i18nc("@info:tooltip", "Leave this one and go on with the rest"));
    }
    if (badCharacters) {
        if (many) {
            add(i18nc("@action:button replaces the characters in all names", "Replace all"), Button::Quiet, KIO::Result_ReplaceAllInvalidChars);
        }
        focus = add(i18nc("@action:button replaces the characters in the name", "Replace"), Button::Main, KIO::Result_ReplaceInvalidChars);
    }
    if (canRetry) {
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
        addFile(urls.constFirst());
    } else if (!empty) {
        addFiles(urls);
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
    // Enter must not delete anything for good, see docs/02-design-system/components/06-overlays-and-menus.md
    present(trash ? accept : cancel);
}

/** Shows the icon, the name and the place of a single file. */
void DeleteDialog::addFile(const QUrl &url)
{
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
    if (url.scheme() != QLatin1String("trash")) {
        auto *place = new Line(card, Qt::ElideMiddle, 0.7);
        place->setText(shortPath(parentFolder(url)), fullPath(url));
        texts->addWidget(place);
    }
    layout->addLayout(texts, 1);
    m_body->addWidget(card);
}

/** Shows a list of files. Their folder stands above the list, or in every row when the files are from different folders. */
void DeleteDialog::addFiles(const QList<QUrl> &urls)
{
    const QUrl folder = parentFolder(urls.constFirst());
    const bool sameFolder = std::all_of(urls.cbegin(), urls.cend(), [&folder](const QUrl &url) {
        return parentFolder(url) == folder;
    });
    if (sameFolder && folder.scheme() != QLatin1String("trash")) {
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
    list->setModel(new FileModel(urls, !sameFolder, list));
    constexpr int VisibleRows = 8;
    const int halfRow = urls.size() > VisibleRows ? FileDelegate::RowHeight / 2 : 0; // shows that the list goes on
    list->setFixedHeight(FileDelegate::RowHeight * qMin<int>(VisibleRows, urls.size()) + halfRow);
    layout->addWidget(list);
    m_body->addWidget(card);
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
    // A job may ask from another thread, but windows can only be used in the main one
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
    // KIO uses the same names and default values, and so does the page "Confirmations" in our settings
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
                Dolphin::syncConfig(group);
            }
            if (guard) {
                Q_EMIT askUserDeleteResult(result == QDialog::Accepted, urls, deletionType, window);
            }
        };
    });
}

namespace
{
/** Makes a job of KIO ask its questions with our windows. */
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
