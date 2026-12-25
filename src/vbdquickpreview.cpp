/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdquickpreview.h"

#include "config-dolphin.h"
#include "panels/information/mediawidget.h"
#include "panels/information/pixmapviewer.h"
#include "settings/vbdsettingsrows.h"
#include "settings/vbdwindowsize.h"

#include <KApplicationTrader>
#include <KEncodingProber>
#include <KFormat>
#include <KIO/DirectorySizeJob>
#include <KIO/PreviewJob>
#include <KParts/PartLoader>
#include <KParts/ReadOnlyPart>
#include <KSqueezedTextLabel>

#if HAVE_SYNTAX_HIGHLIGHTING
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/SyntaxHighlighter>
#include <KSyntaxHighlighting/Theme>
#endif

#include <QApplication>
#include <QFile>
#include <QFontDatabase>
#include <QImageReader>
#include <QMimeDatabase>
#include <QPlainTextEdit>
#include <QStackedLayout>
#include <QStringDecoder>
#include <QtConcurrentRun>

#include <algorithm>

using namespace VbdSettings;

namespace
{
const QString SizeGroup = QStringLiteral("QuickPreview");

/** So much of a text is read. It is thousands of lines, nobody reads more here. */
constexpr qint64 MaxText = 256 * 1024;
/** Longer lines, as in minified files, make the highlighting slow. */
constexpr int MaxHighlightedLine = 4000;

bool isText(const QString &mimeName)
{
    const QMimeType type = QMimeDatabase().mimeTypeForName(mimeName);
    return type.inherits(QStringLiteral("text/plain")) || type.inherits(QStringLiteral("application/json")) || type.inherits(QStringLiteral("application/xml"));
}

/** The text in \a data. Old files are often not in UTF-8. */
QString decoded(QByteArray data, bool isWhole)
{
    if (const auto encoding = QStringConverter::encodingForData(data)) {
        return QStringDecoder(*encoding).decode(data);
    }
    if (!isWhole) { // the last character may be cut
        data.truncate(qMax(data.lastIndexOf('\n'), data.size() - 4));
    }
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString text = utf8.decode(data);
    if (!utf8.hasError()) {
        return text;
    }
    KEncodingProber prober(KEncodingProber::Universal);
    prober.feed(data);
    QStringDecoder other(prober.encoding().constData());
    return other.isValid() ? other.decode(data) : QString::fromLocal8Bit(data);
}

/** The size that the picture has on the screen, or an invalid size. */
QSize pictureSize(const QString &path)
{
    QImageReader reader(path);
    const QSize size = reader.size();
    return reader.transformation() & QImageIOHandler::TransformationRotate90 ? size.transposed() : size;
}

/** The part of Okular that shows the pages of a document, if it is installed and knows \a mimeType. */
KPluginMetaData documentPart(const QString &mimeType)
{
    const auto parts = KParts::PartLoader::partsForMimeType(mimeType);
    for (const KPluginMetaData &part : parts) {
        if (part.fileName().contains(QLatin1String("okular"))) {
            return part;
        }
    }
    return {};
}
}

VbdQuickPreview::VbdQuickPreview(QWidget *parent)
    : QDialog(parent)
    , m_loadTimer(new QTimer(this))
    , m_outdatedTimer(new QTimer(this))
    , m_resizeTimer(new QTimer(this))
{
    setObjectName(QStringLiteral("quickpreview"));
    auto *layout = bareLayout<QVBoxLayout>(this);
    addHeader(layout);
    addPages(layout);

    // While an arrow key is held down only the names change
    m_loadTimer->setInterval(80);
    m_loadTimer->setSingleShot(true);
    connect(m_loadTimer, &QTimer::timeout, this, &VbdQuickPreview::loadContents);
    // Most thumbnails are there before this, and nothing blinks
    m_outdatedTimer->setInterval(150);
    m_outdatedTimer->setSingleShot(true);
    connect(m_outdatedTimer, &QTimer::timeout, m_picture, &PixmapViewer::markOutdated);
    m_resizeTimer->setInterval(200);
    m_resizeTimer->setSingleShot(true);
    connect(m_resizeTimer, &QTimer::timeout, this, [this] {
        const QSize size = m_picture->size();
        if (m_picture->isVisible() && (size.width() > m_pictureSize.width() || size.height() > m_pictureSize.height())) {
            loadPicture();
        }
    });

    setMinimumSize(420, 320);
    resize(960, 680);
    create();
    restoreWindowSize(this, SizeGroup);
}

VbdQuickPreview::~VbdQuickPreview()
{
    stop();
}

void VbdQuickPreview::addHeader(QLayout *layout)
{
    auto *header = new Header(this);
    header->setFixedHeight(60);
    auto *line = new QHBoxLayout(header);
    line->setContentsMargins(20, 0, hasOwnHeader() ? 6 : 16, 0);
    line->setSpacing(12);

    auto *texts = new QVBoxLayout;
    texts->setSpacing(1);
    texts->addStretch(1);
    m_name = new KSqueezedTextLabel(header);
    m_name->setTextFormat(Qt::PlainText);
    m_name->setTextElideMode(Qt::ElideMiddle);
    m_name->setFont(pixelFont(this, 15, QFont::DemiBold));
    m_name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    texts->addWidget(m_name);
    m_details = new KSqueezedTextLabel(header);
    m_details->setTextFormat(Qt::PlainText);
    m_details->setTextElideMode(Qt::ElideRight);
    m_details->setFont(pixelFont(this, 12));
    m_details->setForegroundRole(QPalette::PlaceholderText);
    m_details->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    texts->addWidget(m_details);
    texts->addStretch(1);
    line->addLayout(texts, 1);

    auto *open = createCompactButton({}, header);
    open->setFocusPolicy(Qt::NoFocus); // Enter does the same
    connect(open, &QAbstractButton::clicked, this, [this] {
        pressKey(Qt::Key_Return, false);
    });
    m_open = open;
    line->addWidget(open);
    addCloseButton(line, this, &QWidget::hide);
    layout->addWidget(header);
}

void VbdQuickPreview::addPages(QLayout *layout)
{
    auto *pages = new QWidget(this);
    pages->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_pages = new QStackedLayout(pages);
    layout->addWidget(pages);

    auto *picturePage = new QWidget(pages);
    auto *pictureLayout = new QVBoxLayout(picturePage);
    pictureLayout->setContentsMargins(16, 0, 16, 16);
    m_picture = new PixmapViewer(picturePage);
    m_picture->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    pictureLayout->addWidget(m_picture, 1);
    m_media = new MediaWidget(picturePage);
    m_media->setAutoPlay(true);
    m_media->hide();
    pictureLayout->addWidget(m_media);
    m_pages->insertWidget(PicturePage, picturePage);

    auto *textPage = new QWidget(pages);
    auto *textLayout = bareLayout<QVBoxLayout>(textPage);
    m_text = new QPlainTextEdit(textPage);
    m_text->setReadOnly(true);
    m_text->setFrameShape(QFrame::NoFrame);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_text->document()->setDocumentMargin(16);
    textLayout->addWidget(m_text, 1);
    m_textNote = new Caption(i18nc("@info", "This is only the beginning of the file."), 12, textPage);
    m_textNote->setContentsMargins(20, 8, 20, 8);
    textLayout->addWidget(m_textNote);
    m_pages->insertWidget(TextPage, textPage);

    m_documentPage = new QWidget(pages);
    bareLayout<QVBoxLayout>(m_documentPage);
    m_pages->insertWidget(DocumentPage, m_documentPage);
}

void VbdQuickPreview::setItems(const KFileItemList &items)
{
    if (items.isEmpty()) {
        return;
    }
    const auto current = std::find(items.cbegin(), items.cend(), item());
    const bool isShown = isVisible() && current != items.cend() && current->entry() == item().entry();
    m_items = items;
    if (isShown) { // the view reports the selection a second time, or more files were selected
        m_index = int(current - items.cbegin());
        showDetails();
    } else {
        showItem(0);
    }
}

KFileItem VbdQuickPreview::item() const
{
    return m_items.value(m_index);
}

void VbdQuickPreview::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    if (!event->spontaneous()) {
        qApp->installEventFilter(this);
        m_loadTimer->start(50); // the window appears first, because the part of Okular takes a while to load
    }
}

void VbdQuickPreview::hideEvent(QHideEvent *event)
{
    if (!event->spontaneous()) {
        qApp->removeEventFilter(this);
        stop();
        saveWindowSize(this, SizeGroup);
    }
    QDialog::hideEvent(event);
}

void VbdQuickPreview::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    m_resizeTimer->start();
}

/** The text and the part of Okular use the arrow keys too, so the keys of the window have to be taken before them. */
bool VbdQuickPreview::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) {
        const auto *widget = qobject_cast<QWidget *>(object);
        auto *key = static_cast<QKeyEvent *>(event);
        if (widget && widget->window() == this && !(key->modifiers() & ~Qt::KeypadModifier)) {
            const QList<int> own{Qt::Key_Space, Qt::Key_Escape, Qt::Key_Return, Qt::Key_Enter, Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down};
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
                if (m_enterIsUsed) {
                    return true;
                }
                // Okular has a field to go to a page. It passes the key on to its parents after that, and they must not open the file
                if (const auto *field = qobject_cast<const QLineEdit *>(widget); field && field->isModified()) {
                    if (event->type() == QEvent::KeyPress) {
                        m_enterIsUsed = true;
                        QTimer::singleShot(0, this, [this] {
                            m_enterIsUsed = false;
                        });
                    }
                    return false;
                }
            }
            if (own.contains(key->key())) {
                key->accept();
                if (event->type() == QEvent::KeyPress) {
                    pressKey(key->key(), key->isAutoRepeat());
                }
                return true;
            }
        }
    }
    return QDialog::eventFilter(object, event);
}

bool VbdQuickPreview::pressKey(int key, bool isRepeated)
{
    switch (key) {
    case Qt::Key_Space:
    case Qt::Key_Escape:
        if (!isRepeated) { // Space may still be held down from opening the window
            hide();
        }
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (!isRepeated) {
            const KFileItem opened = item();
            hide();
            Q_EMIT openRequested(opened);
        }
        return true;
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
        if (m_items.size() > 1) {
            const bool isForward = key == Qt::Key_Down || key == (isRightToLeft() ? Qt::Key_Left : Qt::Key_Right);
            const int index = qBound(0, m_index + (isForward ? 1 : -1), int(m_items.size()) - 1);
            if (index != m_index) {
                showItem(index);
            }
        } else {
            Q_EMIT arrowPressed(key);
        }
        return true;
    default:
        return false;
    }
}

void VbdQuickPreview::showItem(int index)
{
    stop();
    m_index = index;
    m_facts.clear();
    const KFileItem item = this->item();
    m_name->setText(item.text());
    setWindowTitle(markedTitle(item.text()));

    auto *open = static_cast<QAbstractButton *>(m_open);
    const KService::Ptr app = item.isDir() ? KService::Ptr() : KApplicationTrader::preferredService(item.mimetype());
    open->setText(app ? i18nc("@action:button %1 is an app", "Open in %1", app->name()) : i18nc("@action:button", "Open"));
    open->updateGeometry();

    showDetails();
    if (isVisible()) {
        m_loadTimer->start(80);
    }
}

void VbdQuickPreview::showDetails()
{
    const KFileItem item = this->item();
    QStringList parts;
    if (m_items.size() > 1) {
        parts << i18nc("@info the number of the shown file, the number of all files", "%1 of %2", m_index + 1, m_items.size());
    }
    parts << item.mimeComment();
    if (item.isFile()) {
        parts << KFormat().formatByteSize(item.size());
    }
    parts << m_facts;
    m_details->setText(parts.join(QStringLiteral(" · ")));
}

void VbdQuickPreview::stop()
{
    ++m_generation;
    m_loadTimer->stop();
    m_outdatedTimer->stop();
    for (const auto &job : {m_pictureJob, m_folderJob}) {
        if (job) {
            job->disconnect(this);
            job->kill();
        }
    }
    m_picture->stopAnimatedImage();
    m_media->hide(); // it stops then
    m_media->clearUrl();
    if (m_document && !m_document->url().isEmpty()) {
        m_document->closeUrl();
    }
}

void VbdQuickPreview::loadContents()
{
    const KFileItem item = this->item();
    if (item.isNull() || !isVisible()) {
        return;
    }
    const QString type = item.mimetype();
    const bool isLocal = !item.localPath().isEmpty() && item.isReadable();

    if (item.isDir()) {
        loadPicture();
        if (isLocal) {
            KIO::DirectorySizeJob *job = KIO::directorySize(item.mostLocalUrl());
            m_folderJob = job;
            connect(job, &KJob::result, this, [this, job] {
                if (!job->error()) {
                    m_facts = {i18ncp("@info", "%1 file", "%1 files", job->totalFiles()), KFormat().formatByteSize(job->totalSize())};
                    showDetails();
                }
            });
        }
    } else if (type.startsWith(QLatin1String("video/")) || type.startsWith(QLatin1String("audio/"))) {
        loadMedia(type.startsWith(QLatin1String("video/")));
    } else if (type.startsWith(QLatin1String("image/")) && type != QLatin1String("image/vnd.djvu")) {
        loadPicture();
        if (isLocal) {
            if (PixmapViewer::isAnimatedMimeType(type)) {
                m_picture->setSizeHint(m_picture->size()); // the frames are made as big as this
                m_picture->setAnimatedImageFileName(item.localPath());
            }
            QtConcurrent::run(pictureSize, item.localPath()).then(this, [this, generation = m_generation](const QSize &size) {
                if (generation == m_generation && size.isValid()) {
                    m_facts = {i18nc("@info width and height of a picture", "%1 × %2", QString::number(size.width()), QString::number(size.height()))};
                    showDetails();
                }
            });
        }
    } else if (isLocal && isText(type)) {
        loadText();
    } else if (!isLocal || !loadDocument()) {
        loadPicture();
    }
}

void VbdQuickPreview::loadPicture()
{
    if (m_pictureJob) {
        m_pictureJob->disconnect(this);
        m_pictureJob->kill();
    }
    m_picture->show();
    m_pages->setCurrentIndex(PicturePage);
    m_outdatedTimer->start();

    const KFileItem item = this->item();
    m_pictureSize = m_picture->size();
    const QStringList plugins = KIO::PreviewJob::availablePlugins(); // also those that are off for the list of files
    auto *job = new KIO::PreviewJob({item}, m_pictureSize, &plugins);
    job->setScaleType(KIO::PreviewJob::ScaledAndCached);
    job->setIgnoreMaximumSize(item.isLocalFile());
    job->setDevicePixelRatio(devicePixelRatioF());
    m_pictureJob = job;
    connect(job, &KIO::PreviewJob::gotPreview, this, [this](const KFileItem &, const QPixmap &pixmap) {
        m_outdatedTimer->stop();
        m_picture->setPixmap(pixmap);
    });
    connect(job, &KIO::PreviewJob::failed, this, [this](const KFileItem &item) {
        m_outdatedTimer->stop();
        m_picture->setPixmap(QIcon::fromTheme(item.iconName(), QIcon::fromTheme(QStringLiteral("unknown"))).pixmap(QSize(128, 128), devicePixelRatioF()));
    });
}

void VbdQuickPreview::loadMedia(bool isVideo)
{
    if (isVideo) {
        m_pages->setCurrentIndex(PicturePage);
        m_picture->hide();
        m_media->setVideoSize(m_pages->currentWidget()->size());
    } else {
        loadPicture(); // the cover
    }
    m_media->show();
    m_media->setUrl(item().mostLocalUrl(), isVideo ? MediaWidget::Video : MediaWidget::Audio);
}

void VbdQuickPreview::loadText()
{
    const auto read = [](const QString &path) {
        QFile file(path);
        const QByteArray data = file.open(QIODevice::ReadOnly) ? file.read(MaxText) : QByteArray();
        return std::pair(data, file.atEnd());
    };
    QtConcurrent::run(read, item().localPath()).then(this, [this, generation = m_generation](const std::pair<QByteArray, bool> &result) {
        if (generation == m_generation) {
            showText(result.first, result.second);
        }
    });
}

void VbdQuickPreview::showText(const QByteArray &data, bool isWhole)
{
    if (data.isEmpty() || (data.contains('\0') && !QStringConverter::encodingForData(data))) {
        loadPicture(); // nothing to read, or not a text at all
        return;
    }
    const QString text = decoded(data, isWhole);
#if HAVE_SYNTAX_HIGHLIGHTING
    static KSyntaxHighlighting::Repository repository;
    if (!m_highlighter) {
        m_highlighter = new KSyntaxHighlighting::SyntaxHighlighter(m_text->document());
    }
    const auto lines = QStringView(text).split(QLatin1Char('\n'));
    const bool hasLongLine = std::any_of(lines.cbegin(), lines.cend(), [](QStringView line) {
        return line.size() > MaxHighlightedLine;
    });
    m_text->clear(); // or the old text would be highlighted once more
    m_highlighter->setTheme(repository.themeForPalette(m_text->palette()));
    m_highlighter->setDefinition(hasLongLine ? KSyntaxHighlighting::Definition() : repository.definitionForFileName(item().name()));
#endif
    m_text->setPlainText(text);
    m_textNote->setVisible(!isWhole);
    m_pages->setCurrentIndex(TextPage);
}

bool VbdQuickPreview::loadDocument()
{
    const KPluginMetaData part = documentPart(item().mimetype());
    if (!part.isValid()) {
        return false;
    }
    if (!m_document) {
        // Without the panels of Okular. "Print/Preview" has even less, but crashes with a document that Okular has shown before: it
        // restores the view mode with actions that only the other modes have
        m_document = KParts::PartLoader::instantiatePart<KParts::ReadOnlyPart>(part, m_documentPage, this, {QStringLiteral("ViewerWidget")}).plugin;
        if (!m_document) {
            return false;
        }
        m_documentPage->layout()->addWidget(m_document->widget());
        const auto children = m_document->widget()->findChildren<QWidget *>();
        for (QWidget *child : children) {
            if (child->inherits("PageViewMessage")) {
                child->setFixedSize(0, 0); // "Welcome", over the first page. It appears a moment later, so hide() is not enough
            }
        }
    }
    if (!m_document->openUrl(QUrl::fromLocalFile(item().localPath()))) {
        return false;
    }
    m_pages->setCurrentIndex(DocumentPage);
    return true;
}

#include "moc_vbdquickpreview.cpp"
