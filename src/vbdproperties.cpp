/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdproperties.h"

#include "settings/vbdicondialog.h"

#include "dolphinplacesmodelsingleton.h"

#include "settings/vbdsettingsrows.h"
#include "vbdopenwith.h"

#include <KApplicationTrader>
#include <KBuildSycocaProgressDialog>
#include <KDesktopFile>
#include <KDirNotify>
#include <KFilePlacesModel>
#include <KFormat>
#include <KIO/ChmodJob>
#include <KIO/DirectorySizeJob>
#include <KIO/FileSystemFreeSpaceJob>
#include <KIO/JobTracker>
#include <KIO/PreviewJob>
#include <KIO/StatJob>
#include <KIconButton>
#include <KJobTrackerInterface>
#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>
#include <KMountPoint>
#include <KPageWidget>
#include <KPageWidgetModel>
#include <KPropertiesDialog>
#include <KPropertiesDialogPlugin>
#include <KProtocolInfo>
#include <KSycoca>
#include <KUrlRequester>
#include <KUser>
#include <kio_version.h>

#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLineEdit>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QTextBlock>
#include <QTextEdit>
#include <QTreeWidget>
#include <QtMath>

using namespace VbdSettings;

namespace
{
constexpr int LabelWidth = 112, NavWidth = 160, PictureSize = 64;

/** Text that wraps anywhere: a path or a file name has no spaces, and a cut one is useless. */
class FlowText : public QTextEdit
{
public:
    explicit FlowText(const QString &text, QWidget *parent = nullptr)
        : QTextEdit(parent)
    {
        setFrameShape(QFrame::NoFrame);
        setAcceptRichText(false);
        setReadOnly(true);
        setTextInteractionFlags(Qt::TextSelectableByMouse);
        setFocusPolicy(Qt::ClickFocus);
        setTabChangesFocus(true);
        setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        document()->setDocumentMargin(0);
        QPalette colors = palette();
        colors.setColor(QPalette::Base, Qt::transparent);
        setPalette(colors);
        viewport()->setAutoFillBackground(false);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this, &FlowText::fit);
        setPlainText(text);
        fit();
    }

    int maximumLines = 0;

    void fit()
    {
        const int line = QFontMetrics(font()).lineSpacing();
        int height = qMax(line, qCeil(document()->size().height()));
        if (maximumLines > 0) {
            height = qMin(height, line * maximumLines + 1);
        }
        setFixedHeight(height + viewportMargins().top() + viewportMargins().bottom());
    }

protected:
    void changeEvent(QEvent *event) override
    {
        QTextEdit::changeEvent(event);
        if (event->type() == QEvent::FontChange) {
            fit();
        }
    }

    void wheelEvent(QWheelEvent *event) override
    {
        event->ignore(); // the page scrolls
    }
};

/** A name on the left, what it is on the right. */
class Fact : public QWidget
{
public:
    /** \a control is the part of \a content the title stands next to */
    Fact(const QString &title, QWidget *content, QWidget *button = nullptr, const QWidget *control = nullptr)
        : title(title)
    {
        const bool text = dynamic_cast<FlowText *>(content) || content->property("vbdText").toBool();
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(12, text ? 5 : 4, 12, text ? 5 : 4);
        layout->setSpacing(12);
        auto *name = new Caption(title, 13, this);
        name->setFixedWidth(LabelWidth);
        name->setBuddy(content);
        if (control) {
            name->setContentsMargins(0, (control->sizeHint().height() - name->sizeHint().height()) / 2, 0, 0);
        }
        layout->addWidget(name, 0, text ? Qt::AlignTop : Qt::AlignVCenter);
        layout->addWidget(content, 1, text ? Qt::AlignTop : Qt::Alignment());
        if (content->sizePolicy().horizontalPolicy() == QSizePolicy::Fixed) {
            layout->setAlignment(content, Qt::AlignLeading | Qt::AlignVCenter);
        }
        if (button) {
            layout->addWidget(button, 0, text ? Qt::AlignTop : Qt::AlignVCenter);
        }
        if (content->accessibleName().isEmpty()) {
            content->setAccessibleName(title);
        }
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    }

    const QString title;
};

/** The picture of the file. A click changes the icon, if it can be changed. */
class Picture : public PlainButton
{
public:
    explicit Picture(QWidget *parent)
        : PlainButton(parent)
    {
        setFixedSize(PictureSize + 12, PictureSize + 12);
        setEnabled(false);
        setFocusPolicy(Qt::NoFocus);
    }

    void setPicture(const QPixmap &picture, bool preview)
    {
        m_picture = picture;
        m_preview = preview;
        update();
    }

    void allow()
    {
        setEnabled(true);
        setFocusPolicy(Qt::StrongFocus);
        setToolTip(i18nc("@info:tooltip", "Change the icon"));
        setAccessibleName(toolTip());
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const bool hover = isEnabled() && underMouse();
        if (hover) {
            VbdMenu::plate(&painter, rect(), 8, VbdMenu::tint(this, isDown() ? 0.12 : 0.07));
        }
        const QSizeF size = m_picture.deviceIndependentSize().scaled(PictureSize, PictureSize, Qt::KeepAspectRatio);
        const QRectF place(QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), size);
        if (m_preview) {
            QPainterPath shape;
            shape.addRoundedRect(place, 6, 6);
            painter.save();
            painter.setClipPath(shape);
            painter.drawPixmap(place, m_picture, QRectF(m_picture.rect()));
            painter.restore();
        } else {
            painter.drawPixmap(place, m_picture, QRectF(m_picture.rect()));
        }
        if (hover || (isEnabled() && hasFocus())) {
            const QRect badge = QStyle::visualRect(layoutDirection(), rect(), QRect(width() - 26, height() - 26, 24, 24));
            VbdMenu::plate(&painter, badge, 6, palette().color(QPalette::Window), VbdMenu::tint(this, 0.2));
            paintIcon(&painter, QIcon::fromTheme(QStringLiteral("document-edit")), badge.topLeft() + QPoint(4, 4), VbdMenu::tint(this, 1));
        }
        paintRing(&painter, rect(), 8);
    }

private:
    QPixmap m_picture;
    bool m_preview = false;
};

/** How full the disk is, painted like in the places panel. */
class UsageBar : public QWidget
{
public:
    explicit UsageBar(QWidget *parent)
        : QWidget(parent)
    {
        setFixedHeight(6);
    }

    void setUsed(qreal used)
    {
        m_used = qBound(0.0, used, 1.0);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        VbdMenu::plate(&painter, rect(), 3, VbdMenu::tint(this, 0.1));
        if (m_used > 0) {
            const QRect part = QStyle::visualRect(layoutDirection(), rect(), QRect(0, 0, qMax(6, qRound(width() * m_used)), height()));
            const QColor accent = VbdMenu::styleColor("BorderFocus", palette().color(QPalette::Link));
            VbdMenu::plate(&painter, part, 3, m_used > 0.95 ? QColor(0xec, 0x64, 0x64) : m_used > 0.85 ? QColor(0xd4, 0x9b, 0x27) : accent);
        }
    }

private:
    qreal m_used = 0;
};

/** A small button with a picture. */
class IconButton : public PlainButton
{
public:
    IconButton(const QString &iconName, const QString &name)
        : PlainButton(nullptr)
        , m_icon(QIcon::fromTheme(iconName))
    {
        setFixedSize(28, 20);
        setToolTip(name);
        setAccessibleName(name);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (underMouse()) {
            VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, isDown() ? 0.14 : 0.08));
        }
        paintIcon(&painter, m_icon, QPointF(6, 2), VbdMenu::tint(this, underMouse() ? 1 : 0.7));
        paintRing(&painter, rect(), 6);
    }

private:
    QIcon m_icon;
};

/** A button for what cannot be undone. */
class DangerButton : public PlainButton
{
public:
    DangerButton(const QString &text, QWidget *parent)
        : PlainButton(parent)
    {
        setText(text);
        setFixedHeight(30);
    }

    QSize sizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(text()) + 28, 30);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool dark = palette().color(QPalette::Window).lightnessF() < 0.5;
        const QColor red = dark ? QColor(0xc4, 0x38, 0x38) : QColor(0xc4, 0x2b, 0x1c);
        VbdMenu::plate(&painter, rect(), 6, isDown() ? red.darker(115) : underMouse() ? red.lighter(108) : red);
        painter.setPen(Qt::white);
        painter.drawText(rect(), Qt::AlignCenter, text());
        paintRing(&painter, rect(), 6);
    }
};

QString sizeText(KIO::filesize_t size)
{
    // "24 KiB", not "24.0 KiB"
    return KFormat().formatByteSize(size).replace(QLocale().decimalPoint() + QLocale().zeroDigit() + QLatin1Char(' '), QStringLiteral(" "));
}

QString bytesText(KIO::filesize_t size)
{
    return i18ncp("@info the exact size", "%1 byte", "%1 bytes", size);
}

QString contentText(KIO::filesize_t files, KIO::filesize_t folders)
{
    if (!files && !folders) {
        return i18nc("@info an empty folder contains", "Nothing");
    }
    const QString filesText = i18ncp("@info", "%1 file", "%1 files", files);
    const QString foldersText = i18ncp("@info", "%1 folder", "%1 folders", folders);
    return !folders ? filesText : !files ? foldersText : i18nc("@info number of files, number of folders", "%1, %2", filesText, foldersText);
}

/** "Today, 14:07", "Nov 22, 2025, 15:36": the same shape as in the list of files, but never without the year. */
QString momentText(const QDateTime &moment)
{
    const QLocale locale;
    const QDate date = moment.date(), today = QDate::currentDate();
    const QString clock = locale.toString(moment.time(), QLocale::ShortFormat);
    if (date == today || date == today.addDays(-1)) {
        return i18nc("@info a day, a time", "%1, %2", KFormat(locale).formatRelativeDate(date, QLocale::ShortFormat), clock);
    }
    const bool monthFirst = locale.dateFormat(QLocale::ShortFormat).startsWith(QLatin1Char('M'));
    return i18nc("@info a day, a time", "%1, %2", locale.toString(date, monthFirst ? QStringLiteral("MMM d, yyyy") : QStringLiteral("d MMM yyyy")), clock);
}

template<typename T>
T *named(const QWidget *page, const char *name)
{
    return page->findChild<T *>(QLatin1String(name));
}

bool isControl(const QWidget *widget)
{
    return !qobject_cast<const QScrollBar *>(widget)
        && (qobject_cast<const QAbstractButton *>(widget) || qobject_cast<const QLineEdit *>(widget) || qobject_cast<const QComboBox *>(widget)
            || qobject_cast<const QAbstractItemView *>(widget) || qobject_cast<const QTextEdit *>(widget) || qobject_cast<const QPlainTextEdit *>(widget)
            || qobject_cast<const QAbstractSlider *>(widget) || qobject_cast<const QAbstractSpinBox *>(widget));
}

/** Whether the page has all these controls and no others. A newer KIO may add one, it must not get lost. */
bool hasExactly(const QWidget *page, const QStringList &names)
{
    for (const QString &name : names) {
        if (!page->findChild<QWidget *>(name)) {
            return false;
        }
    }
    const auto widgets = page->findChildren<QWidget *>();
    return std::none_of(widgets.cbegin(), widgets.cend(), [page, &names](const QWidget *widget) {
        if (!isControl(widget)) {
            return false;
        }
        for (; widget && widget != page; widget = widget->parentWidget()) { // or a part of a known control
            if (names.contains(widget->objectName())) {
                return false;
            }
        }
        return true;
    });
}

/** A scroll area asks for the least height of its widget, and that says nothing about the text which wraps in a narrow window. */
class Page : public QWidget
{
protected:
    bool event(QEvent *event) override
    {
        const bool result = QWidget::event(event);
        if ((event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest) && layout()) {
            const int height = layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(width()) : layout()->totalMinimumSize().height();
            if (height != minimumHeight()) {
                setMinimumHeight(height);
            }
        }
        return result;
    }
};

/** Everything that is set in a window of KIO, to see whether it has been changed. */
QStringList contents(const QWidget *window)
{
    QStringList result;
    const auto boxes = window->findChildren<QCheckBox *>();
    for (const QCheckBox *box : boxes) {
        result << QString::number(box->checkState());
    }
    const auto lists = window->findChildren<QTreeWidget *>();
    for (const QTreeWidget *list : lists) {
        for (int row = 0; row < list->topLevelItemCount(); ++row) {
            for (int column = 0; column < list->columnCount(); ++column) {
                const QTreeWidgetItem *item = list->topLevelItem(row);
                result << item->text(column) << QString::number(item->icon(column).isNull());
            }
        }
    }
    return result;
}

class Dresser : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        // KIO sets the minimum size at the end of its constructor: before that there is nothing to show yet
        if (event->type() == QEvent::Polish || event->type() == QEvent::Show) {
            auto *dialog = qobject_cast<KPropertiesDialog *>(object);
            if (dialog && dialog->minimumWidth() > 0 && !dialog->items().isEmpty() && qobject_cast<QBoxLayout *>(dialog->layout())
                && dialog->findChild<KPageWidget *>() && !dialog->findChild<VbdProperties *>(Qt::FindDirectChildrenOnly)) {
                new VbdProperties(dialog);
            } else if (event->type() == QEvent::Polish && !dialog) {
                VbdProperties::dressChild(object);
            }
        }
        return QObject::eventFilter(object, event);
    }
};
}

/** The name of the file, it is changed right here. */
class VbdProperties::NameField : public FlowText
{
public:
    NameField(const QString &text, QWidget *parent)
        : FlowText(text, parent)
    {
        setFont(pixelFont(this, 17, QFont::DemiBold));
        setViewportMargins(8, 5, 8, 5);
        maximumLines = 3;
        setAccessibleName(i18nc("@label:textbox", "Name"));
        fit();
    }

    void allow()
    {
        setReadOnly(false); // brings back the flags of an editor
        setFocusPolicy(Qt::StrongFocus);
        viewport()->setCursor(Qt::IBeamCursor);
        setAttribute(Qt::WA_Hover);
    }

    /**
     * QTextDocument starts a new paragraph at each of several characters and does not keep which one it was.
     * Each paragraph remembers it here, so that name() can give back exactly the same name.
     */
    void setName(const QString &name)
    {
        QString text = name;
        QString separators;
        for (QChar &letter : text) {
            if (startsParagraph(letter)) {
                separators += letter;
                letter = u'\n';
            }
        }
        setPlainText(text);
        QTextBlock block = document()->firstBlock();
        for (const QChar separator : std::as_const(separators)) {
            block = block.next();
            QTextBlockFormat format = block.blockFormat();
            format.setProperty(SeparatorProperty, int(separator.unicode()));
            QTextCursor(block).setBlockFormat(format);
        }
        document()->clearUndoRedoStacks();
    }

    /** Use it instead of toPlainText(), which turns no-break spaces into usual ones and rare separators into new lines. */
    QString name() const
    {
        QString result;
        for (QTextBlock block = document()->firstBlock(); block.isValid(); block = block.next()) {
            if (block.blockNumber() > 0) {
                const int separator = block.blockFormat().intProperty(SeparatorProperty);
                result += separator ? QChar(separator) : QChar(u'\n');
            }
            result += block.text();
        }
        return result;
    }

    /** Without the extension, as in the list of files. */
    void selectBase()
    {
        const QString name = this->name();
        const QString suffix = QMimeDatabase().suffixForFileName(name);
        QTextCursor cursor = textCursor();
        cursor.setPosition(0);
        cursor.setPosition(name.size() - (suffix.isEmpty() || folder ? 0 : suffix.size() + 1), QTextCursor::KeepAnchor);
        setTextCursor(cursor);
    }

    bool folder = false;

private:
    /** The property of a paragraph with the character that was between it and the one before. */
    static constexpr int SeparatorProperty = QTextFormat::UserProperty;

    /** The same characters as in QTextCursor::insertText(). U+FDD0 and U+FDD1 mark the borders of frames in Qt. */
    static bool startsParagraph(QChar letter)
    {
        return letter == u'\n' || letter == u'\r' || letter == QChar::ParagraphSeparator || letter == QChar(0xfdd0) || letter == QChar(0xfdd1);
    }

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Escape) {
            event->ignore(); // the window saves or closes
            return;
        }
        FlowText::keyPressEvent(event);
    }

    void insertFromMimeData(const QMimeData *source) override
    {
        textCursor().insertText(source->text().simplified());
    }

    void focusInEvent(QFocusEvent *event) override
    {
        FlowText::focusInEvent(event);
        if (event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason) {
            selectBase();
        }
        QWidget::update();
    }

    void focusOutEvent(QFocusEvent *event) override
    {
        FlowText::focusOutEvent(event);
        QWidget::update();
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::Paint) { // under the text, which is painted by the viewport
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const QColor field = KColorScheme(QPalette::Active, KColorScheme::View).background().color();
            if (!isReadOnly() && hasFocus()) {
                VbdMenu::plate(&painter, rect(), 6, field, VbdMenu::styleColor("BorderFocus", palette().color(QPalette::Highlight)), 1.5);
            } else if (!isReadOnly()) {
                VbdMenu::plate(&painter, rect(), 6, field, VbdMenu::tint(this, underMouse() ? 0.3 : 0.12));
            }
            return true;
        }
        return FlowText::event(event);
    }
};

void VbdProperties::dressChild(QObject *object)
{
    auto *dialog = qobject_cast<QDialog *>(object);
    if (!dialog || dialog->metaObject() != &QDialog::staticMetaObject || !dialog->parentWidget()) {
        return;
    }
    auto *own = dialog->parentWidget()->window()->findChild<VbdProperties *>(Qt::FindDirectChildrenOnly);
    if (!own) {
        return;
    }
    if (dialog->objectName() == QLatin1String("KPropertiesDesktopAdv")) {
        own->dressProgramDialog(dialog);
    } else if (own->m_accessRows && dialog->parentWidget() == own->m_dialog && !dialog->findChildren<QGroupBox *>().isEmpty()) {
        own->dressAccessDialog(dialog);
    }
}

void VbdProperties::install(QApplication *app)
{
    app->installEventFilter(new Dresser(app));
}

VbdProperties::VbdProperties(KPropertiesDialog *dialog)
    : QWidget(dialog)
    , m_dialog(dialog)
    , m_items(dialog->items())
    , m_isNew(!dialog->currentDir().isEmpty())
    , m_nav(new QButtonGroup(this))
{
    QLayout *outer = dialog->layout();
    for (int i = 0; i < outer->count(); ++i) {
        if (QWidget *widget = outer->itemAt(i)->widget()) {
            widget->hide();
        }
    }
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    static_cast<QBoxLayout *>(outer)->insertWidget(0, this, 1);

    const auto plugins = dialog->findChildren<KPropertiesDialogPlugin *>();
    for (KPropertiesDialogPlugin *plugin : plugins) {
        const QByteArray name = plugin->metaObject()->className();
        if (name.endsWith("KFilePropsPlugin")) {
            m_filePlugin = plugin;
        } else if (name.endsWith("KFilePermissionsPropsPlugin")) {
            m_accessPlugin = plugin;
        }
        connect(plugin, &KPropertiesDialogPlugin::changed, this, [this, plugin] {
            m_touched.insert(plugin);
            updateBar();
        });
        if (plugin->metaObject()->indexOfSignal("changesApplied()") >= 0) { // a private class of KIO
            connect(plugin, SIGNAL(changesApplied()), this, SLOT(checkSaving()));
        }
    }
    connect(dialog, &KPropertiesDialog::saveAs, this, [this](const QUrl &from, const QUrl &to) {
        if (m_barState == Bar::Saving && from != to && to == m_savedUrl) { // not renamed, KIO has told why
            QMetaObject::invokeMethod(this, &VbdProperties::stopSaving, Qt::QueuedConnection);
        }
    });

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    addHeader(layout);

    auto *body = new QHBoxLayout;
    body->setContentsMargins(8, 0, 0, 8);
    body->setSpacing(0);
    auto *card = new Card(this);
    card->setFixedWidth(NavWidth);
    m_navCard = card;
    m_navLayout = new QVBoxLayout(card);
    m_navLayout->setContentsMargins(4, 4, 4, 4);
    m_navLayout->setSpacing(0);
    m_navLayout->addStretch(1);
    body->addWidget(card);
    m_stack = new QStackedWidget(this);
    body->addWidget(m_stack, 1);
    layout->addLayout(body, 1);
    connect(m_nav, &QButtonGroup::idClicked, m_stack, &QStackedWidget::setCurrentIndex);
    addPages();
    addBar(layout);

    // Enter must not press a button nobody looks at
    const auto buttons = dialog->findChildren<QPushButton *>();
    for (QPushButton *button : buttons) {
        button->setAutoDefault(false);
        button->setDefault(false);
    }
    m_barSave->setDefault(true);

    auto *rename = new QShortcut(Qt::Key_F2, this);
    connect(rename, &QShortcut::activated, this, [this] {
        if (!m_name->isReadOnly()) {
            m_name->setFocus(Qt::OtherFocusReason);
            m_name->selectBase();
        }
    });

    dialog->installEventFilter(this);
    dialog->setWindowTitle(markedTitle(dialog->windowTitle()));
    dialog->setMinimumSize(500, 380);
    QSize size(660, 640);
    if (const QScreen *screen = dialog->screen()) {
        size = size.boundedTo(screen->availableSize() - QSize(24, 24));
    }
    dialog->resize(size);
    if (!m_sections.isEmpty()) {
        const Section *shown = &m_sections.constFirst();
        for (const Section &section : std::as_const(m_sections)) {
            if (m_isNew && (section.id == QLatin1String("program") || section.id == QLatin1String("link"))) {
                shown = &section; // a new link has to be filled in first of all
            }
        }
        shown->button->setChecked(true);
        m_stack->setCurrentWidget(shown->area);
        shown->button->setFocus(Qt::MouseFocusReason);
    }
    updateBar();
}

VbdProperties::~VbdProperties()
{
    if (m_sizeJob) {
        m_sizeJob->kill();
    }
}

// ---- The frame of the window

void VbdProperties::addHeader(QVBoxLayout *layout)
{
    auto *header = new Header(this);
    auto *line = new QHBoxLayout(header);
    line->setContentsMargins(14, 10, 6, 10);
    line->setSpacing(8);
    auto *picture = new Picture(header);
    m_icon = picture;
    line->addWidget(picture, 0, Qt::AlignTop);

    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    texts->setContentsMargins(0, 10, 0, 0);
    const KFileItem first = m_items.first();
    QString name = m_isNew ? m_dialog->defaultName() : KIO::decodeFileName(first.name());
    if (first.url().scheme() == QLatin1String("trash") && !first.text().isEmpty()) {
        name = first.text(); // the trash adds a number to the real name
    }
    if (m_items.count() > 1) {
        name = i18ncp("@title several files and folders are selected", "%1 item", "%1 items", m_items.count());
        const auto folders = std::count_if(m_items.cbegin(), m_items.cend(), [](const KFileItem &item) {
            return item.isDir() && !item.isLink();
        });
        if (!folders || folders == m_items.count()) {
            name = contentText(m_items.count() - folders, folders);
        } else {
            m_summary = contentText(m_items.count() - folders, folders);
        }
    } else if (name.isEmpty() || name == QLatin1String(".")) {
        name = first.url().toDisplayString(QUrl::PreferLocalFile);
        if (!first.isLocalFile()) { // "Trash" and not "trash:/"
            const KFilePlacesModel *places = DolphinPlacesModelSingleton::instance().placesModel();
            const QModelIndex place = places->closestItem(first.url());
            if (place.isValid() && places->url(place).matches(first.url(), QUrl::StripTrailingSlash)) {
                name = places->text(place);
            }
        }
    }
    m_name = new NameField(name, header);
    m_name->setMaximumWidth(ContentWidth);
    texts->addWidget(m_name);
    m_subtitle = new Caption(QString(), 13, header);
    m_subtitle->setContentsMargins(8, 0, 8, 0);
    texts->addWidget(m_subtitle);
    texts->addStretch(1);
    line->addLayout(texts, 1);
    if (hasOwnHeader()) {
        auto *close = new CloseButton(header);
        close->setAccessibleName(i18nc("@action:button", "Close"));
        connect(close, &QAbstractButton::clicked, m_dialog, &QWidget::close);
        line->addWidget(close, 0, Qt::AlignTop);
    }
    layout->addWidget(header);

    m_oldName = name;
    m_name->folder = first.isDir();
    if (m_items.count() == 1) {
        const auto [url, local] = first.isMostLocalUrl();
        m_isBroken = first.isLink() && local && !QFileInfo::exists(url.toLocalFile());
        m_summary = m_isBroken ? i18nc("@info", "Link that leads nowhere")
            : first.isLink()   ? i18nc("@info %1 is a type of file", "Link · %1", first.mimeComment())
                               : first.mimeComment();
    }
    for (const KFileItem &item : m_items) {
        m_hasFolders |= item.isDir() && !item.isLink();
    }
    loadPicture();
}

void VbdProperties::addBar(QVBoxLayout *layout)
{
    m_bar = new QWidget(this);
    m_bar->setObjectName(QStringLiteral("vbdPropertiesBar"));
    auto *line = new QHBoxLayout(m_bar);
    line->setContentsMargins(20, 4, 16, 12);
    line->setSpacing(8);
    m_barText = new QLabel(m_bar);
    m_barText->setWordWrap(true);
    line->addWidget(m_barText, 1);
    m_barBack = new FootButton(QString(), m_bar);
    m_barBack->setFixedHeight(30);
    m_barBack->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    line->addWidget(m_barBack);
    m_barDanger = new DangerButton(i18nc("@action:button change the access of all files inside", "Change everything"), m_bar);
    line->addWidget(m_barDanger);
    m_barSave = new QPushButton(m_isNew ? i18nc("@action:button", "Create") : i18nc("@action:button", "Save"), m_bar);
    line->addWidget(m_barSave);
    m_bar->hide();
    layout->addWidget(m_bar);

    connect(m_barSave, &QAbstractButton::clicked, this, &VbdProperties::save);
    connect(m_barDanger, &QAbstractButton::clicked, this, &VbdProperties::apply);
    connect(m_barBack, &QAbstractButton::clicked, this, [this] {
        if (m_barState == Bar::AskRecursive) {
            setBar(Bar::Edited);
        } else {
            m_closing = true;
            m_dialog->close();
        }
    });
}

void VbdProperties::setBar(Bar bar)
{
    m_barState = bar;
    switch (bar) {
    case Bar::Hidden:
        break;
    case Bar::Edited:
        m_barText->setText(m_isNew ? QString() : i18nc("@info:status", "Changes are not saved yet"));
        m_barBack->setText(i18nc("@action:button", "Cancel"));
        break;
    case Bar::AskRecursive:
        m_barText->setText(
            i18nc("@info %1 lists who may do what", "All files and folders inside will get the same access: %1. This cannot be undone.", accessSummary()));
        m_barBack->setText(i18nc("@action:button", "Back"));
        break;
    case Bar::AskClose:
        m_barText->setText(i18nc("@info", "Save the changes before closing?"));
        m_barBack->setText(i18nc("@action:button", "Don't save"));
        break;
    case Bar::Saving:
        m_barText->setText(i18nc("@info:status", "Saving…"));
        m_barBack->setText(i18nc("@action:button", "Close"));
        break;
    }
    m_barBack->updateGeometry();
    m_barDanger->setVisible(bar == Bar::AskRecursive);
    m_barSave->setVisible(bar != Bar::AskRecursive);
    m_barSave->setEnabled(bar != Bar::Saving && !(m_sourceName && m_sourceName->text().trimmed().isEmpty()));
    m_bar->setVisible(bar != Bar::Hidden);
    if (bar == Bar::AskRecursive) {
        m_barBack->setFocus(Qt::OtherFocusReason); // Enter goes back, not on
    } else if (bar == Bar::AskClose) {
        m_barSave->setFocus(Qt::OtherFocusReason);
    }
}

void VbdProperties::updateBar()
{
    if (m_bar && m_barState != Bar::Saving) {
        setBar(isModified() ? Bar::Edited : Bar::Hidden);
    }
}

VbdProperties::Section &VbdProperties::section(const QString &id, const QString &title, const QString &iconName)
{
    auto *button = new NavButton(title, iconName, this);
    m_nav->addButton(button, m_sections.size());
    m_navLayout->insertWidget(m_sections.size(), button);
    auto *area = new QScrollArea(m_stack);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    area->setFocusPolicy(Qt::NoFocus);
    area->viewport()->setAutoFillBackground(false);
    auto *page = new Page;
    page->setAutoFillBackground(false);
    page->setMaximumWidth(ContentWidth);
    auto *column = new QVBoxLayout(page); // an alignment instead of the stretch would cut the wrapped text
    column->setContentsMargins(12, 0, 16, 12);
    column->setSpacing(0);
    auto *layout = new QVBoxLayout;
    layout->setSpacing(0);
    column->addLayout(layout);
    column->addStretch(0);
    area->setWidget(page);
    area->setAlignment(Qt::AlignLeading | Qt::AlignTop);
    m_stack->addWidget(area);
    m_sections << Section{id, button, area, layout};
    if (m_sections.size() == 1) {
        button->setChecked(true);
    }
    return m_sections.last();
}

static QLabel *addTitle(QVBoxLayout *layout, const QString &text)
{
    auto *title = new QLabel(text);
    title->setFont(pixelFont(title, 13, QFont::DemiBold));
    title->setContentsMargins(12, layout->count() ? 16 : 6, 12, 4);
    layout->addWidget(title);
    return title;
}

static Caption *addHint(QVBoxLayout *layout, const QString &text)
{
    auto *hint = new Caption(text, 12, nullptr);
    hint->setContentsMargins(12, 2, 12, 6);
    layout->addWidget(hint);
    return hint;
}

// ---- The pages

void VbdProperties::addPages()
{
    const auto *model = qobject_cast<KPageWidgetModel *>(m_dialog->findChild<KPageWidget *>()->model());
    if (!model) {
        return;
    }
    for (int row = 0; row < model->rowCount(); ++row) {
        KPageWidgetItem *item = model->item(model->index(row, 0));
        QWidget *page = item->widget();
        const auto known = [item] {
            item->setProperty("vbdKnown", true);
        };
        if (named<QLineEdit>(page, "fileNameLineEdit")) {
            if (named<QLabel>(page, "typeLabel") && named<QLabel>(page, "mimeCommentLabel") && named<QLabel>(page, "magicMimeCommentLabel")
                && named<QLabel>(page, "defaultHandlerLabel") && named<KIconButton>(page, "iconButton")
                && named<KMessageWidget>(page, "symlinkTargetMessageWidget")
                && hasExactly(page,
                              {QStringLiteral("iconButton"),
                               QStringLiteral("fileNameLineEdit"),
                               QStringLiteral("configureMimeBtn"),
                               QStringLiteral("calculateSizeBtn"),
                               QStringLiteral("stopCalculateSizeBtn"),
                               QStringLiteral("sizeDetailsBtn"),
                               QStringLiteral("symlinkTargetEdit"),
                               QStringLiteral("symlinkTargetOpenDir"),
                               QStringLiteral("symlinkTargetMessageWidget")})) {
                known();
                fillGeneral(page);
            } else {
                addRaw(item, i18nc("@title:tab", "General"), QStringLiteral("documentinfo"));
            }
        } else if (m_accessPlugin && !m_accessRows && readAccess(page)) {
            known();
            fillAccess(page);
        } else if (hasExactly(page,
                              {QStringLiteral("lineEdit"),
                               QStringLiteral("pasteButton"),
                               QStringLiteral("md5Button"),
                               QStringLiteral("md5LineEdit"),
                               QStringLiteral("md5CopyButton"),
                               QStringLiteral("sha1Button"),
                               QStringLiteral("sha1LineEdit"),
                               QStringLiteral("sha1CopyButton"),
                               QStringLiteral("sha256Button"),
                               QStringLiteral("sha256LineEdit"),
                               QStringLiteral("sha256CopyButton"),
                               QStringLiteral("sha512Button"),
                               QStringLiteral("sha512LineEdit"),
                               QStringLiteral("sha512CopyButton")})
                   && named<QLabel>(page, "feedbackLabel")) {
            known();
            fillChecksums(page);
        } else if (hasExactly(page,
                              {QStringLiteral("nameEdit"),
                               QStringLiteral("genNameEdit"),
                               QStringLiteral("commentEdit"),
                               QStringLiteral("envarsEdit"),
                               QStringLiteral("programEdit"),
                               QStringLiteral("browseButton"),
                               QStringLiteral("argumentsEdit"),
                               QStringLiteral("pathEdit"),
                               QStringLiteral("filetypeList"),
                               QStringLiteral("addFiletypeButton"),
                               QStringLiteral("delFiletypeButton"),
                               QStringLiteral("advancedButton")})
                   && named<QTreeWidget>(page, "filetypeList")) {
            known();
            fillApplication(page);
        } else if (named<QLabel>(page, "Label_1") && page->findChildren<KUrlRequester *>().size() == 1) {
            known();
            fillLink(page);
        } else {
            addRaw(item, KLocalizedString::removeAcceleratorMarker(item->name()), QStringLiteral("description"));
        }
    }
    // a plugin may add or take away its page later, and the old list of pages then gathers all of them again
    connect(model, &QAbstractItemModel::layoutChanged, this, &VbdProperties::syncRaw, Qt::QueuedConnection);
}

void VbdProperties::addRaw(KPageWidgetItem *item, const QString &title, const QString &iconName)
{
    Section &place = section({}, title, iconName);
    place.raw = item;
    auto *column = static_cast<QVBoxLayout *>(place.area->widget()->layout());
    column->setContentsMargins(24, 6, 28, 16);
    column->setStretchFactor(place.layout, 1); // the page may want to fill the window
    place.layout->addWidget(item->widget());
    item->widget()->show();
}

void VbdProperties::syncRaw()
{
    const auto *model = qobject_cast<KPageWidgetModel *>(m_dialog->findChild<KPageWidget *>()->model());
    QSet<KPageWidgetItem *> pages;
    for (int row = 0; row < model->rowCount(); ++row) {
        pages.insert(model->item(model->index(row, 0)));
    }
    for (Section &place : m_sections) {
        if (place.raw && !pages.contains(place.raw)) {
            place.raw = nullptr;
            place.button->hide();
            if (place.button->isChecked()) {
                m_sections.constFirst().button->click();
            }
        } else if (place.raw) {
            pages.remove(place.raw);
            if (!place.area->isAncestorOf(place.raw->widget())) {
                place.layout->addWidget(place.raw->widget());
                place.raw->widget()->show();
            }
        }
    }
    for (KPageWidgetItem *item : std::as_const(pages)) {
        if (!item->property("vbdKnown").toBool()) {
            addRaw(item, KLocalizedString::removeAcceleratorMarker(item->name()), QStringLiteral("description"));
        }
    }
}

// ---- General

void VbdProperties::fillGeneral(QWidget *page)
{
    QVBoxLayout *layout = section(QStringLiteral("general"), i18nc("@title:tab", "General"), QStringLiteral("documentinfo")).layout;
    const KFileItem first = m_items.first();
    const bool single = m_items.count() == 1;
    const bool trash = first.url().scheme() == QLatin1String("trash");

    // the name
    m_sourceName = named<QLineEdit>(page, "fileNameLineEdit");
    if (m_sourceName->isHidden()) {
        m_sourceName = nullptr;
    } else {
        m_oldName = m_sourceName->text();
        m_name->setName(m_oldName);
        m_name->setPlaceholderText(m_sourceName->placeholderText());
        m_name->allow();
        const QString suffix = QStringLiteral(".desktop");
        const bool hidden = (m_isNew ? m_dialog->defaultName() : first.name()).endsWith(suffix) && !m_oldName.endsWith(suffix);
        const auto send = [this, suffix, hidden] {
            QString name = m_name->name();
            // KIO cuts the spaces at the end too. An old name that has them stays as it is until the user changes it
            while (!name.isEmpty() && name.back().isSpace() && (m_isNew || name != m_oldName)) {
                name.chop(1);
            }
            // the extension is not shown, and KIO gives it back only to programs: a link would lose it
            const bool lost = hidden && !name.isEmpty() && !name.endsWith(suffix) && (m_isNew || name != m_oldName);
            m_sourceName->setText(lost ? name + suffix : name);
        };
        connect(m_name, &QTextEdit::textChanged, this, send);
        if (m_isNew) {
            send();
        }
    }

    // the icon
    m_sourceIcon = named<QWidget>(page, "iconButton");
    if (!m_sourceIcon->isHidden()) {
        static_cast<Picture *>(m_icon)->allow();
        const bool folder = first.isDir();
        connect(m_icon, &QAbstractButton::clicked, this, [this, folder] {
            const auto choose = [this] {
                VbdIconDialog::choose(m_dialog, static_cast<KIconButton *>(m_sourceIcon)->icon(), [this](const QString &icon) {
                    changeIcon(icon);
                });
            };
            const QString file = m_items.first().isMostLocalUrl().url.toLocalFile() + QLatin1String("/.directory");
            if (!folder || !QFile::exists(file) || KDesktopFile(file).readIcon().isEmpty()) {
                choose();
                return;
            }
            auto *menu = new QMenu(m_icon);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->addAction(QIcon::fromTheme(QStringLiteral("document-edit")), i18nc("@action:inmenu", "Choose another icon…"), this, choose);
            menu->addAction(QIcon::fromTheme(QStringLiteral("edit-reset")), i18nc("@action:inmenu", "Bring back the usual icon"), this, [this] {
                changeIcon(QString());
            });
            menu->popup(m_icon->mapToGlobal(QPoint(0, m_icon->height() + 4)));
        });
    }

    // the type
    if (!m_isBroken && !named<QLabel>(page, "typeLabel")->isHidden()) {
        auto *type = new FlowText(named<QLabel>(page, "mimeCommentLabel")->text());
        type->setToolTip(first.mimetype());
        layout->addWidget(new Fact(i18nc("@label", "Type"), type));
    }
    if (const auto *inside = named<QLabel>(page, "magicMimeCommentLabel"); !inside->isHidden() && !first.isDesktopFile() && first.size() > 0) {
        auto *text = new FlowText(inside->text());
        text->setToolTip(i18nc("@info:tooltip", "The name of the file says one thing, what is written in it says another"));
        layout->addWidget(new Fact(i18nc("@label the real type of the contents", "Inside it is"), text));
    }

    // where it is
    const QString trashPlace = i18nc("@info the place of a file", "Trash");
    if (single) {
        const QUrl url = m_isNew ? m_dialog->currentDir() : first.url().adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
        const QString place = trash ? trashPlace : url.toDisplayString(QUrl::PreferLocalFile);
        if (!place.isEmpty() && first.url().path() != QLatin1String("/")) {
            IconButton *copy = nullptr;
            if (!trash && !m_isNew) {
                copy = new IconButton(QStringLiteral("edit-copy"), i18nc("@action:button", "Copy the path"));
                connect(copy, &QAbstractButton::clicked, this, [this] {
                    QApplication::clipboard()->setText(m_dialog->url().toDisplayString(QUrl::PreferLocalFile));
                });
            }
            layout->addWidget(new Fact(i18nc("@label where the file is", "Location"), new FlowText(place), copy));
        }
    } else {
        const QUrl place = first.url().adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
        const bool same = std::all_of(m_items.cbegin(), m_items.cend(), [&place](const KFileItem &item) {
            return item.url().adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash) == place;
        });
        layout->addWidget(new Fact(i18nc("@label where the files are", "Location"),
                                   new FlowText(trash      ? trashPlace
                                                    : same ? place.toDisplayString(QUrl::PreferLocalFile)
                                                           : i18nc("@info", "Different folders"))));
    }

    // what a link leads to
    if (auto *target = named<QLineEdit>(page, "symlinkTargetEdit"); !target->isHidden()) {
        m_linkTarget = target;
        m_oldLinkTarget = target->text();
        auto *open = named<QPushButton>(page, "symlinkTargetOpenDir");
        open->setText(i18nc("@action:button show the file a link leads to", "Show"));
        open->setIcon(QIcon());
        layout->addWidget(new Fact(i18nc("@label the target of a link", "Leads to"), target, open));
        layout->addWidget(named<QWidget>(page, "symlinkTargetMessageWidget"));
        // the page itself follows only its button "Show"
        connect(target, &QLineEdit::textChanged, this, &VbdProperties::updateBar);
        if (m_isBroken) {
            addHint(layout, i18nc("@info", "There is nothing at this address any more"))->setContentsMargins(12 + LabelWidth + 12, 0, 12, 6);
        }
    }

    // the program
    if (!named<QLabel>(page, "typeLabel")->isHidden() && !named<QLabel>(page, "defaultHandlerLabel")->isHidden() && !m_hasFolders && !m_isBroken) {
        m_fileType = named<QPushButton>(page, "configureMimeBtn");
        const bool allowed = !m_fileType->isHidden();
        if (first.mimetype() == QLatin1String("application/octet-stream")) {
            auto *create = new FootButton(i18nc("@action:button", "Describe this type of files…"), nullptr);
            create->setEnabled(allowed);
            create->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            connect(create, &QAbstractButton::clicked, m_fileType, &QAbstractButton::click);
            layout->addWidget(new Fact(i18nc("@label the program a file opens with", "Opens with"), create));
        } else {
            m_openWith = new QComboBox;
            m_openWith->setEnabled(allowed);
            m_openWith->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            m_openWith->setPlaceholderText(i18nc("@item:inlistbox no program is chosen", "Not chosen"));
            fillOpenWith();
            connect(KSycoca::self(), &KSycoca::databaseChanged, this, &VbdProperties::fillOpenWith);
            connect(m_openWith, &QComboBox::activated, this, [this, mime = first.mimetype()](int index) {
                const QString id = m_openWith->itemData(index).toString();
                KService::Ptr service;
                if (id == QLatin1String("?type")) {
                    m_fileType->click();
                } else if (id == QLatin1String("?other")) {
                    auto *other = new VbdOpenWithDialog({}, mime, m_dialog);
                    other->setAttribute(Qt::WA_DeleteOnClose);
                    connect(other, &QDialog::accepted, this, &VbdProperties::fillOpenWith);
                    other->open();
                } else if ((service = KService::serviceByStorageId(id))) {
                    KApplicationTrader::setPreferredService(mime, service);
                    KBuildSycocaProgressDialog::rebuildKSycoca(m_dialog);
                }
                fillOpenWith();
            });
            auto *box = new QWidget;
            auto *column = new QVBoxLayout(box);
            column->setContentsMargins(0, 0, 0, 0);
            column->setSpacing(2);
            column->addWidget(m_openWith);
            column->addWidget(new Caption(i18nc("@info", "Applies to all files of this type at once"), 12, box));
            box->setFocusProxy(m_openWith);
            m_openWith->setAccessibleName(i18nc("@label the program a file opens with", "Opens with"));
            box->setProperty("vbdText", true);
            layout->addWidget(new Fact(i18nc("@label the program a file opens with", "Opens with"), box, nullptr, m_openWith));
        }
    }

    fillSize(layout);
    if (auto *explore = named<QPushButton>(page, "sizeDetailsBtn"); m_sizeButton && !explore->isHidden()) {
        auto *button = new FootButton(i18nc("@action:button opens a program with a map of the disk", "What takes the space"), nullptr);
        button->setToolTip(explore->text());
        button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        connect(button, &QAbstractButton::clicked, explore, &QAbstractButton::click);
        static_cast<QHBoxLayout *>(m_sizeButton->parentWidget()->layout())->insertWidget(1, button);
    }
    // the size is counted here, twice is too much
    named<QPushButton>(page, "stopCalculateSizeBtn")->click();

    // the dates
    if (single && !m_isNew) {
        const std::pair<KFileItem::FileTimes, QString> times[] = {
            {KFileItem::ModificationTime, i18nc("@label a date", "Changed")},
            {KFileItem::CreationTime, i18nc("@label a date", "Created")},
            {KFileItem::AccessTime, i18nc("@label a date", "Last opened")},
        };
        bool titled = false;
        for (const auto &[kind, title] : times) {
            const QDateTime moment = first.time(kind);
            if (!moment.isValid()) {
                continue;
            }
            if (!titled) {
                addTitle(layout, i18nc("@title:group", "Dates"));
                titled = true;
            }
            auto *text = new FlowText(momentText(moment));
            text->setToolTip(QLocale().toString(moment, QLocale::LongFormat));
            layout->addWidget(new Fact(title, text));
        }
    }

    // what only this kind of place knows, for example where a file in the trash comes from
    const auto fields = KProtocolInfo::extraFields(first.url());
    if (single && !fields.isEmpty()) {
        bool titled = false;
        for (int i = 0; i < fields.count(); ++i) {
            QString text = first.entry().stringValue(KIO::UDSEntry::UDS_EXTRA + i);
            if (fields.at(i).type == KProtocolInfo::ExtraField::Invalid || text.isEmpty()) {
                continue;
            }
            if (fields.at(i).type == KProtocolInfo::ExtraField::DateTime) {
                const QDateTime moment = QDateTime::fromString(text, Qt::ISODate);
                if (!moment.isValid()) {
                    continue;
                }
                text = momentText(moment);
            }
            if (!titled) {
                addTitle(layout, trash ? i18nc("@title:group", "Before it was deleted") : i18nc("@title:group", "More"));
                titled = true;
            }
            layout->addWidget(new Fact(fields.at(i).name, new FlowText(text)));
        }
    }

    if (m_hasFolders) {
        fillDisk(layout);
    }
}

void VbdProperties::fillOpenWith()
{
    const QString mime = m_items.first().mimetype();
    const QSignalBlocker blocker(m_openWith);
    const KService::Ptr current = KApplicationTrader::preferredService(mime);
    KService::List programs = KApplicationTrader::queryByMimeType(mime);
    if (current && std::none_of(programs.cbegin(), programs.cend(), [&current](const KService::Ptr &program) {
            return program->storageId() == current->storageId();
        })) {
        programs.prepend(current);
    }
    m_openWith->clear();
    for (const KService::Ptr &program : std::as_const(programs)) {
        m_openWith->addItem(QIcon::fromTheme(program->icon()), program->name(), program->storageId());
    }
    if (!programs.isEmpty()) {
        m_openWith->insertSeparator(m_openWith->count());
    }
    m_openWith->addItem(i18nc("@item:inlistbox", "Another program…"), QStringLiteral("?other"));
    m_openWith->addItem(i18nc("@item:inlistbox", "All settings of this type…"), QStringLiteral("?type"));
    m_openWith->setCurrentIndex(current ? m_openWith->findData(current->storageId()) : -1);
}

void VbdProperties::fillSize(QVBoxLayout *layout)
{
    auto *box = new QWidget;
    box->setProperty("vbdText", true);
    auto *column = new QVBoxLayout(box);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(2);
    auto *size = new FlowText(QString());
    column->addWidget(size);
    auto *note = new Caption(QString(), 12, box);
    note->setTextInteractionFlags(Qt::TextSelectableByMouse);
    column->addWidget(note);
    layout->addWidget(new Fact(i18nc("@label", "Size"), box));

    FlowText *inside = nullptr;
    Fact *insideRow = nullptr;
    if (m_hasFolders) {
        inside = new FlowText(QString());
        insideRow = new Fact(i18nc("@label number of files in a folder", "Contains"), inside);
        layout->addWidget(insideRow);

        auto *buttons = new QWidget;
        auto *line = new QHBoxLayout(buttons);
        m_sizeLine = line;
        line->setContentsMargins(12 + LabelWidth + 12, 4, 12, 4);
        line->setSpacing(8);
        m_sizeButton = new FootButton(QString(), buttons);
        m_sizeButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        connect(m_sizeButton, &QAbstractButton::clicked, this, [this] {
            if (m_sizeJob) {
                showSize(false);
                m_sizeJob->kill();
                m_sizeJob = nullptr;
                m_sizeButton->setText(i18nc("@action:button", "Count again"));
                m_sizeButton->updateGeometry();
            } else {
                countSize();
            }
        });
        line->addWidget(m_sizeButton);
        line->addStretch(1);
        layout->addWidget(buttons);
    }
    m_writeSize = [size, note, inside, insideRow](const QString &text, const QString &exact, const QString &content) {
        size->setPlainText(text);
        note->setText(exact);
        note->setVisible(!exact.isEmpty());
        if (insideRow) {
            inside->setPlainText(content);
            insideRow->setVisible(!content.isEmpty());
        }
    };

    if (m_hasFolders) {
        // like KIO: at once, but not for a whole disk and not over the network
        const bool now = std::all_of(m_items.cbegin(), m_items.cend(), [](const KFileItem &item) {
            const auto [url, local] = item.isMostLocalUrl();
            return local && url.path() != QLatin1String("/");
        });
        if (now) {
            countSize();
        } else {
            m_writeSize(i18nc("@info", "Not counted"), QString(), i18nc("@info", "Not counted"));
            m_sizeButton->setText(i18nc("@action:button", "Count"));
        }
        showSubtitle();
        return;
    }

    KIO::filesize_t total = 0;
    for (const KFileItem &item : m_items) {
        total += item.size();
    }
    m_sizeText = sizeText(total);
    const QString exact = total >= 1024 ? bytesText(total) : QString();
    m_writeSize(m_sizeText, exact, QString());
#if KIO_VERSION >= QT_VERSION_CHECK(6, 30, 0)
    const KFileItem first = m_items.first();
    if (m_items.count() == 1 && !first.isLink() && total > 0) {
        KIO::StatJob *job = KIO::stat(first.isMostLocalUrl().url, KIO::StatJob::SourceSide, KIO::StatSizeOnDisk, KIO::HideProgressInfo);
        connect(job, &KJob::result, this, [this, job, exact] {
            if (!job->error() && job->statResult().contains(KIO::UDSEntry::UDS_SIZE_ON_DISK)) {
                const QString disk = sizeText(job->statResult().numberValue(KIO::UDSEntry::UDS_SIZE_ON_DISK));
                m_writeSize(m_sizeText,
                            exact.isEmpty() ? i18nc("@info", "%1 on the disk", disk)
                                            : i18nc("@info exact size, size on the disk", "%1, %2 on the disk", exact, disk),
                            QString());
            }
        });
    }
#endif
    showSubtitle();
}

void VbdProperties::countSize()
{
    m_sizeJob = KIO::directorySize(m_items);
    m_sizeButton->setText(i18nc("@action:button stop counting the size", "Stop"));
    m_sizeButton->updateGeometry();
    // the row with the number of files stays in its place, or the button "Stop" would jump away from the pointer
    m_writeSize(i18nc("@info:status", "Counting…"), QString(), QStringLiteral("…"));
    auto *timer = new QTimer(m_sizeJob);
    connect(timer, &QTimer::timeout, this, [this] {
        m_writeSize(i18nc("@info:status %1 is a size", "Counting… %1", sizeText(m_sizeJob->totalSize())),
                    QString(),
                    contentText(m_sizeJob->totalFiles(), m_sizeJob->totalSubdirs()));
    });
    timer->start(300);
    connect(m_sizeJob, &KJob::result, this, [this](KJob *job) {
        if (job->error()) {
            m_writeSize(job->errorString(), QString(), QString());
        } else {
            showSize(true);
        }
        m_sizeJob = nullptr;
        m_sizeButton->setText(i18nc("@action:button", "Count again"));
        m_sizeButton->updateGeometry();
    });
}

void VbdProperties::showSize(bool finished)
{
    const KIO::filesize_t total = m_sizeJob->totalSize();
    QString note = total >= 1024 ? bytesText(total) : QString();
#if KIO_VERSION >= QT_VERSION_CHECK(6, 30, 0)
    if (const auto disk = m_sizeJob->totalSizeOnDisk(); finished && disk && total > 0) {
        note = note.isEmpty() ? i18nc("@info", "%1 on the disk", sizeText(*disk))
                              : i18nc("@info exact size, size on the disk", "%1, %2 on the disk", note, sizeText(*disk));
    }
#endif
    m_sizeText = finished ? sizeText(total) : i18nc("@info the counting was stopped", "At least %1", sizeText(total));
    m_writeSize(m_sizeText, note, contentText(m_sizeJob->totalFiles(), m_sizeJob->totalSubdirs()));
    showSubtitle();
}

void VbdProperties::showSubtitle()
{
    QStringList parts;
    if (!m_summary.isEmpty()) {
        parts << m_summary;
    }
    if (!m_sizeText.isEmpty() && !m_isBroken) {
        parts << m_sizeText;
    }
    m_subtitle->setText(parts.join(QStringLiteral(" · ")));
}

void VbdProperties::fillDisk(QVBoxLayout *layout)
{
    const auto [url, local] = m_items.first().isMostLocalUrl();
    QLabel *title = addTitle(layout, i18nc("@title:group", "Disk"));

    auto *box = new QWidget;
    auto *column = new QVBoxLayout(box);
    column->setContentsMargins(12, 2, 12, 6);
    column->setSpacing(8);
    auto *text = new QLabel(i18nc("@info:status", "Counting…"), box);
    text->setWordWrap(true);
    column->addWidget(text);
    auto *bar = new UsageBar(box);
    column->addWidget(bar);
    layout->addWidget(box);
    KIO::FileSystemFreeSpaceJob *job = KIO::fileSystemFreeSpace(url);
    connect(job, &KJob::result, this, [job, text, bar, box, title, local] {
        if (job->error() || !job->size()) {
            if (!local) { // the trash or the list of servers: there is no disk to speak of
                title->hide();
                box->hide();
                return;
            }
            text->setText(i18nc("@info", "How much is free is not known"));
            bar->hide();
            return;
        }
        const qreal used = 1 - qreal(job->availableSize()) / job->size();
        text->setText(i18nc("@info free space, size of the disk, percent",
                            "%1 free of %2, %3% used",
                            sizeText(job->availableSize()),
                            sizeText(job->size()),
                            qRound(used * 100)));
        bar->setUsed(used);
    });

    const KMountPoint::Ptr mount = local ? KMountPoint::currentMountPoints(KMountPoint::NeedMountOptions).findByPath(url.toLocalFile()) : KMountPoint::Ptr();
    if (!mount) {
        return;
    }
    auto *more = new LineButton(i18nc("@action:button more about the disk", "More about the disk"), QString(), nullptr);
    more->centered = true;
    more->setCheckable(true);
    auto *place = new QHBoxLayout;
    place->setContentsMargins(12, 4, 12, 4);
    place->addWidget(more);
    layout->addLayout(place);
    auto *details = new QWidget;
    auto *rows = new QVBoxLayout(details);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);
    rows->addWidget(new Fact(i18nc("@label the device a disk is on", "Device"), new FlowText(mount->mountedFrom())));
    rows->addWidget(new Fact(i18nc("@label the file system", "Format"), new FlowText(mount->mountType())));
    rows->addWidget(new Fact(i18nc("@label the folder a disk is mounted on", "Opens at"), new FlowText(mount->mountPoint())));
    details->hide();
    layout->addWidget(details);
    connect(more, &QAbstractButton::toggled, details, &QWidget::setVisible);
}

void VbdProperties::loadPicture()
{
    auto *picture = static_cast<Picture *>(m_icon);
    const KFileItem first = m_items.first();
    const qreal ratio = devicePixelRatioF();
    const auto icon = [ratio](const KFileItem &item, int size) {
        return QIcon::fromTheme(item.iconName(), QIcon::fromTheme(QStringLiteral("unknown"))).pixmap(QSize(size, size), ratio);
    };
    if (m_items.count() > 1) { // a pile
        const int layers = qMin<int>(3, m_items.count()), step = 8, size = PictureSize - step * (layers - 1);
        QPixmap pile(QSize(PictureSize, PictureSize) * ratio);
        pile.setDevicePixelRatio(ratio);
        pile.fill(Qt::transparent);
        QPainter painter(&pile);
        for (int i = 0; i < layers; ++i) {
            painter.setOpacity(i + 1 < layers ? 0.45 + 0.15 * i : 1);
            painter.drawPixmap(QPoint(i * step, i * step), icon(m_items.at(layers - 1 - i), size));
        }
        painter.end();
        picture->setPicture(pile, false);
        return;
    }
    picture->setPicture(icon(first, PictureSize), false);
    if (!first.isFile() || first.isDesktopFile()) {
        return;
    }
    const QStringList plugins =
        KConfigGroup(KSharedConfig::openConfig(), QStringLiteral("PreviewSettings")).readEntry("Plugins", KIO::PreviewJob::defaultPlugins());
    KIO::PreviewJob *job = KIO::filePreview(m_items, QSize(PictureSize, PictureSize) * 2, &plugins);
    connect(job, &KIO::PreviewJob::gotPreview, this, [picture](const KFileItem &, const QPixmap &preview) {
        picture->setPicture(preview, true);
    });
}

void VbdProperties::changeIcon(const QString &icon)
{
    if (m_items.first().isDir()) { // the folder shows it at once, there is nothing to lose
        setFolderIcon(icon);
        return;
    }
    auto *source = static_cast<KIconButton *>(m_sourceIcon);
    source->setIcon(icon);
    m_iconChanged = true;
    static_cast<Picture *>(m_icon)->setPicture(QIcon::fromTheme(icon).pixmap(QSize(PictureSize, PictureSize), devicePixelRatioF()), false);
    Q_EMIT source->iconChanged(icon);
}

void VbdProperties::setFolderIcon(const QString &icon)
{
    const QUrl url = m_dialog->url();
    const QString path = m_dialog->item().isMostLocalUrl().url.toLocalFile() + QLatin1String("/.directory");
    {
        KDesktopFile file(path); // written at the end of the block
        if (icon.isEmpty()) {
            file.desktopGroup().deleteEntry("Icon");
        } else {
            file.desktopGroup().writeEntry("Icon", icon);
        }
    }
    if (KDesktopFile(path).desktopGroup().readEntry("Icon") != icon) {
        KMessageBox::error(m_dialog, xi18nc("@info", "The icon was not changed: there is no right to write to <filename>%1</filename>.", path));
        return;
    }
    KFileItem fresh(url, QStringLiteral("inode/directory"));
    const QString shown = icon.isEmpty() ? fresh.iconName() : icon;
    static_cast<KIconButton *>(m_sourceIcon)->setIcon(shown); // without the signal: it is already saved
    static_cast<Picture *>(m_icon)->setPicture(QIcon::fromTheme(shown).pixmap(QSize(PictureSize, PictureSize), devicePixelRatioF()), false);
    org::kde::KDirNotify::emitFilesChanged({url});
}

// ---- Access

bool VbdProperties::readAccess(QWidget *page)
{
    const auto groups = page->findChildren<QGroupBox *>(Qt::FindDirectChildrenOnly);
    if (groups.size() != 2) {
        return false;
    }
    const auto lists = groups.at(0)->findChildren<QComboBox *>(Qt::FindDirectChildrenOnly);
    const auto boxes = groups.at(0)->findChildren<QCheckBox *>(Qt::FindDirectChildrenOnly);
    const auto buttons = groups.at(0)->findChildren<QPushButton *>(Qt::FindDirectChildrenOnly);
    const auto below = page->findChildren<QCheckBox *>(Qt::FindDirectChildrenOnly);
    const auto *owners = qobject_cast<QFormLayout *>(groups.at(1)->layout());
    if (lists.size() != 3 || boxes.size() > 1 || buttons.size() != boxes.size() || below.size() > 1 || !owners || owners->rowCount() != 2) {
        return false;
    }
    Access access;
    std::copy(lists.cbegin(), lists.cend(), access.who);
    access.extra = boxes.value(0);
    access.advanced = buttons.value(0);
    access.recursive = below.value(0);
    for (int row = 0; row < 2; ++row) {
        const QLayoutItem *item = owners->itemAt(row, QFormLayout::FieldRole);
        if (!item || !item->widget()) {
            return false;
        }
        (row ? access.group : access.user) = item->widget();
    }
    // nothing else may be on the page
    qsizetype controls = lists.size() + boxes.size() + buttons.size() + below.size() + isControl(access.user) + isControl(access.group);
    const auto widgets = page->findChildren<QWidget *>();
    for (const QWidget *widget : widgets) {
        const QWidget *whole = widget->parentWidget(); // a list has a field and a popup of its own
        while (whole != page && !isControl(whole)) {
            whole = whole->parentWidget();
        }
        controls -= isControl(widget) && whole == page;
    }
    if (controls != 0) {
        return false;
    }
    m_access = access;
    return true;
}

static QString controlText(const QWidget *widget)
{
    if (const auto *list = qobject_cast<const QComboBox *>(widget)) {
        return list->currentText();
    }
    if (const auto *field = qobject_cast<const QLineEdit *>(widget)) {
        return field->text();
    }
    const auto *label = qobject_cast<const QLabel *>(widget);
    return label ? label->text() : QString();
}

bool VbdProperties::nobodyMayView() const
{
    return !m_hasFolders && std::all_of(std::cbegin(m_access.who), std::cend(m_access.who), [](const QComboBox *who) {
        return who->currentIndex() == 0;
    });
}

QString VbdProperties::accessState() const
{
    if (!m_access.who[0]) {
        return {};
    }
    QStringList state;
    for (const QComboBox *who : m_access.who) {
        state << QString::number(who->currentIndex());
    }
    const bool extraCounts = m_access.extra && !nobodyMayView(); // otherwise KIO ignores it
    state << QString::number(extraCounts ? m_access.extra->checkState() : 0);
    state << QString::number(m_access.recursive && m_access.recursive->isChecked());
    state << controlText(m_access.user) << controlText(m_access.group);
    return state.join(QLatin1Char('|'));
}

static QStringList accessNames()
{
    return {i18nc("@option what a user may do with a file", "No access"),
            i18nc("@option what a user may do with a file", "View"),
            i18nc("@option what a user may do with a file", "Edit")};
}

QString VbdProperties::accessSummary() const
{
    if (!m_access.who[0]->count()) {
        return i18nc("@info in a list of who may do what", "as in the detailed access");
    }
    const auto name = [this](int who) {
        const int index = m_access.who[who]->currentIndex();
        return index >= 0 && index < 3 ? accessNames().at(index) : i18nc("@info the files have different access", "as it was");
    };
    return i18nc("@info who may do what", "owner – %1, group – %2, everyone else – %3", name(0), name(1), name(2));
}

void VbdProperties::fillAccess(QWidget *page)
{
    Q_UNUSED(page)
    QVBoxLayout *layout =
        section(QStringLiteral("access"), i18nc("@title:tab who may read and change the file", "Access"), QStringLiteral("object-locked")).layout;
    m_oldAccess = accessState();
    m_accessRows = new QWidget;
    auto *rows = new QVBoxLayout(m_accessRows);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);
    layout->addWidget(m_accessRows);
    fillAccessRows();
}

void VbdProperties::fillAccessRows()
{
    auto *layout = static_cast<QVBoxLayout *>(m_accessRows->layout());
    // the controls of KIO must survive
    for (QWidget *own : {m_access.user, m_access.group}) {
        own->setParent(nullptr);
    }
    while (QLayoutItem *item = layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    const KFileItem first = m_items.first();
    const bool links = std::all_of(m_items.cbegin(), m_items.cend(), [](const KFileItem &item) {
        return item.isLink();
    });
    const bool trash = first.url().scheme() == QLatin1String("trash");
    const KUser me(KUser::UseEffectiveUID);
    const QString owner = controlText(m_access.user), group = controlText(m_access.group);
    const bool mine = me.isSuperUser() || !first.isMostLocalUrl().local || owner == me.loginName();
    const bool detailed = !links && !m_access.who[0]->count();
    const bool changeable = m_access.who[0]->isEnabled();
    // For KIO a link to a folder is a folder, and then its checkboxes are about folders. But KIO never changes what a link
    // leads to. So when all the folders are links the checkboxes do nothing, and they are not shown.
    const bool onlyLinkedFolders = !m_hasFolders && std::any_of(m_items.cbegin(), m_items.cend(), [](const KFileItem &item) {
        return item.isDir();
    });
    QCheckBox *const extra = onlyLinkedFolders ? nullptr : m_access.extra;
    QCheckBox *const recursive = onlyLinkedFolders ? nullptr : m_access.recursive;

    addTitle(layout, i18nc("@title:group", "Who may do what"));
    if (links) {
        addHint(layout, i18nc("@info", "A link has no access of its own, it follows the file it leads to."));
    } else if (trash) {
        addHint(layout, i18nc("@info", "The access can be changed when the file is taken out of the trash."));
    } else if (!mine) {
        addHint(layout,
                owner.isEmpty() ? i18nc("@info", "The files belong to different users. Only the owner can change the access.")
                                : i18nc("@info %1 is a user", "Only the owner, %1, can change this.", owner));
    } else if (detailed || !changeable) {
        addHint(layout, i18nc("@info", "The access is set up in detail, three simple choices are not enough to show it. See “Detailed access” below."));
    } else if (m_hasFolders) {
        addHint(layout, i18nc("@info", "“View” opens the folder, “Edit” also adds, renames and deletes files in it."));
    }

    if (!links && !detailed) {
        const QString titles[] = {owner.isEmpty()               ? i18nc("@label the owner of the files", "Owners")
                                      : owner == me.loginName() ? i18nc("@label %1 is a user", "You (%1)", owner)
                                                                : i18nc("@label %1 is a user", "Owner (%1)", owner),
                                  group.isEmpty() ? i18nc("@label the group of users of the files", "Their groups")
                                                  : i18nc("@label %1 is a group of users", "Group “%1”", group),
                                  i18nc("@label all other users", "Everyone else")};
        for (int who = 0; who < 3; ++who) {
            QComboBox *source = m_access.who[who];
            const bool varies = source->count() > 3;
            auto *choice = new Segments(accessNames(), m_accessRows);
            if (QAbstractButton *button = choice->group()->button(source->currentIndex())) {
                button->setChecked(true);
            }
            choice->setEnabled(source->isEnabled());
            connect(choice->group(), &QButtonGroup::idClicked, source, [source](int index) {
                source->setCurrentIndex(index);
                Q_EMIT source->activated(index);
            });
            layout->addWidget(new Row(titles[who], varies ? i18nc("@info", "Now it differs from file to file") : QString(), choice));
        }
        if (extra) {
            const bool varies = extra->checkState() == Qt::PartiallyChecked;
            auto *toggle = new Toggle(m_accessRows);
            // KIO gives the right to run a file only to those who may view it, and does not tell when that is nobody
            const auto update = [this, extra, toggle] {
                const bool useless = nobodyMayView();
                toggle->setChecked(extra->checkState() == Qt::Checked && !useless);
                toggle->setEnabled(extra->isEnabled() && !useless);
                toggle->setToolTip(useless ? i18nc("@info:tooltip", "Only those who may view a file can run it") : QString());
            };
            update();
            for (const QComboBox *who : m_access.who) {
                connect(who, &QComboBox::activated, toggle, update);
            }
            connect(toggle, &QAbstractButton::clicked, extra, [extra](bool on) {
                extra->setTristate(false);
                extra->setChecked(!on);
                extra->click();
            });
            const QString hint = varies ? i18nc("@info", "Now it differs from file to file")
                : m_hasFolders          ? i18nc("@info", "Others only add new ones")
                                        : i18nc("@info", "Only for programs and scripts you trust");
            layout->addWidget(
                new Row(m_hasFolders ? i18nc("@option:check", "Only owners delete and rename their files") : i18nc("@option:check", "May be run as a program"),
                        hint,
                        toggle));
        }
    }

    if (m_access.advanced) {
        auto *place = new QWidget;
        auto *line = new QHBoxLayout(place);
        line->setContentsMargins(12, 8, 12, 4);
        auto *button = new FootButton(i18nc("@action:button", "Detailed access…"), place);
        button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        button->setEnabled(m_access.advanced->isEnabled());
        button->setToolTip(i18nc("@info:tooltip", "Separate marks for reading, writing and running, and access for single users"));
        connect(button, &QAbstractButton::clicked, m_access.advanced, &QAbstractButton::click);
        line->addWidget(button);
        line->addStretch(1);
        layout->addWidget(place);
    }

    addTitle(layout, i18nc("@title:group", "Belongs to"));
    for (QWidget *own : {m_access.user, m_access.group}) {
        const QString title = own == m_access.user ? i18nc("@label the owner of a file", "User") : i18nc("@label a group of users", "Group");
        if (qobject_cast<QLabel *>(own)) {
            const QString text = controlText(own);
            layout->addWidget(new Fact(title, new FlowText(text.isEmpty() ? i18nc("@info the files have different owners", "Different") : text)));
            own->setParent(m_accessRows);
            own->hide();
        } else {
            own->setEnabled(!trash); // KIO forgets it
            auto *row = new Fact(title, own);
            layout->addWidget(row);
            own->show();
        }
    }

    if (recursive) {
        addTitle(layout, i18nc("@title:group", "Files inside"));
        auto *toggle = new Toggle(m_accessRows);
        toggle->setChecked(recursive->isChecked());
        toggle->setEnabled(recursive->isEnabled());
        connect(toggle, &QAbstractButton::clicked, recursive, [recursive](bool on) {
            recursive->setChecked(!on);
            recursive->click();
        });
        layout->addWidget(new Row(i18nc("@option:check", "The same access for everything inside"),
                                  i18nc("@info", "All files and folders in this one, however deep. You will be asked once more."),
                                  toggle));
    }
}

void VbdProperties::dressAccessDialog(QDialog *dialog)
{
    dialog->setWindowTitle(i18nc("@title:window", "Detailed access"));
    if (dialog->layout()) {
        dialog->layout()->setContentsMargins(16, 12, 16, 16);
        dialog->layout()->setSpacing(12);
    }
    const bool folder = m_items.first().isDir();
    const auto groups = dialog->findChildren<QGroupBox *>(Qt::FindDirectChildrenOnly);
    for (QGroupBox *group : groups) {
        group->setTitle(QString());
        const auto *grid = qobject_cast<QGridLayout *>(group->layout());
        if (!grid) {
            continue;
        }
        const QString rights[] = {
            folder ? i18nc("@option:check", "New files belong to the owner of this folder") : i18nc("@option:check", "Runs with the rights of its owner"),
            folder ? i18nc("@option:check", "New files belong to the group of this folder") : i18nc("@option:check", "Runs with the rights of its group"),
            folder ? i18nc("@option:check", "Only owners delete and rename their files") : i18nc("@option:check", "Stays in memory (Linux ignores it)"),
        };
        for (int row = 0; row < 3; ++row) {
            const QLayoutItem *item = grid->itemAtPosition(row + 2, 4);
            if (auto *box = item ? qobject_cast<QCheckBox *>(item->widget()) : nullptr) {
                box->setToolTip(box->text()); // the usual name: Set UID, Set GID, Sticky
                box->setText(rights[row]);
            }
        }
    }
    const auto lists = dialog->findChildren<QTreeWidget *>();
    for (QTreeWidget *list : lists) {
        if (list->columnCount() == 6) {
            if (auto *column = qobject_cast<QVBoxLayout *>(dialog->layout())) {
                column->insertWidget(1, new Caption(i18nc("@info", "Click a mark in the table to set it or to take it away"), 12, dialog));
            }
            list->setHeaderLabels({i18nc("@title:column a user or a group", "Who"),
                                   i18nc("@title:column the name of a user or a group", "Name"),
                                   i18nc("@title:column a right", "Read"),
                                   i18nc("@title:column a right", "Write"),
                                   folder ? i18nc("@title:column a right", "Open") : i18nc("@title:column a right", "Run"),
                                   i18nc("@title:column what the rights add up to", "In effect")});
        }
    }
    dialog->adjustSize();
    // KIO says "changed" after any OK
    connect(dialog, &QDialog::accepted, this, [this, dialog, before = contents(dialog)] {
        m_advancedChanged |= contents(dialog) != before;
    });
    connect(dialog, &QDialog::finished, this, [this] {
        QMetaObject::invokeMethod(
            this,
            [this] {
                fillAccessRows();
                updateBar();
            },
            Qt::QueuedConnection);
    });
}

// ---- The other pages

void VbdProperties::fillChecksums(QWidget *page)
{
    QVBoxLayout *layout = section(QStringLiteral("checksums"), i18nc("@title:tab compare checksums", "Verify"), QStringLiteral("dialog-ok-apply")).layout;
    auto *expected = named<QLineEdit>(page, "lineEdit");
    auto *result = named<QLabel>(page, "feedbackLabel");
    result->setContentsMargins(12, 4, 12, 4);
    if (!expected->isHidden()) {
        addTitle(layout, i18nc("@title:group", "Has it been downloaded without errors?"));
        addHint(layout, i18nc("@info", "Many sites print a checksum next to a download: a long row of letters and digits. Copy it and paste it here."));
        auto *place = new QWidget;
        auto *line = new QHBoxLayout(place);
        line->setContentsMargins(12, 4, 12, 4);
        line->setSpacing(8);
        expected->setPlaceholderText(i18nc("@info:placeholder", "Checksum from the site"));
        expected->setAccessibleName(expected->placeholderText());
        line->addWidget(expected, 1);
        line->addWidget(named<QWidget>(page, "pasteButton"));
        layout->addWidget(place);
        layout->addWidget(result);
        m_checksum = expected;
        m_checksumResult = result;
        expected->installEventFilter(this);
        addTitle(layout, i18nc("@title:group", "Checksums of this file"));
    } else {
        addTitle(layout, i18nc("@title:group", "Are these files the same?"));
        addHint(layout, i18nc("@info", "Calculate any of the checksums: they are the same only when the files are."));
        layout->addWidget(result);
    }
    const std::pair<const char *, QString> kinds[] = {
        {"sha256", QStringLiteral("SHA-256")},
        {"sha512", QStringLiteral("SHA-512")},
        {"sha1", QStringLiteral("SHA-1")},
        {"md5", QStringLiteral("MD5")},
    };
    for (const auto &[id, title] : kinds) {
        auto *box = new QWidget;
        auto *line = new QHBoxLayout(box);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(8);
        const QByteArray prefix(id);
        auto *count = named<QPushButton>(page, QByteArray(prefix + "Button").constData());
        count->setText(i18nc("@action:button count a checksum", "Calculate"));
        count->setAccessibleName(i18nc("@action:button %1 is a kind of checksum", "Calculate %1", title));
        line->addWidget(count, 0, Qt::AlignLeading);
        auto *value = named<QLineEdit>(page, QByteArray(prefix + "LineEdit").constData());
        value->setAccessibleName(title);
        line->addWidget(value, 1);
        line->addWidget(named<QWidget>(page, QByteArray(prefix + "CopyButton").constData()));
        layout->addWidget(new Fact(title, box));
    }
}

void VbdProperties::fillApplication(QWidget *page)
{
    QVBoxLayout *layout = section(QStringLiteral("program"), i18nc("@title:tab", "Program"), QStringLiteral("system-run")).layout;
    const auto field = [page, layout](const char *name, const QString &title, const QString &hint = {}, const char *button = nullptr) {
        auto *widget = named<QWidget>(page, name);
        if (widget->isHidden()) {
            return;
        }
        if (auto *edit = qobject_cast<QLineEdit *>(widget)) {
            edit->setPlaceholderText(hint);
        }
        widget->setAccessibleName(title);
        layout->addWidget(new Fact(title, widget, button ? named<QWidget>(page, button) : nullptr));
    };
    addTitle(layout, i18nc("@title:group", "In the menu"));
    field("nameEdit", i18nc("@label:textbox name of a program", "Name"));
    field("genNameEdit", i18nc("@label:textbox", "What it is"), i18nc("@info:placeholder", "Web browser"));
    field("commentEdit", i18nc("@label:textbox", "Description"));
    addTitle(layout, i18nc("@title:group", "How it starts"));
    field("programEdit", i18nc("@label:textbox", "Program"), {}, "browseButton");
    field("argumentsEdit", i18nc("@label:textbox", "Options"));
    field("pathEdit", i18nc("@label:textbox", "In the folder"));
    field("envarsEdit", i18nc("@label:textbox environment variables", "Variables"), QStringLiteral("NAME=value"));
    auto *place = new QWidget;
    auto *line = new QHBoxLayout(place);
    line->setContentsMargins(12, 4, 12, 4);
    auto *more = new FootButton(i18nc("@action:button", "Terminal, user, graphics card…"), place);
    more->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(more, &QAbstractButton::clicked, named<QPushButton>(page, "advancedButton"), &QAbstractButton::click);
    line->addWidget(more);
    line->addStretch(1);
    layout->addWidget(place);

    addTitle(layout, i18nc("@title:group", "Files it opens"));
    auto *types = named<QTreeWidget>(page, "filetypeList");
    types->setAccessibleName(i18nc("@title:group", "Files it opens"));
    types->setHeaderHidden(true);
    types->setRootIsDecorated(false);
    types->setFixedHeight(132);
    auto *box = new QWidget;
    auto *column = new QVBoxLayout(box);
    column->setContentsMargins(12, 4, 12, 4);
    column->setSpacing(8);
    column->addWidget(types);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addWidget(named<QWidget>(page, "addFiletypeButton"));
    buttons->addWidget(named<QWidget>(page, "delFiletypeButton"));
    buttons->addStretch(1);
    column->addLayout(buttons);
    layout->addWidget(box);
}

void VbdProperties::dressProgramDialog(QDialog *dialog)
{
    dialog->setWindowTitle(i18nc("@title:window of a program", "How it starts"));
    if (dialog->layout()) {
        dialog->layout()->setContentsMargins(16, 12, 16, 16);
        dialog->layout()->setSpacing(12);
    }
    dialog->adjustSize();
}

void VbdProperties::fillLink(QWidget *page)
{
    QVBoxLayout *layout = section(QStringLiteral("link"), i18nc("@title:tab", "Link"), QStringLiteral("insert-link")).layout;
    addTitle(layout, i18nc("@title:group", "What it opens"));
    auto *address = page->findChild<KUrlRequester *>();
    layout->addWidget(new Fact(i18nc("@label:textbox a site, a folder or a file", "Address"), address));
    addHint(layout, i18nc("@info", "A site, a folder or a file"));
}

// ---- Saving

/**
 * Notices when KIO starts to change the access.
 *
 * When KIO finds nothing to change it does not tell anybody, and that looks the same as a change that takes long. The
 * difference is the job it starts, and every job is registered at the job tracker of the program. So this class takes
 * the place of that tracker for a moment and passes everything on to it.
 */
class VbdProperties::AccessWatch : public KJobTrackerInterface
{
public:
    explicit AccessWatch(bool *started)
        : m_started(started)
        , m_tracker(KIO::getJobTracker())
    {
        KIO::setJobTracker(this);
    }

    ~AccessWatch() override
    {
        if (KIO::getJobTracker() == this) {
            KIO::setJobTracker(m_tracker);
            return;
        }
        // Another window of properties has started to watch after us and passes the jobs on to us. Take us out of that chain
        auto *later = dynamic_cast<AccessWatch *>(KIO::getJobTracker());
        while (later && later->m_tracker != this) {
            later = dynamic_cast<AccessWatch *>(later->m_tracker);
        }
        if (later) {
            later->m_tracker = m_tracker;
        }
    }

    void registerJob(KJob *job) override
    {
        *m_started |= qobject_cast<KIO::ChmodJob *>(job) != nullptr;
        m_tracker->registerJob(job);
    }

    void unregisterJob(KJob *job) override
    {
        m_tracker->unregisterJob(job);
    }

private:
    bool *const m_started;
    KJobTrackerInterface *m_tracker;
};

bool VbdProperties::isModified() const
{
    const bool access = m_accessRows && (m_advancedChanged || accessState() != m_oldAccess);
    const bool others = std::any_of(m_touched.cbegin(), m_touched.cend(), [this](const KPropertiesDialogPlugin *plugin) {
        const bool compared = (plugin == m_filePlugin && m_sourceIcon) || (plugin == m_accessPlugin && m_accessRows);
        return !compared;
    });
    return m_isNew || access || others || m_iconChanged || (m_sourceName && m_sourceName->text() != m_oldName)
        || (m_linkTarget && m_linkTarget->text() != m_oldLinkTarget);
}

bool VbdProperties::willRecurse() const
{
    return m_accessRows && m_access.recursive && m_access.recursive->isChecked();
}

void VbdProperties::save()
{
    if (!isModified() || m_barState == Bar::Saving || !m_barSave->isEnabled()) {
        return;
    }
    if (willRecurse()) {
        setBar(Bar::AskRecursive);
    } else {
        apply();
    }
}

void VbdProperties::apply()
{
    setBar(Bar::Saving);
    m_accessStarted = false;
    m_savedUrl = m_dialog->url();
    for (KPropertiesDialogPlugin *plugin : {m_filePlugin, m_accessPlugin}) {
        if (plugin) { // KIO connects them anew at every try, and then does the work twice
            disconnect(plugin, nullptr, m_dialog, nullptr);
        }
    }
    if (m_accessPlugin && m_accessRows && !m_advancedChanged && accessState() == m_oldAccess) {
        m_accessPlugin->setDirty(false); // changed and changed back: KIO would wait forever
    }
    static_cast<QDialog *>(m_dialog)->accept();
    checkSaving();
}

bool VbdProperties::isAccessPending() const
{
    const bool nameIsSaved = !m_filePlugin || !m_filePlugin->isDirty(); // KIO saves it before the access
    return nameIsSaved && m_accessPlugin && m_accessPlugin->isDirty() && !m_accessStarted;
}

void VbdProperties::checkSaving()
{
    if (m_barState == Bar::Saving && !m_watch && isAccessPending()) {
        m_watch = std::make_unique<AccessWatch>(&m_accessStarted);
    }
    // KIO goes on right after this slot. What it has not started by the next round of the event loop, it never will
    QMetaObject::invokeMethod(this, &VbdProperties::finishSaving, Qt::QueuedConnection);
}

void VbdProperties::finishSaving()
{
    m_watch.reset();
    // accept() closes the window when all is done
    if (m_barState != Bar::Saving || !m_dialog->isVisible() || (m_filePlugin && m_filePlugin->isDirty())) {
        return;
    }
    if (!m_accessPlugin || !m_accessPlugin->isDirty()) {
        stopSaving(); // nobody has work to do and the window is still here: something went wrong
    } else if (isAccessPending()) {
        // The detailed access was changed and changed back, so there is nothing to do. KIO does not say so and would never
        // save the rest, so we say it instead
        m_accessPlugin->setDirty(false);
        QMetaObject::invokeMethod(m_accessPlugin, "changesApplied", Qt::DirectConnection);
    }
}

void VbdProperties::stopSaving()
{
    if (m_barState == Bar::Saving && m_dialog->isVisible()) {
        setBar(Bar::Edited);
    }
}

bool VbdProperties::askClose()
{
    if (m_closing || m_isNew || m_barState == Bar::Saving || m_barState == Bar::AskClose || !isModified()) {
        return true;
    }
    setBar(Bar::AskClose);
    return false;
}

void VbdProperties::resizeEvent(QResizeEvent *event)
{
    m_navCard->setFixedWidth(width() < 600 ? NavWidth - 48 : NavWidth);
    if (m_sizeLine) { // in a narrow window two buttons do not fit beside the column of labels
        m_sizeLine->setContentsMargins(width() < 600 ? 12 : 12 + LabelWidth + 12, 4, 12, 4);
    }
    QWidget::resizeEvent(event);
}

bool VbdProperties::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_dialog) {
        if (event->type() == QEvent::Enter) {
            // A window that opens under a resting pointer gets a second Enter on the first move, and Qt forgets
            // to tell the widget below that the pointer has gone: its highlight would stay.
            const QPointF pointer = static_cast<QEnterEvent *>(event)->globalPosition();
            const auto widgets = m_dialog->findChildren<QWidget *>();
            for (QWidget *widget : widgets) {
                if (!widget->isWindow() && widget->underMouse() && !QRectF(widget->rect()).contains(widget->mapFromGlobal(pointer))) {
                    QEvent leave(QEvent::Leave);
                    widget->setAttribute(Qt::WA_UnderMouse, false);
                    QCoreApplication::sendEvent(widget, &leave);
                    widget->update();
                }
            }
        }
        if (event->type() == QEvent::Close && m_dialog->isVisible() && !askClose()) {
            event->ignore();
            return true;
        }
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->matches(QKeySequence::Cancel)) {
            if (m_barState == Bar::AskRecursive) {
                setBar(Bar::Edited);
                return true;
            }
            if (!askClose()) {
                return true;
            }
        }
    }
    if (object == m_checksum && event->type() == QEvent::PaletteChange) { // how KIO shows whether they match
        const KColorScheme scheme(QPalette::Active, KColorScheme::View);
        const QColor base = m_checksum->palette().color(QPalette::Base);
        const auto role = base == scheme.background(KColorScheme::PositiveBackground).color() ? KColorScheme::PositiveText
            : base == scheme.background(KColorScheme::NegativeBackground).color()             ? KColorScheme::NegativeText
                                                                                              : KColorScheme::NormalText;
        QPalette palette = m_checksumResult->palette();
        palette.setColor(QPalette::WindowText, scheme.foreground(role).color());
        m_checksumResult->setPalette(palette);
    }
    return QWidget::eventFilter(object, event);
}
