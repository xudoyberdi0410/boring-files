/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdnamedialog.h"

#include "settings/vbdsettingsrows.h"
#include "vbdnames.h"

#include <KIO/Global>
#include <KIO/StatJob>
#include <KIconDialog>
#include <KJobWidgets>
#include <KShell>
#include <KSqueezedTextLabel>

#include <QDialogButtonBox>
#include <QDir>
#include <QGridLayout>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>

using namespace VbdSettings;

namespace
{
/** Opens the window with all icons. See VbdNameDialog::setIconChooser(). */
VbdNameDialog::IconChooser &chooser()
{
    static VbdNameDialog::IconChooser s_chooser = [](QWidget *parent, const QString &current, const std::function<void(const QString &)> &done) {
        auto *dialog = new KIconDialog(parent);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setup(KIconLoader::Desktop, KIconLoader::Place);
        dialog->setSelectedIcon(current);
        QObject::connect(dialog, &KIconDialog::newIconName, parent, done);
        dialog->showDialog();
    };
    return s_chooser;
}

/** The settings of KIO, so that the same icons are offered in other KDE programs. */
KConfigGroup iconConfig()
{
    return KConfigGroup(KSharedConfig::openStateConfig(QStringLiteral("kiostaterc")), QStringLiteral("New File Menu"));
}

const QString UsualFolder = QStringLiteral("inode-directory");

/** \a name may also be the path of a picture. */
QIcon iconFor(const QString &name)
{
    return QDir::isAbsolutePath(name) ? QIcon(name) : QIcon::fromTheme(name, QIcon::fromTheme(UsualFolder));
}

/** An icon that can be chosen for the folder. */
class IconButton : public PlainButton
{
public:
    IconButton(const QString &iconName, const QString &title, QWidget *parent)
        : PlainButton(parent)
        , iconName(iconName)
    {
        setCheckable(true);
        setFixedSize(40, 40);
        setToolTip(title);
        setAccessibleName(title);
    }

    const QString iconName;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (isChecked() || underMouse()) {
            VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, isChecked() ? 0.14 : 0.06));
        }
        iconFor(iconName).paint(&painter, QRect(4, 4, 32, 32));
        paintRing(&painter, rect(), 6);
    }
};

constexpr int IconColumns = 10;

/** The names and the titles of the icons for a new folder: the colors, and then those that were chosen before, the last one first. */
QList<std::pair<QString, QString>> iconsToOffer()
{
    QList<std::pair<QString, QString>> icons = {
        {UsualFolder, i18nc("@info:tooltip an icon of a folder", "Usual")},
        {QStringLiteral("folder-red"), i18nc("@info:tooltip the color of a folder", "Red")},
        {QStringLiteral("folder-orange"), i18nc("@info:tooltip the color of a folder", "Orange")},
        {QStringLiteral("folder-yellow"), i18nc("@info:tooltip the color of a folder", "Yellow")},
        {QStringLiteral("folder-green"), i18nc("@info:tooltip the color of a folder", "Green")},
        {QStringLiteral("folder-cyan"), i18nc("@info:tooltip the color of a folder", "Turquoise")},
        {QStringLiteral("folder-blue"), i18nc("@info:tooltip the color of a folder", "Blue")},
        {QStringLiteral("folder-violet"), i18nc("@info:tooltip the color of a folder", "Purple")},
        {QStringLiteral("folder-brown"), i18nc("@info:tooltip the color of a folder", "Brown")},
        {QStringLiteral("folder-grey"), i18nc("@info:tooltip the color of a folder", "Grey")},
    };
    const qsizetype colors = icons.size();
    const QStringList recent = iconConfig().readEntry("FolderIcons", QStringList());
    for (auto it = recent.crbegin(); it != recent.crend() && icons.size() < 3 * IconColumns; ++it) {
        const bool isColor = std::any_of(icons.cbegin(), icons.cbegin() + colors, [&it](const auto &icon) {
            return icon.first == *it;
        });
        if (!isColor && !iconFor(*it).isNull()) {
            icons << std::pair(*it, QDir::isAbsolutePath(*it) ? QFileInfo(*it).completeBaseName() : *it);
        }
    }
    return icons;
}

/** The names of the folders in \a name, which may be a path such as "a/b/c". */
QStringList folders(const QString &name)
{
    return name.split(QLatin1Char('/'), Qt::SkipEmptyParts);
}

/** The name of a file that is in the path of \a folder, so that the folder cannot be created. Empty if there is none. */
QString fileInTheWay(const QUrl &folder)
{
    if (!folder.isLocalFile()) {
        return {};
    }
    QFileInfo above(QFileInfo(folder.toLocalFile()).path());
    while (!above.exists() && !above.isRoot()) {
        above.setFile(above.path());
    }
    return above.isDir() ? QString() : above.fileName();
}
}

VbdNameDialog::VbdNameDialog(Kind kind, const QUrl &folder, const QString &name, const QIcon &icon, QWidget *parent)
    : QDialog(parent)
    , m_kind(kind)
    , m_folder(folder)
    , m_delay(new QTimer(this))
{
    setObjectName(QStringLiteral("namedialog"));

    auto *layout = bareLayout<QVBoxLayout>(this);
    addHeader(layout);
    m_body = new QWidget(this);
    m_body->setMaximumWidth(560);
    auto *body = new QVBoxLayout(m_body);
    body->setContentsMargins(20, 4, 20, 16);
    body->setSpacing(0);
    addCentered(layout, m_body);
    addNameField(body, name, icon);

    m_message = new QLabel(m_body);
    m_message->setWordWrap(true);
    m_message->setTextFormat(Qt::PlainText);
    m_message->setFont(pixelFont(this, 12));
    m_message->setContentsMargins(isRightToLeft() ? 0 : 64, 0, isRightToLeft() ? 64 : 0, 0); // begins below the field
    m_message->setAlignment(Qt::AlignTop | Qt::AlignLeading);
    // Place for two lines, enough for most messages, so that the window does not change its size
    m_message->setMinimumHeight(2 * QFontMetrics(m_message->font()).lineSpacing() + 2);
    body->addSpacing(8);
    body->addWidget(m_message);
    body->addStretch(1);
    body->addSpacing(8);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, m_body);
    m_button = buttons->button(QDialogButtonBox::Ok);
    m_button->setText(kind == Rename ? i18nc("@action:button", "Rename") : i18nc("@action:button", "Create"));
    m_button->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &VbdNameDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    body->addWidget(buttons);

    m_delay->setInterval(50);
    m_delay->setSingleShot(true);
    connect(m_delay, &QTimer::timeout, this, &VbdNameDialog::checkTaken);
    connect(m_edit, &QLineEdit::textChanged, this, &VbdNameDialog::check);

    setTitle(kind == NewFolder     ? i18nc("@title:window", "New folder")
                 : kind == NewFile ? i18nc("@title:window", "New file")
                                   : i18nc("@title:window", "Rename"));

    // Select the name without the extension, so that the extension stays when the user begins to type
    const QString extension = kind == NewFolder ? QString() : VbdNames::extension(name, false);
    m_edit->setFocus();
    const int end = int(extension.isEmpty() || extension.size() + 1 >= name.size() ? name.size() : name.size() - extension.size() - 1);
    m_edit->setSelection(end, -end); // backwards, because then the start of a long name is visible
    check();
    setMinimumWidth(360);
    resize(qBound(440, m_edit->fontMetrics().horizontalAdvance(name) + 160, 600), sizeHint().height());
}

VbdNameDialog::~VbdNameDialog() = default;

void VbdNameDialog::addHeader(QVBoxLayout *layout)
{
    auto *header = new Header(this);
    header->setFixedHeight(46);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(20, 0, hasOwnHeader() ? 6 : 20, 0);
    m_title = new KSqueezedTextLabel(header);
    m_title->setTextElideMode(Qt::ElideMiddle);
    m_title->setFont(pixelFont(this, 15, QFont::DemiBold));
    m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    headerLayout->addWidget(m_title, 1);
    addCloseButton(headerLayout, this, &QDialog::reject);
    layout->addWidget(header);
}

/** The icon, the field and the text that tells in which folder the item is. */
void VbdNameDialog::addNameField(QVBoxLayout *layout, const QString &name, const QIcon &icon)
{
    auto *line = new QHBoxLayout;
    line->setSpacing(16);
    m_icon = new QLabel(m_body);
    m_icon->setFixedSize(48, 48);
    m_icon->setAlignment(Qt::AlignCenter);
    m_icon->setPixmap(icon.pixmap(QSize(48, 48), devicePixelRatioF()));
    line->addWidget(m_icon, 0, Qt::AlignTop);

    auto *texts = new QVBoxLayout;
    texts->setSpacing(6);
    m_edit = new QLineEdit(name, m_body);
    m_edit->setClearButtonEnabled(true);
    m_edit->setPlaceholderText(m_kind == NewFolder ? i18nc("@info:placeholder", "Name of the folder") : i18nc("@info:placeholder", "Name of the file"));
    m_edit->setAccessibleName(i18nc("@label:textbox", "Name"));
    texts->addWidget(m_edit);
    auto *place = new Caption(i18nc("@info %1 is a folder, or a place and the folders in it", "In %1", VbdNames::placeText(m_folder)), 12, m_body);
    place->setToolTip(m_folder.toDisplayString(QUrl::PreferLocalFile | QUrl::StripTrailingSlash));
    texts->addWidget(place);
    line->addLayout(texts, 1);
    layout->addLayout(line);
}

void VbdNameDialog::setIconChooser(const IconChooser &newChooser)
{
    chooser() = newChooser;
}

void VbdNameDialog::setTitle(const QString &title)
{
    m_title->setText(title);
    setWindowTitle(markedTitle(title));
}

void VbdNameDialog::setItem(const KFileItem &item)
{
    m_item = item;
    if (item.isDir()) {
        m_edit->setSelection(int(m_edit->text().size()), -int(m_edit->text().size()));
        m_edit->setPlaceholderText(i18nc("@info:placeholder", "Name of the folder"));
    }
    check();
}

void VbdNameDialog::addIcons()
{
    auto *more = createMoreButton(i18nc("@action:button", "Color and icon"), i18nc("@action:button", "Color and icon"), m_body);
    auto *panel = new QWidget(m_body);
    auto *panelLayout = new QVBoxLayout(panel);
    panelLayout->setContentsMargins(0, 8, 0, 0);
    panelLayout->setSpacing(8);
    auto *grid = new QGridLayout;
    grid->setSpacing(0);
    panelLayout->addLayout(grid);

    QList<IconButton *> buttons;
    const auto icons = iconsToOffer();
    for (const auto &[iconName, title] : icons) {
        auto *button = new IconButton(iconName, title, panel);
        connect(button, &QAbstractButton::clicked, this, [this, iconName] {
            setIconName(iconName);
        });
        grid->addWidget(button, int(buttons.size()) / IconColumns, int(buttons.size()) % IconColumns);
        buttons << button;
    }
    m_showIconName = [this, buttons] {
        for (IconButton *button : buttons) {
            button->setChecked(button->iconName == (m_iconName.isEmpty() ? UsualFolder : m_iconName));
        }
    };
    m_showIconName();

    auto *other = new FootButton(i18nc("@action:button opens a window with all the icons", "Other icon…"), panel);
    connect(other, &QAbstractButton::clicked, this, [this] {
        chooser()(this, m_iconName, [self = QPointer(this)](const QString &iconName) {
            if (self && !iconName.isEmpty()) {
                self->setIconName(iconName);
            }
        });
    });
    panelLayout->addWidget(other);
    panelLayout->addWidget(new Caption(i18nc("@info", "The icon can be changed later in the properties of the folder."), 12, panel));

    auto *layout = static_cast<QVBoxLayout *>(m_body->layout());
    const int belowMessage = layout->indexOf(m_message) + 1;
    layout->insertWidget(belowMessage, more);
    layout->insertWidget(belowMessage + 1, panel);
    QList<QWidget *> tabOrder = {m_edit, more};
    tabOrder << QList<QWidget *>(buttons.cbegin(), buttons.cend()) << other << m_button;
    for (int i = 1; i < tabOrder.size(); ++i) {
        setTabOrder(tabOrder.at(i - 1), tabOrder.at(i));
    }

    more->setChecked(iconConfig().readEntry("ShowFolderIconPicker", false));
    panel->setVisible(more->isChecked());
    connect(more, &QAbstractButton::toggled, this, [this, panel](bool on) {
        const int bodyBefore = m_body->sizeHint().height();
        const int windowBefore = height(); // the window may grow by itself when the panel appears
        panel->setVisible(on);
        m_body->layout()->activate();
        resize(width(), windowBefore + m_body->sizeHint().height() - bodyBefore);
    });
    connect(this, &QDialog::accepted, this, [this, more] {
        KConfigGroup config = iconConfig();
        config.writeEntry("ShowFolderIconPicker", more->isChecked());
        if (!m_iconName.isEmpty()) {
            QStringList recent = config.readEntry("FolderIcons", QStringList());
            recent.removeOne(m_iconName);
            recent << m_iconName;
            config.writeEntry("FolderIcons", recent);
        }
    });
    m_body->updateGeometry(); // otherwise the layout of the window does not notice the new widgets before it is shown
    this->layout()->activate();
    resize(width(), sizeHint().height());
}

void VbdNameDialog::setIconName(const QString &name)
{
    m_iconName = name == UsualFolder || name == QLatin1String("folder") ? QString() : name;
    m_icon->setPixmap(iconFor(m_iconName.isEmpty() ? UsualFolder : m_iconName).pixmap(QSize(48, 48), devicePixelRatioF()));
    if (m_showIconName) {
        m_showIconName();
    }
}

QString VbdNameDialog::name() const
{
    QString name = m_edit->text();
    while (name.endsWith(QLatin1Char(' '))) { // nobody needs them, and Windows cannot open such files
        name.chop(1);
    }
    return name;
}

QString VbdNameDialog::iconName() const
{
    return m_iconName;
}

QUrl VbdNameDialog::url() const
{
    QString path = m_kind == NewFolder ? name() : QString();
    if (path.startsWith(QLatin1Char('~'))) {
        path = KShell::tildeExpand(path); // it stays as it is if there is no such user
    }
    if (path.startsWith(QLatin1Char('/'))) {
        return QUrl::fromLocalFile(path).adjusted(QUrl::StripTrailingSlash);
    }
    QUrl url = m_folder;
    url.setPath(QDir::cleanPath(m_folder.path() + QLatin1Char('/') + (m_kind == NewFolder ? name() : KIO::encodeFileName(name()))));
    return url;
}

void VbdNameDialog::say(const QString &text, Tone tone)
{
    const KColorScheme scheme(QPalette::Active, KColorScheme::Window);
    const auto role = tone == Error ? KColorScheme::NegativeText : tone == Warning ? KColorScheme::NeutralText : KColorScheme::InactiveText;
    QPalette colors = palette();
    colors.setBrush(QPalette::WindowText, scheme.foreground(role));
    m_message->setPalette(colors);
    m_message->setText(text);
    m_edit->setAccessibleDescription(text);
}

void VbdNameDialog::check()
{
    m_delay->stop();
    if (m_statJob) {
        m_statJob->kill();
        m_statJob = nullptr;
    }
    m_checked = false;
    m_acceptWhenChecked = false;

    const QString text = name();
    const bool isFolder = m_kind == NewFolder || (m_kind == Rename && m_item.isDir());
    const QStringList parts = m_kind == NewFolder ? folders(text) : QStringList{text};
    const auto invalid = [&parts](const auto &check) {
        return std::any_of(parts.cbegin(), parts.cend(), check);
    };
    const bool home = m_kind == NewFolder && text.startsWith(QLatin1Char('~'));

    m_valid = false;
    if (text.isEmpty() || parts.isEmpty()) {
        say({}, Quiet);
    } else if (m_kind == Rename && text == m_item.name()) {
        say({}, Quiet);
    } else if (text == QLatin1String(".") || text == QLatin1String("..")) {
        say(i18nc("@info %1 is one or two dots", "“%1” is a name the system needs for itself.", text), Error);
    } else if (invalid(VbdNames::isTooLong)) {
        say(i18nc("@info", "The name is too long."), Error);
    } else if (const QString characters = VbdNames::forbiddenOnWindowsDisk(text); !characters.isEmpty() && VbdNames::isWindowsDisk(m_folder)) {
        say(i18nc("@info %1 is one or more characters", "This disk can’t store names with %1", characters), Error);
    } else if (home && !text.contains(QLatin1Char('/')) && text.size() > 1 && KShell::tildeExpand(text).startsWith(QLatin1Char('/'))) {
        say(i18nc("@info %1 is ~ and the name of a user", "“%1” means the home folder of a user, take another name.", text), Error);
    } else {
        m_valid = true;
        if (const QString file = m_kind == NewFolder ? fileInTheWay(url()) : QString(); !file.isEmpty()) {
            m_valid = false;
            say(i18nc("@info", "“%1” is a file, there can’t be a folder in it.", file), Error);
        } else if (text.contains(QLatin1Char('/')) && m_kind == NewFolder) {
            const bool whole = text.startsWith(QLatin1Char('/')) || home;
            if (parts.size() > 1) {
                say(whole ? i18nc("@info %1 is a path", "Will create %1", url().toLocalFile())
                          : i18nc("@info %1 is some folders, one in another", "Folders one in another: %1", parts.join(QStringLiteral(" › "))),
                    Quiet);
            } else {
                say(whole ? i18nc("@info %1 is a path", "Will create %1", url().toLocalFile()) : QString(), Quiet);
            }
        } else if (text.contains(QLatin1Char('/'))) {
            say(i18nc("@info", "A name can’t have “/”, a similar character will take its place: %1", KIO::encodeFileName(text)), Warning);
        } else if (text.startsWith(QLatin1Char('.')) && !(m_kind == Rename && m_item.name().startsWith(QLatin1Char('.')))) {
            say(isFolder ? i18nc("@info", "The name starts with a dot, so the folder will be hidden.")
                         : i18nc("@info", "The name starts with a dot, so the file will be hidden."),
                Warning);
        } else if (text.startsWith(QLatin1Char('~'))) {
            say(i18nc("@info", "A name that starts with “~” is easy to mix up with a home folder in the terminal."), Warning);
        } else if (text.startsWith(QLatin1Char(' '))) {
            say(i18nc("@info", "The name starts with a space, so it will come before all the others."), Warning);
        } else if (m_kind == Rename && !isFolder && QFileInfo(text).suffix().compare(QFileInfo(m_item.name()).suffix(), Qt::CaseInsensitive) != 0) {
            say(i18nc("@info", "The end of the name after the dot has changed. The file may open in another app or not at all."), Warning);
        } else {
            say({}, Quiet);
        }
        if (m_valid) {
            m_delay->start();
        }
    }
    m_button->setEnabled(m_valid);
}

void VbdNameDialog::checkTaken()
{
    const QUrl target = url();
    if (m_kind == Rename && VbdNames::isWindowsDisk(m_folder) && name().compare(m_item.name(), Qt::CaseInsensitive) == 0) {
        m_checked = true;
        return;
    }
    auto *job = KIO::stat(target, KIO::StatJob::DestinationSide, KIO::StatBasic, KIO::HideProgressInfo);
    job->setUiDelegate(nullptr); // or an error would open a window
    m_statJob = job;
    connect(job, &KJob::result, this, [this, job] {
        m_statJob = nullptr;
        m_checked = true;
        if (!job->error()) {
            m_valid = false;
            m_button->setEnabled(false);
            say(job->statResult().isDir() ? i18nc("@info", "There is a folder with this name already.")
                                          : i18nc("@info", "There is a file with this name already."),
                Error);
        } else if (std::exchange(m_acceptWhenChecked, false)) { // the job that creates or renames reports all other errors
            QDialog::accept();
        }
    });
}

void VbdNameDialog::accept()
{
    if (!m_valid) {
        return;
    }
    if (m_checked) {
        QDialog::accept();
        return;
    }
    m_acceptWhenChecked = true;
    if (m_delay->isActive()) {
        m_delay->stop();
        checkTaken();
        if (m_checked) {
            QDialog::accept();
        }
    }
}

#include "moc_vbdnamedialog.cpp"
