/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdnewfilemenu.h"

#include "vbdnamedialog.h"

#include <KDesktopFile>
#include <KIO/CopyJob>
#include <KIO/FileUndoManager>
#include <KIO/Global>
#include <KIO/JobUiDelegate>
#include <KIO/MkdirJob>
#include <KIO/MkpathJob>
#include <KIO/NameFinderJob>
#include <KIO/StoredTransferJob>
#include <KJobWidgets>
#include <KLocalizedString>
#include <KProtocolInfo>
#include <KShell>

#include <QActionEvent>
#include <QActionGroup>
#include <QDir>
#include <QMenu>
#include <QStandardPaths>

namespace
{
// The property of the actions that open our window. It is the path of the template, or empty for a folder
const char OwnAction[] = "vbdNewFile";

QString withoutDots(QString text)
{
    text.remove(QStringLiteral("...")).remove(QStringLiteral("…"));
    return text.trimmed();
}

/**
 * Finds the templates and returns the path of each by the text of its entry in the menu.
 *
 * KNewFileMenu knows them, but does not tell which entry copies which file. So this looks in the same folders. Templates that
 * are not files, for example links to devices, are left out, and KIO creates those.
 */
QHash<QString, QString> readTemplates()
{
    QStringList folders{QStringLiteral(":/kio5/newfile-templates")};
    folders += QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("templates"), QStandardPaths::LocateDirectory);
    const QString own = QStandardPaths::writableLocation(QStandardPaths::TemplatesLocation);
    if (own != QDir::homePath()) { // it is the home folder when no folder for templates is set up
        folders << own;
    }

    QHash<QString, QString> files;
    for (const QString &folder : std::as_const(folders)) {
        const QFileInfoList entries = QDir(folder).entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
        for (const QFileInfo &entry : entries) {
            QString text = entry.baseName();
            QString path = entry.filePath();
            if (KDesktopFile::isDesktopFile(path)) {
                const KDesktopFile file(path);
                text = file.readName();
                const QUrl url(file.readUrl());
                if (file.noDisplay() || file.readType() != QLatin1String("Link") || url.isEmpty() || (!url.isRelative() && !url.isLocalFile())) {
                    continue;
                }
                path = url.isLocalFile() ? url.toLocalFile() : QDir(entry.path()).filePath(url.toString());
            }
            const QFileInfo source(path);
            text = withoutDots(text);
            if (!source.isFile() || !source.isReadable() || KDesktopFile::isDesktopFile(path)) {
                continue;
            }
            // If two templates have the same name, we cannot tell which one the entry is for, and leave both to KIO
            files[text] = files.contains(text) && files.value(text) != path ? QString() : path;
        }
    }
    return files;
}
}

VbdNewFileMenu::VbdNewFileMenu(QObject *parent)
    : KNewFileMenu(parent)
    , m_window(qobject_cast<QWidget *>(parent))
{
    menu()->installEventFilter(this);
}

void VbdNewFileMenu::setParentWidget(QWidget *widget)
{
    m_window = widget;
    KNewFileMenu::setParentWidget(widget);
}

void VbdNewFileMenu::setWindowTitle(const QString &title)
{
    m_title = title;
}

bool VbdNewFileMenu::eventFilter(QObject *object, QEvent *event)
{
    if (object == menu() && event->type() == QEvent::ActionAdded) {
        adopt(static_cast<QActionEvent *>(event)->action());
    } else if (object == menu() && event->type() == QEvent::ActionRemoved) {
        QAction *action = static_cast<QActionEvent *>(event)->action();
        if (action->property(OwnAction).isValid()) { // KIO only deletes the actions that are still in its group
            action->deleteLater();
        }
    }
    return KNewFileMenu::eventFilter(object, event);
}

void VbdNewFileMenu::adopt(QAction *action)
{
    // KIO creates something for the actions in its group. The others are separators and submenus
    if (!action->actionGroup() || action->actionGroup()->parent() != this) {
        return;
    }
    const bool folder = !action->data().isValid();
    if (folder) {
        m_templates = readTemplates(); // the entry for a folder is the first one, so KIO is just filling the menu
    }
    const QString name = withoutDots(action->text()); // not later, because an open menu adds "&" to the texts
    const QString path = folder ? QString() : m_templates.value(name);
    if (!folder && path.isEmpty()) {
        return;
    }
    action->setActionGroup(nullptr);
    action->setProperty(OwnAction, path);
    connect(action, &QAction::triggered, this, [this, action, folder, name, path] {
        if (folder) {
            createDirectory();
            return;
        }
        const QString suffix = QFileInfo(path).completeSuffix();
        ask(false, name + (suffix.isEmpty() ? QString() : QLatin1Char('.') + suffix), action->icon(), path);
    });
}

void VbdNewFileMenu::createDirectory()
{
    ask(true, i18nc("Default name for a new folder", "New Folder"), QIcon::fromTheme(QStringLiteral("inode-directory")), {});
}

void VbdNewFileMenu::createFile()
{
    checkUpToDate();
    const auto actions = menu()->actions();
    for (QAction *action : actions) {
        if (!action->property(OwnAction).toString().isEmpty()) {
            action->trigger();
            return;
        }
    }
    KNewFileMenu::createFile();
}

void VbdNewFileMenu::ask(bool isFolder, const QString &name, const QIcon &icon, const QString &templatePath)
{
    const QUrl folder = workingDirectory();
    if (folder.isEmpty()) {
        return;
    }
    if (isFolder) {
        Q_EMIT directoryCreationStarted(folder);
    } else {
        Q_EMIT fileCreationStarted(folder);
    }
    auto *finder = new KIO::NameFinderJob(folder, KIO::encodeFileName(name), this);
    connect(finder, &KJob::result, this, [=, this] {
        const QString freeName = finder->error() ? name : finder->finalName();
        auto *dialog = new VbdNameDialog(isFolder ? VbdNameDialog::NewFolder : VbdNameDialog::NewFile, folder, freeName, icon, m_window);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setModal(isModal());
        if (isFolder) {
            if (!m_title.isEmpty()) {
                dialog->setTitle(m_title);
            }
            // The icon is saved in a file inside the folder, and programs only read that file from local folders
            if (folder.isLocalFile() || KProtocolInfo::protocolClass(folder.scheme()) == QLatin1String(":local")) {
                dialog->addIcons();
            }
        }
        connect(dialog, &QDialog::accepted, this, [=, this] {
            if (isFolder) {
                makeFolder(folder, dialog->name(), dialog->iconName());
            } else {
                makeFile(folder, dialog->name(), templatePath);
            }
        });
        connect(dialog, &QDialog::rejected, this, [=, this] {
            if (isFolder) {
                Q_EMIT directoryCreationRejected(folder);
            } else {
                Q_EMIT fileCreationRejected(folder);
            }
        });
        dialog->show();
    });
    finder->start();
}

void VbdNewFileMenu::makeFolder(const QUrl &folder, const QString &name, const QString &iconName)
{
    const QString home = name.startsWith(QLatin1Char('~')) ? KShell::tildeExpand(name) : QString();
    const QString path = home.startsWith(QLatin1Char('/')) ? home : name;
    QUrl url = path.startsWith(QLatin1Char('/')) ? QUrl::fromLocalFile(QDir::cleanPath(path)) : folder;
    if (!path.startsWith(QLatin1Char('/'))) {
        url.setPath(QDir::cleanPath(folder.path() + QLatin1Char('/') + path));
    }
    KIO::Job *job = nullptr;
    if (path.contains(QLatin1Char('/'))) {
        job = KIO::mkpath(url, folder);
        KIO::FileUndoManager::self()->recordJob(KIO::FileUndoManager::Mkpath, {}, url, job);
    } else {
        job = KIO::mkdir(url);
        KIO::FileUndoManager::self()->recordJob(KIO::FileUndoManager::Mkdir, {}, url, job);
    }
    // KNewFileMenu::slotResult() looks at these properties
    job->setProperty("newDirectoryURL", url);
    if (!iconName.isEmpty()) {
        job->setProperty("newDirectoryIconName", iconName);
    }
    start(job);
}

void VbdNewFileMenu::makeFile(const QUrl &folder, const QString &name, const QString &templatePath)
{
    QUrl url = folder;
    url.setPath(QDir::cleanPath(folder.path() + QLatin1Char('/') + KIO::encodeFileName(name)));
    if (templatePath.startsWith(QLatin1String(":/"))) {
        QFile file(templatePath);
        const QByteArray contents = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        KIO::StoredTransferJob *job = KIO::storedPut(contents, url, -1);
        KIO::FileUndoManager::self()->recordJob(KIO::FileUndoManager::Put, {}, url, job);
        start(job);
        return;
    }
    // If the template is a link, copy the file that it points to
    const QString source = QFileInfo(templatePath).canonicalFilePath();
    KIO::CopyJob *job = KIO::copyAs(QUrl::fromLocalFile(source), url);
    job->setDefaultPermissions(true);
    KIO::FileUndoManager::self()->recordCopyJob(job);
    start(job);
}

void VbdNewFileMenu::start(KJob *job)
{
    KJobWidgets::setWindow(job, m_window);
    const bool folder = job->property("newDirectoryURL").isValid();
    connect(job, &KJob::result, this, &VbdNewFileMenu::slotResult);
    connect(job, &KJob::result, this, [this, folder, url = workingDirectory()](KJob *job) {
        if (!job->error()) {
            return;
        }
        // KIO sends no signal after an error, and then everybody would wait forever for the end of the creation
        if (folder) {
            Q_EMIT directoryCreationRejected(url);
        } else {
            Q_EMIT fileCreationRejected(url);
        }
    });
}

#include "moc_vbdnewfilemenu.cpp"
