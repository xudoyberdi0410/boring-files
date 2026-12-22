/*
    This file is part of the KDE project
    SPDX-FileCopyrightText: 2020 Felix Ernst <felixernst@kde.org>

    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
*/

#include "dolphinurlnavigator.h"

#include "dolphin_generalsettings.h"
#include "dolphinplacesmodelsingleton.h"
#include "dolphinurlnavigatorscontroller.h"
#include "global.h"
#include "vbdaddresslist.h"

#include <KLineEdit>
#include <KLocalizedString>
#include <KUrlComboBox>

#include <QAbstractButton>
#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>

DolphinUrlNavigator::DolphinUrlNavigator(QWidget *parent)
    : DolphinUrlNavigator(QUrl(), parent)
{
}

DolphinUrlNavigator::DolphinUrlNavigator(const QUrl &url, QWidget *parent)
    : KUrlNavigator(DolphinPlacesModelSingleton::instance().placesModel(), url, parent)
{
    const GeneralSettings *settings = GeneralSettings::self();
    setupAddressField();
    setUrlEditable(settings->editableUrl());
    setShowFullPath(settings->showFullPath());
    setHomeUrl(Dolphin::homeUrl());
    setPlacesSelectorVisible(DolphinUrlNavigatorsController::placesSelectorVisible());
    editor()->setCompletionMode(KCompletion::CompletionMode(settings->urlCompletionMode()));
    setWhatsThis(xi18nc("@info:whatsthis location bar",
                        "<para>This describes the location of the files and folders "
                        "displayed below.</para><para>The name of the currently viewed "
                        "folder can be read at the very right. To the left of it is the "
                        "name of the folder that contains it. The whole line is called "
                        "the <emphasis>path</emphasis> to the current location because "
                        "following these folders from left to right leads here.</para>"
                        "<para>This interactive path "
                        "is more powerful than one would expect. To learn more "
                        "about the basic and advanced features of the location bar "
                        "<link url='help:/dolphin/location-bar.html'>click here</link>. "
                        "This will open the dedicated page in the Handbook.</para>"));

    DolphinUrlNavigatorsController::registerDolphinUrlNavigator(this);

    connect(this, &KUrlNavigator::returnPressed, this, &DolphinUrlNavigator::slotReturnPressed);

    auto readOnlyBadge = new QLabel();
    readOnlyBadge->setPixmap(QIcon::fromTheme(QStringLiteral("emblem-readonly")).pixmap(12, 12));
    readOnlyBadge->setToolTip(i18nc("@info:tooltip of a 'locked' symbol in url navigator", "This folder is not writable for you."));
    readOnlyBadge->hide();
    setBadgeWidget(readOnlyBadge);
}

DolphinUrlNavigator::~DolphinUrlNavigator()
{
    DolphinUrlNavigatorsController::unregisterDolphinUrlNavigator(this);
}

QSize DolphinUrlNavigator::sizeHint() const
{
    if (isUrlEditable()) {
        return editor()->lineEdit()->sizeHint();
    }
    int widthHint = 0;
    for (int i = 0; i < layout()->count(); ++i) {
        QWidget *widget = layout()->itemAt(i)->widget();
        const QAbstractButton *button = qobject_cast<QAbstractButton *>(widget);
        if (button && button->icon().isNull()) {
            widthHint += widget->minimumSizeHint().width();
        }
    }
    if (readOnlyBadgeVisible()) {
        widthHint += badgeWidget()->sizeHint().width();
    }
    return QSize(widthHint, KUrlNavigator::sizeHint().height());
}

std::unique_ptr<DolphinUrlNavigator::VisualState> DolphinUrlNavigator::visualState() const
{
    std::unique_ptr<VisualState> visualState{new VisualState};
    visualState->isUrlEditable = (isUrlEditable());
    const QLineEdit *lineEdit = editor()->lineEdit();
    visualState->hasFocus = lineEdit->hasFocus();
    visualState->text = lineEdit->text();
    visualState->cursorPosition = lineEdit->cursorPosition();
    visualState->selectionStart = lineEdit->selectionStart();
    visualState->selectionLength = lineEdit->selectionLength();
    return visualState;
}

void DolphinUrlNavigator::setVisualState(const VisualState &visualState)
{
    setUrlEditable(visualState.isUrlEditable);
    if (!visualState.isUrlEditable) {
        return;
    }
    m_offerList = false; // the text may be half typed, it comes back as it was
    editor()->lineEdit()->setText(visualState.text);
    if (visualState.hasFocus) {
        editor()->lineEdit()->setFocus();
        editor()->lineEdit()->setCursorPosition(visualState.cursorPosition);
        if (visualState.selectionStart != -1) {
            editor()->lineEdit()->setSelection(visualState.selectionStart, visualState.selectionLength);
        }
    }
}

void DolphinUrlNavigator::clearText() const
{
    editor()->lineEdit()->clear();
}

void DolphinUrlNavigator::setPlaceholderText(const QString &text)
{
    editor()->lineEdit()->setPlaceholderText(text.isEmpty() ? i18nc("@info:placeholder", "Folder or server address") : text);
}

void DolphinUrlNavigator::setReadOnlyBadgeVisible(bool visible)
{
    QWidget *readOnlyBadge = badgeWidget();
    if (readOnlyBadge) {
        readOnlyBadge->setVisible(visible);
    }
}

bool DolphinUrlNavigator::readOnlyBadgeVisible() const
{
    QWidget *readOnlyBadge = badgeWidget();
    if (readOnlyBadge) {
        return readOnlyBadge->isVisible();
    }
    return false;
}

void DolphinUrlNavigator::slotReturnPressed()
{
    if (!GeneralSettings::editableUrl()) {
        setUrlEditable(false);
    }
}

void DolphinUrlNavigator::setupAddressField()
{
    QLineEdit *field = editor()->lineEdit();
    field->setClearButtonEnabled(false);
    field->installEventFilter(this);
    setPlaceholderText(QString());
    setSupportedSchemes({QStringLiteral("file")}); // with a single scheme its button never shows up, the list has them all

    m_list = new VbdAddressList(this);
    static_cast<KLineEdit *>(field)->setCompletionBox(m_list);

    connect(field, &QLineEdit::textEdited, this, [this](const QString &text) {
        if (m_list->isStart()) {
            m_list->hide();
            m_list->clearRows();
        }
        if (text.isEmpty()) {
            offerList(); // later: KLineEdit hides the list after this signal
        }
    });
    connect(m_list, &KCompletionBox::textActivated, this, [this](const QString &text) {
        if (!text.endsWith(QLatin1String("://"))) { // a server still needs its name
            Q_EMIT editor()->returnPressed(text);
        }
    });

    connect(editor(), &KUrlComboBox::returnPressed, this, [this] {
        m_opening = true;
    });
    connect(this, &KUrlNavigator::urlChanged, this, [this](const QUrl &url) {
        if (std::exchange(m_opening, false)) {
            VbdAddressList::remember(url);
        }
        QMetaObject::invokeMethod(this, &DolphinUrlNavigator::leaveFieldWithoutFocus, Qt::QueuedConnection);
    });

    connect(this, &KUrlNavigator::editableStateChanged, this, [this](bool editable) {
        // the button is the empty space behind the folders, in the field it was a check mark that repeated Enter
        const auto buttons = findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly);
        for (QAbstractButton *button : buttons) {
            if (button->inherits("KDEPrivate::KUrlNavigatorToggleButton")) {
                button->setVisible(!editable);
            }
        }
        if (editable) {
            m_opening = false;
            m_offerList = locationUrl().scheme() != QLatin1String("remote"); // "Network" opens the field by itself
            if (m_offerList) {
                editor()->lineEdit()->selectAll();
                offerList();
            }
        } else {
            m_list->hide();
            Q_EMIT requestToLoseFocus();
        }
    });
}

void DolphinUrlNavigator::offerList()
{
    m_offerList = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            if (std::exchange(m_offerList, false) && isUrlEditable() && editor()->lineEdit()->hasFocus()) {
                m_list->showStart();
            }
        },
        Qt::QueuedConnection);
}

void DolphinUrlNavigator::leaveFieldWithoutFocus()
{
    if (!isUrlEditable() || GeneralSettings::editableUrl() || editor()->lineEdit()->hasFocus() || locationUrl().scheme() == QLatin1String("remote")) {
        return;
    }
    // switching the mode moves the focus, give it back to what was clicked
    const QPointer<QWidget> target = QApplication::focusWidget();
    setUrlEditable(false);
    if (target) {
        target->setFocus();
    }
}

bool DolphinUrlNavigator::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_list) {
        return KUrlNavigator::eventFilter(watched, event);
    }
    // no pencil over the empty space: the text cursor there already says that a click edits the address
    if (event->type() == QEvent::Paint && watched->inherits("KDEPrivate::KUrlNavigatorToggleButton")) {
        return true;
    }
    const QLineEdit *field = editor()->lineEdit();
    if (watched == field) {
        if (event->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton && !m_list->isVisible()
            && (!field->isModified() || field->text().isEmpty())) {
            offerList();
        }
        return false;
    }
    if (watched != editor()) { // the combo box has the focus and hands the keys over to the field
        return KUrlNavigator::eventFilter(watched, event);
    }
    switch (event->type()) {
    case QEvent::FocusOut: {
        const auto reason = static_cast<QFocusEvent *>(event)->reason();
        if (reason != Qt::ActiveWindowFocusReason && reason != Qt::PopupFocusReason && reason != Qt::MenuBarFocusReason) {
            QMetaObject::invokeMethod(this, &DolphinUrlNavigator::leaveFieldWithoutFocus, Qt::QueuedConnection);
        }
        break;
    }
    case QEvent::ShortcutOverride:
        if (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            event->accept();
            return true;
        }
        break;
    case QEvent::KeyPress: {
        const int key = static_cast<QKeyEvent *>(event)->key();
        // one Escape is enough, whatever is open or half typed
        if (key == Qt::Key_Escape) {
            m_list->hide();
            if (GeneralSettings::editableUrl()) {
                editor()->setEditText(VbdAddressList::addressOf(locationUrl()));
                Q_EMIT requestToLoseFocus();
            } else {
                setUrlEditable(false);
            }
            return true;
        }
        // the combo box would switch to another address without showing the choice
        if ((key == Qt::Key_Down || key == Qt::Key_Up) && !m_list->isVisible()) {
            m_list->showStart();
            return true;
        }
        break;
    }
    case QEvent::Wheel:
        return true; // same here, and it would open that address at once
    default:
        break;
    }
    return KUrlNavigator::eventFilter(watched, event);
}

void DolphinUrlNavigator::keyPressEvent(QKeyEvent *keyEvent)
{
    if (keyEvent->key() == Qt::Key_Escape && !isUrlEditable()) {
        Q_EMIT requestToLoseFocus();
        return;
    }
    KUrlNavigator::keyPressEvent(keyEvent);
}

#include "moc_dolphinurlnavigator.cpp"
