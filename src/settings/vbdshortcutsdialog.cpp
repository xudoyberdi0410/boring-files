/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdshortcutsdialog.h"

#include "vbdsettingsrows.h"
#include "vbdwindowsize.h"

#include <KActionCollection>
#include <KGlobalAccel>
#include <KGlobalShortcutInfo>
#include <KKeySequenceRecorder>
#include <KLocalizedString>
#include <KStandardAction>
#include <KStandardShortcut>
#include <KXMLGUIClient>
#include <KXMLGUIFactory>
#include <KXmlGuiWindow>

#include <QActionGroup>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QPointer>
#include <QPrintDialog>
#include <QPrinter>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTextDocument>
#include <QToolTip>

#include <memory>
#include <optional>

using namespace VbdSettings;
using VbdActions::plain;
using Keys = QList<QKeySequence>;

namespace
{
const QString DefaultSet = QStringLiteral("Default"); // the name that KDE gives it

/** \a keys without the empty ones. */
Keys cleaned(Keys keys)
{
    keys.removeIf([](const QKeySequence &sequence) {
        return sequence.isEmpty() || sequence[0].key() == Qt::Key_unknown;
    });
    return keys;
}

/** \a global is for the shortcuts that work in every program. */
Keys keysOf(QAction *action, bool global)
{
    return cleaned(global ? KGlobalAccel::self()->shortcut(action) : action->shortcuts());
}

/** The keys of \a action when the user has not changed them. */
Keys usualKeys(QAction *action, bool global)
{
    return global ? KGlobalAccel::self()->defaultShortcut(action) : KActionCollection::defaultShortcuts(action);
}

QString text(const QKeySequence &keys)
{
    return keys.toString(QKeySequence::NativeText);
}

QString text(const Keys &keys)
{
    QStringList result;
    for (const QKeySequence &sequence : keys) {
        result << text(sequence);
    }
    return result.join(i18nc("between two shortcuts of one action", " or "));
}

/** Whether \a a and \a b cannot be used together: they are the same, or one is the beginning of the other. */
bool clash(const QKeySequence &a, const QKeySequence &b)
{
    return a.matches(b) != QKeySequence::NoMatch || b.matches(a) != QKeySequence::NoMatch;
}

/** The names of the keys, for example {{"Ctrl", "K"}, {"B"}} for "Ctrl+K, B". Each list is pressed at once. */
QList<QStringList> caps(const QKeySequence &keys)
{
    QList<QStringList> result;
    for (int i = 0; i < keys.count(); ++i) {
        const QKeyCombination combination = keys[i];
        QStringList names;
        const std::pair<Qt::KeyboardModifier, const char *> modifiers[]{{Qt::MetaModifier, "Meta"},
                                                                        {Qt::ControlModifier, "Ctrl"},
                                                                        {Qt::AltModifier, "Alt"},
                                                                        {Qt::ShiftModifier, "Shift"},
                                                                        {Qt::KeypadModifier, "Num"}};
        for (const auto &[modifier, name] : modifiers) {
            if (combination.keyboardModifiers() & modifier) {
                names << QCoreApplication::translate("QShortcut", name);
            }
        }
        if (combination.key() != 0) {
            names << text(QKeySequence(combination.key()));
        }
        result << names;
    }
    return result;
}

QString setTitle(const QString &name)
{
    return name == DefaultSet ? i18nc("@item the set of shortcuts that comes with Boring Files", "Default") : name;
}

/** The file where KDE keeps \a set for \a component, for example for Dolphin or for the terminal. */
QString setFile(const QString &component, const QString &set)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QLatin1String("/%1/shortcuts/%2").arg(component, set);
}

/** Whether the action is a field on the toolbar. It does nothing when its keys are pressed. */
bool isField(const QString &name)
{
    return name == QLatin1String("url_navigators") || name == QLatin1String("zoom");
}

/** Whether KDE lets the user change the shortcut of \a action. */
bool isUsable(const QAction *action)
{
    const QVariant value = action->property("isShortcutConfigurable");
    return !action->objectName().startsWith(QLatin1String("unnamed-")) && (!value.isValid() || value.toBool());
}
}

/** A row with an action and its keys. The buttons at the end of the row are only painted, they are no widgets. */
class VbdShortcutRow : public PlainButton
{
public:
    /** The parts of the row that do something when they are clicked. */
    enum Kind {
        KeysPart,
        Add, // adds second keys
        Usual, // brings back the usual keys
        More // opens the menu
    };
    struct Part {
        Kind kind;
        int index; // of the keys, for KeysPart
        QRect rect;
    };

    VbdShortcutRow(KActionCollection *collection, QAction *action, const QString &title, bool global, QWidget *parent)
        : PlainButton(parent)
        , collection(collection)
        , action(action)
        , name(action->objectName())
        , global(global)
    {
        setText(title);
        setFixedHeight(36);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFocusPolicy(Qt::ClickFocus); // Tab goes to only one of the rows, see focused(), and the arrow keys to the others
        sync();
    }

    const QPointer<KActionCollection> collection;
    const QPointer<QAction> action;
    const QString name;
    const bool global;
    Keys keys, usual;

    // The window sets what the row does
    std::function<void(int)> record; // waits for new keys in place of those with this index
    std::function<void()> reset;
    std::function<void(const QPoint &)> menu;
    std::function<void(int)> move; // the focus, -1 is up and 1 is down
    std::function<void()> focused; // the row has got the focus
    std::function<void()> removeLast;

    /** Takes the current keys from the action. */
    void sync()
    {
        if (action) {
            keys = keysOf(action, global);
            usual = cleaned(usualKeys(action, global));
            setAccessibleName(keys.isEmpty() ? text() : text() + QStringLiteral(", ") + ::text(keys));
            update();
        }
    }

    bool changed() const
    {
        return keys != usual;
    }

    /** Everything that the row can be found by. */
    QString words() const
    {
        QStringList all{text()};
        if (action) {
            all << plain(action->text()) << plain(action->iconText()) << action->toolTip();
        }
        for (const QKeySequence &sequence : keys) {
            all << ::text(sequence);
        }
        return all.join(QLatin1Char('\n'));
    }

    void setRecording(bool on)
    {
        m_recording = on;
        m_live = {};
        update();
    }

    /** Shows the keys that are held down at the moment. */
    void setLive(const QKeySequence &live)
    {
        m_live = live;
        update();
    }

    /** The visible parts, from the edge of the row to the name. */
    QList<Part> parts() const
    {
        QList<Part> result;
        int right = width() - 12;
        for (int i = keys.size() - 1; i >= 0; --i) {
            const int width = capsWidth(keys.at(i));
            result << Part{KeysPart, i, QRect(right - width, 6, width, 24)};
            right -= width + 12;
        }
        if (keys.isEmpty() && active()) {
            right -= fontMetrics().horizontalAdvance(invitation()) + 12;
        }
        right += 4;
        const auto button = [&](Kind kind, bool present) {
            if (present) {
                right -= 24;
                result << Part{kind, 0, QRect(right, 6, 24, 24)};
                right -= 2;
            }
        };
        button(Usual, changed());
        button(Add, active() && keys.size() == 1);
        button(More, active());
        for (Part &part : result) {
            part.rect = QStyle::visualRect(layoutDirection(), rect(), part.rect);
        }
        return result;
    }

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            const auto *help = static_cast<QHelpEvent *>(event);
            QString tip;
            if (const auto part = partAt(help->pos())) {
                tip = part->kind == KeysPart ? i18nc("@info:tooltip", "Click to change these keys")
                    : part->kind == Add      ? i18nc("@info:tooltip", "Add second keys")
                    : part->kind == Usual    ? usual.isEmpty() ? i18nc("@info:tooltip", "Back to usual: no keys")
                                                               : i18nc("@info:tooltip %1 is a shortcut", "Back to usual: %1", ::text(usual))
                                             : i18nc("@info:tooltip", "More");
            } else if (action) {
                QStringList lines;
                if (m_elided) {
                    lines << text();
                }
                if (const QString original = plain(action->text()); original.compare(text(), Qt::CaseInsensitive) != 0) {
                    lines << original;
                }
                tip = lines.join(QLatin1Char('\n'));
            }
            QToolTip::showText(help->globalPos(), tip, this);
            return true;
        }
        if (event->type() == QEvent::HoverMove || event->type() == QEvent::HoverLeave) {
            update();
        }
        return PlainButton::event(event);
    }

    void focusInEvent(QFocusEvent *event) override
    {
        m_byKeyboard = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
        PlainButton::focusInEvent(event);
        focused();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        const int key = event->key();
        if (key == Qt::Key_Up || key == Qt::Key_Down) {
            move(key == Qt::Key_Up ? -1 : 1);
        } else if (key == Qt::Key_Menu || (key == Qt::Key_F10 && event->modifiers() & Qt::ShiftModifier)) {
            menu(mapToGlobal(QStyle::visualPos(layoutDirection(), rect(), QPoint(38, height()))));
        } else if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
            removeLast();
        } else if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space) {
            record(0);
        } else {
            QWidget::keyPressEvent(event);
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const bool inside = isDown() && rect().contains(event->position().toPoint());
        setDown(false);
        if (event->button() != Qt::LeftButton || !inside) {
            return;
        }
        const auto part = partAt(event->position().toPoint());
        if (!part || part->kind == KeysPart) {
            record(part ? part->index : 0);
        } else if (part->kind == Add) {
            record(keys.size());
        } else if (part->kind == Usual) {
            reset();
        } else {
            menu(mapToGlobal(part->rect.bottomLeft() + QPoint(0, 4)));
        }
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (event->reason() == QContextMenuEvent::Mouse) {
            menu(event->globalPos());
        }
        event->accept();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool hover = underMouse();
        if (hover || m_recording) {
            VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, 0.05));
        }
        if (action && !action->icon().isNull()) {
            painter.drawPixmap(flip(QRect(12, 10, 16, 16)).topLeft(), action->icon().pixmap(QSize(16, 16), devicePixelRatioF()));
        }
        const int nameEnd = m_recording ? paintField(&painter) : paintParts(&painter);
        const QRect line(38, 0, nameEnd - 38 - 12, height());
        const QString shown = fontMetrics().elidedText(text(), Qt::ElideRight, line.width());
        m_elided = shown != text();
        painter.setPen(VbdMenu::tint(this, 1));
        painter.drawText(flip(line), Qt::AlignVCenter | Qt::AlignAbsolute | (isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft), shown);
        if (!m_recording) {
            paintRing(&painter, rect(), 6);
        }
    }

private:
    static constexpr int CapGap = 3; // between two keys
    static constexpr int SequenceGap = 12; // for the comma in "Ctrl+K, B"

    /** Mirrors \a rect for languages that are written from right to left. */
    QRect flip(const QRect &rect) const
    {
        return QStyle::visualRect(layoutDirection(), this->rect(), rect);
    }

    /** Paints the field that waits for the keys. Returns where the space for the name ends. */
    int paintField(QPainter *painter) const
    {
        const QString wait = i18nc("@info in a field that waits for a shortcut", "Press the keys…");
        const int fieldWidth = qMax(150, qMax(fontMetrics().horizontalAdvance(wait), capsWidth(m_live)) + 24);
        const QRect field(width() - 8 - fieldWidth, 4, fieldWidth, 28);
        VbdMenu::plate(painter, flip(field), 6, palette().color(QPalette::Base), VbdMenu::styleColor("BorderFocus", palette().color(QPalette::Highlight)), 1.5);
        if (m_live.isEmpty()) {
            painter->setPen(VbdMenu::tint(this, 0.7));
            painter->drawText(flip(field), Qt::AlignCenter, wait);
        } else {
            paintCaps(painter, flip(QRect(field.right() + 1 - 12 - capsWidth(m_live), 6, capsWidth(m_live), 24)), m_live, true);
        }
        return field.left();
    }

    /** Paints the keys and the buttons. Returns where the space for the name ends. */
    int paintParts(QPainter *painter) const
    {
        int nameEnd = width() - 12;
        const QPoint pointer = underMouse() ? mapFromGlobal(QCursor::pos()) : QPoint(-1, -1);
        const auto all = parts();
        for (const Part &part : all) {
            const bool hovered = part.rect.contains(pointer);
            nameEnd = qMin(nameEnd, flip(part.rect).left());
            if (part.kind == KeysPart) {
                paintCaps(painter, part.rect, keys.at(part.index), hovered);
                continue;
            }
            if (hovered) {
                VbdMenu::plate(painter, part.rect, 4, VbdMenu::tint(this, 0.12));
            }
            const QString icon = part.kind == Add ? QStringLiteral("list-add")
                : part.kind == Usual              ? QStringLiteral("edit-reset")
                                                  : QStringLiteral("overflow-menu");
            paintIcon(painter, QIcon::fromTheme(icon), part.rect.topLeft() + QPoint(4, 4), VbdMenu::tint(this, hovered ? 1 : 0.7));
        }
        if (keys.isEmpty() && active()) {
            painter->setPen(VbdMenu::tint(this, 0.6));
            painter->drawText(flip(rect().adjusted(0, 0, -12, 0)),
                              Qt::AlignVCenter | Qt::AlignAbsolute | (isRightToLeft() ? Qt::AlignLeft : Qt::AlignRight),
                              invitation());
        }
        return nameEnd;
    }

    /** Whether to show the buttons. The focus only counts when it was moved with the keyboard. */
    bool active() const
    {
        return underMouse() || (hasFocus() && m_byKeyboard);
    }

    QString invitation() const
    {
        return i18nc("@info on an action without a shortcut", "Set keys");
    }

    std::optional<Part> partAt(const QPoint &pos) const
    {
        const auto all = parts();
        for (const Part &part : all) {
            if (part.rect.contains(pos)) {
                return part;
            }
        }
        return {};
    }

    QFont capFont() const
    {
        return pixelFont(this, 12);
    }

    int capWidth(const QString &name) const
    {
        return qMax(22, QFontMetrics(capFont()).horizontalAdvance(name) + 12);
    }

    int capsWidth(const QKeySequence &sequence) const
    {
        int width = 0;
        const auto all = caps(sequence);
        for (const QStringList &names : all) {
            width += width ? SequenceGap : 0;
            for (const QString &name : names) {
                width += capWidth(name) + CapGap;
            }
            width -= CapGap;
        }
        return qMax(0, width);
    }

    /** Paints each key on a small plate. The order is from left to right in every language, as on the keyboard. */
    void paintCaps(QPainter *painter, const QRect &rect, const QKeySequence &sequence, bool strong) const
    {
        painter->save();
        painter->setFont(capFont());
        int x = rect.left();
        const auto all = caps(sequence);
        for (int i = 0; i < all.size(); ++i) {
            if (i > 0) {
                painter->setPen(VbdMenu::tint(this, 0.6));
                painter->drawText(QRect(x, rect.top(), SequenceGap, rect.height()), Qt::AlignCenter, QStringLiteral(","));
                x += SequenceGap;
            }
            for (const QString &name : all.at(i)) {
                const QRect cap(x, rect.top() + 1, capWidth(name), 22);
                VbdMenu::plate(painter, cap, 4, VbdMenu::tint(this, strong ? 0.14 : 0.07), VbdMenu::tint(this, strong ? 0.3 : 0.14));
                painter->setPen(VbdMenu::tint(this, strong ? 1 : 0.9));
                painter->drawText(cap, Qt::AlignCenter, name);
                x += cap.width() + CapGap;
            }
            x -= CapGap;
        }
        painter->restore();
    }

    bool m_recording = false;
    bool m_byKeyboard = false; // the focus came with Tab or the arrow keys
    bool m_elided = false; // the name did not fit
    QKeySequence m_live;
};

namespace
{
/** The button for the main answer to a question. It is red when the answer deletes something. */
class AnswerButton : public PlainButton
{
public:
    AnswerButton(const QString &text, bool danger, QWidget *parent)
        : PlainButton(parent)
        , m_danger(danger)
    {
        setText(text);
        setFixedHeight(28);
    }

    QSize sizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(text()) + 24, 28);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QColor fill = m_danger ? QColor(0xc4, 0x38, 0x38) : VbdMenu::styleColor("AccentFill", palette().color(QPalette::Highlight));
        if (!isEnabled()) {
            fill = VbdMenu::tint(this, 0.05);
        } else if (isDown() || underMouse()) {
            fill = isDown() ? fill.darker(112) : fill.lighter(112);
        }
        VbdMenu::plate(&painter, rect(), 6, fill);
        painter.setPen(isEnabled() ? QColor(Qt::white) : VbdMenu::tint(this, 0.6));
        painter.drawText(rect(), Qt::AlignCenter, text());
        paintRing(&painter, rect(), 6);
    }

private:
    bool m_danger;
};
}

/** A question inside the window, see VbdShortcutsDialog::ask(). */
class VbdShortcutNotice : public QWidget
{
public:
    VbdShortcutNotice(const QString &text, const QString &answer, bool danger, QWidget *parent)
        : QWidget(parent)
        , answer(new AnswerButton(answer, danger, this))
        , cancel(createCompactButton(i18nc("@action:button", "Cancel"), this))
    {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(12, 10, 12, 12);
        layout->setSpacing(10);
        label = new QLabel(text, this);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        layout->addWidget(label);
        line = new QHBoxLayout;
        line->setSpacing(8);
        line->addWidget(this->answer);
        line->addWidget(cancel);
        line->addStretch(1);
        layout->addLayout(line);
        setAccessibleName(text);
    }

    QLabel *label;
    QHBoxLayout *line;
    QAbstractButton *answer, *cancel;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        VbdMenu::plate(&painter, rect(), 6, VbdMenu::tint(this, 0.06), VbdMenu::tint(this, 0.1));
    }
};

// ---- The window

VbdShortcutsDialog::VbdShortcutsDialog(KXmlGuiWindow *window)
    : QDialog(window)
    , m_window(window)
    , m_recorder(new KKeySequenceRecorder(nullptr, this))
    , m_navGroup(new QButtonGroup(this))
{
    setWindowTitle(markedTitle(i18nc("@title:window", "Keyboard Shortcuts")));

    auto *layout = bareLayout<QVBoxLayout>(this);
    addHeader(layout);
    auto *body = new QHBoxLayout;
    body->setContentsMargins(8, 0, 0, 8);
    body->setSpacing(0);
    addSidebar(body);
    m_area = createScrollArea(this);
    m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_area->setFocusPolicy(Qt::NoFocus);
    body->addWidget(m_area, 1);
    layout->addLayout(body, 1);

    connect(m_navGroup, &QButtonGroup::idClicked, this, &VbdShortcutsDialog::showPage);
    connectRecorder();
    fixUsualKeysOfCut();

    // The actions of the right-click menu are created anew when its settings change
    m_rebuildTimer.setSingleShot(true);
    connect(&m_rebuildTimer, &QTimer::timeout, this, &VbdShortcutsDialog::rebuild);
    connect(window->actionCollection(), &KActionCollection::changed, &m_rebuildTimer, qOverload<>(&QTimer::start));

    rebuild();
    showPage(VbdActions::Around);
    m_navGroup->button(VbdActions::Around)->setFocus(Qt::MouseFocusReason);

    setMinimumSize(620, 420);
    resize(860, 640);
    create();
    restoreWindowSize(this, QStringLiteral("ShortcutsWindow"));
}

void VbdShortcutsDialog::addHeader(QVBoxLayout *layout)
{
    auto *header = new Header(this);
    header->setFixedHeight(46);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(8, 0, 6, 0);
    headerLayout->setSpacing(0);
    m_search = createSearchField(i18nc("@info:placeholder", "Search"), header);
    m_search->setAccessibleName(i18nc("@label:textbox", "Search by name or keys"));
    m_byKeys = m_search->addAction(QIcon::fromTheme(QStringLiteral("configure-shortcuts")), QLineEdit::TrailingPosition);
    m_byKeys->setToolTip(i18nc("@info:tooltip", "Find out what keys do: press them"));
    connect(m_byKeys, &QAction::triggered, this, &VbdShortcutsDialog::searchByKeys);
    m_search->setFixedWidth(SidebarWidth);
    m_search->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, [this] {
        m_searchKeys = {};
        filter();
    });
    headerLayout->addWidget(m_search);
    headerLayout->addSpacing(28);
    m_title = new QLabel(header);
    m_title->setFont(pixelFont(this, 15, QFont::DemiBold));
    headerLayout->addWidget(m_title, 1);
    m_menuButton = createCompactButton(i18nc("@action:button opens a menu", "More…"), header);
    m_menuButton->setToolTip(i18nc("@info:tooltip", "Sets of shortcuts, files and printing"));
    connect(m_menuButton, &QAbstractButton::clicked, this, [this] {
        auto *menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        fillMenu(menu);
        const int left = isRightToLeft() ? 0 : m_menuButton->width() - menu->sizeHint().width(); // so that it stays inside the window
        menu->popup(m_menuButton->mapToGlobal(QPoint(left, m_menuButton->height() + 4)));
    });
    headerLayout->addWidget(m_menuButton);
    headerLayout->addSpacing(8);
    addCloseButton(headerLayout, this, &QWidget::close);
    layout->addWidget(header);
}

/** The list of pages, which rebuild() fills, and the buttons below it. */
void VbdShortcutsDialog::addSidebar(QHBoxLayout *body)
{
    auto *card = new Card(this);
    card->setFixedWidth(SidebarWidth);
    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);
    m_nav = new QWidget(card);
    m_navLayout = bareLayout<QVBoxLayout>(m_nav);
    layout->addWidget(m_nav);
    layout->addStretch(1);
    m_setButton = new FootButton({}, card);
    m_setButton->setToolTip(i18nc("@info:tooltip", "Sets of shortcuts"));
    connect(m_setButton, &QAbstractButton::clicked, m_menuButton, &QAbstractButton::click);
    layout->addWidget(m_setButton);
    auto *foot = new QHBoxLayout;
    foot->setSpacing(4);
    m_undoButton = new FootButton(i18nc("@action:button", "Undo"), card);
    connect(m_undoButton, &QAbstractButton::clicked, this, &VbdShortcutsDialog::undo);
    foot->addWidget(m_undoButton);
    m_resetButton = new FootButton(i18nc("@action:button", "Reset"), card);
    m_resetButton->setToolTip(i18nc("@info:tooltip", "The usual keys for everything"));
    connect(m_resetButton, &QAbstractButton::clicked, this, &VbdShortcutsDialog::resetAll);
    foot->addWidget(m_resetButton);
    layout->addLayout(foot);
    body->addWidget(card);
}

void VbdShortcutsDialog::connectRecorder()
{
    connect(m_recorder, &KKeySequenceRecorder::currentKeySequenceChanged, this, [this] {
        if (m_row && m_recorder->isRecording()) {
            m_row->setLive(m_recorder->currentKeySequence());
        }
    });
    connect(m_recorder, &KKeySequenceRecorder::recordingChanged, this, [this] {
        if (!m_recorder->isRecording()) {
            m_search->setPlaceholderText(i18nc("@info:placeholder", "Search"));
            if (m_row) {
                m_row->setRecording(false);
            }
        }
    });
    connect(m_recorder, &KKeySequenceRecorder::gotKeySequence, this, &VbdShortcutsDialog::recorded);
}

/**
 * Removes Shift+Del from the usual keys of "Cut".
 *
 * KDE gives these keys to both "Cut" and "Delete", and KXmlGuiWindow::checkAmbiguousShortcuts() takes them away from "Cut" at
 * every start. So the user has not changed anything, and "Cut" must not get them back with its usual keys.
 */
void VbdShortcutsDialog::fixUsualKeysOfCut()
{
    const KActionCollection *actions = m_window->actionCollection();
    QAction *cut = actions->action(KStandardAction::name(KStandardAction::Cut));
    QAction *remove = actions->action(KStandardAction::name(KStandardAction::DeleteFile));
    if (!cut || !remove) {
        return;
    }
    const Keys taken = usualKeys(remove, false);
    for (const char *property : {"defaultShortcuts", "_k_DefaultShortcut"}) {
        Keys usual = cut->property(property).value<Keys>();
        usual.removeIf([&taken](const QKeySequence &keys) {
            return taken.contains(keys);
        });
        cut->setProperty(property, QVariant::fromValue(usual));
    }
}

VbdShortcutsDialog::~VbdShortcutsDialog()
{
    m_recorder->disconnect(this);
    saveWindowSize(this, QStringLiteral("ShortcutsWindow"));
}

void VbdShortcutsDialog::setTerminal(KActionCollection *terminal)
{
    if (terminal == m_terminal) {
        return;
    }
    if (m_terminal) {
        disconnect(m_terminal, nullptr, &m_rebuildTimer, nullptr);
    }
    m_terminal = terminal;
    if (terminal) {
        completeSet(terminal);
        connect(terminal, &KActionCollection::changed, &m_rebuildTimer, qOverload<>(&QTimer::start));
        connect(terminal, &QObject::destroyed, &m_rebuildTimer, qOverload<>(&QTimer::start));
    }
    rebuild();
}

QList<KActionCollection *> VbdShortcutsDialog::collections() const
{
    QList<KActionCollection *> result{m_window->actionCollection()};
    if (m_terminal) {
        result << m_terminal;
    }
    return result;
}

// ---- Pages and rows

/** A title in the list of pages. */
void VbdShortcutsDialog::addCaption(const QString &title)
{
    auto *label = new Caption(title, 12, m_nav);
    label->setFont(pixelFont(label, 12, QFont::DemiBold));
    label->setContentsMargins(12, m_navLayout->count() ? 14 : 8, 12, 6);
    m_navLayout->addWidget(label);
}

void VbdShortcutsDialog::addPage(int id, const QString &title, const QString &icon)
{
    auto *button = new NavButton(title, icon, m_nav);
    m_navGroup->addButton(button, id);
    m_navLayout->addWidget(button);
    m_pages << Page{id, title, button, nullptr};
}

VbdShortcutsDialog::Section &VbdShortcutsDialog::addSection(int page, const QString &title, bool rare)
{
    auto *layout = static_cast<QVBoxLayout *>(m_content->layout());
    Section section{page, rare, new QLabel(title, m_content), new QWidget(m_content), {}};
    section.title->setFont(pixelFont(this, 13, QFont::DemiBold));
    section.title->setContentsMargins(12, 20, 12, 4);
    layout->addWidget(section.title);
    bareLayout<QVBoxLayout>(section.box);
    layout->addWidget(section.box);
    m_sections << section;
    return m_sections.last();
}

void VbdShortcutsDialog::addRow(Section &section, KActionCollection *collection, QAction *action, const QString &title, bool global)
{
    auto *row = new VbdShortcutRow(collection, action, title.isEmpty() ? plain(action->text()) : title, global, section.box);
    row->record = [this, row](int index) {
        record(row, index);
    };
    row->reset = [this, row] {
        setKeys(row, row->usual);
    };
    row->menu = [this, row](const QPoint &pos) {
        showRowMenu(row, pos);
    };
    row->move = [this, row](int direction) {
        step(row, direction);
    };
    row->removeLast = [this, row] {
        if (!row->keys.isEmpty()) {
            setKeys(row, row->keys.mid(0, row->keys.size() - 1));
        }
    };
    row->focused = [this, row] {
        const auto all = rows();
        for (VbdShortcutRow *other : all) {
            other->setFocusPolicy(other == row ? Qt::StrongFocus : Qt::ClickFocus);
        }
    };
    section.box->layout()->addWidget(row);
    section.rows << row;
}

void VbdShortcutsDialog::rebuild()
{
    m_rebuildTimer.stop();
    stopRecording();
    m_row = nullptr;
    const int scroll = m_area->verticalScrollBar()->value();
    QSet<int> withRareShown;
    for (const Page &page : std::as_const(m_pages)) {
        if (page.more && page.more->isChecked()) {
            withRareShown << page.id;
        }
        delete page.button;
    }
    m_pages.clear();
    m_sections.clear();
    m_notice = nullptr;
    clearLayout(m_navLayout);
    delete m_area->takeWidget();

    m_content = new QWidget;
    m_content->setMaximumWidth(ContentWidth + 32);
    auto *layout = new QVBoxLayout(m_content);
    layout->setContentsMargins(16, 0, 16, 16);
    layout->setSpacing(0);
    layout->setAlignment(Qt::AlignTop);
    m_hint = new Caption({}, 12, m_content);
    m_hint->setContentsMargins(12, 8, 12, 8);
    layout->addWidget(m_hint);
    m_nothing = new Caption({}, 13, m_content);
    m_nothing->setContentsMargins(12, 8, 12, 8);
    layout->addWidget(m_nothing);

    addPages(withRareShown);

    m_area->setWidget(m_content);
    m_content->setAutoFillBackground(false);
    shareMarginWithScrollBar(m_area, layout);
    if (!m_navGroup->button(m_page)) {
        m_page = VbdActions::Around;
    }
    sync();
    filter();
    m_area->verticalScrollBar()->setValue(scroll);
}

void VbdShortcutsDialog::addPages(const QSet<int> &withRareShown)
{
    const auto groups = VbdActions::groups(m_window->actionCollection());
    const auto addActionPage = [&](VbdActions::Page id, const QString &title, const char *icon) {
        addPage(id, title, QLatin1String(icon));
        addActions(id, groups, withRareShown.contains(id));
    };
    addCaption(i18nc("@title:group of pages", "Boring Files"));
    addActionPage(VbdActions::Around, i18nc("@title:group of toolbar buttons", "Getting around"), "go-home");
    addActionPage(VbdActions::View, i18nc("@title:group of toolbar buttons", "View"), "view-list-icons");
    addActionPage(VbdActions::Files, i18nc("@title:group of toolbar buttons", "Files"), "vbd-place-documents");
    addActionPage(VbdActions::Windows, i18nc("@title:group of toolbar buttons", "Windows and tabs"), "window-new");
    addActionPage(VbdActions::Panels, i18nc("@title:group of toolbar buttons", "Panels"), "sidebar-show-symbolic");
    addActionPage(VbdActions::Program, i18nc("@title:group of toolbar buttons", "Boring Files"), "configure");

    const bool hasServices = std::any_of(groups.cbegin(), groups.cend(), [](const VbdActions::Group &group) {
        return group.page == VbdActions::ContextMenu && !group.actions.isEmpty();
    });
    const bool hasTerminal = m_terminal && !m_terminal->isEmpty();
    QList<std::pair<KActionCollection *, QAction *>> globalActions;
    const auto all = collections();
    for (KActionCollection *collection : all) {
        const auto actions = collection->actions();
        for (QAction *action : actions) {
            if (isUsable(action) && KGlobalAccel::self()->hasShortcut(action)) {
                globalActions.emplace_back(collection, action);
            }
        }
    }
    if (hasServices || hasTerminal || !globalActions.isEmpty()) {
        addCaption(i18nc("@title:group of pages", "Also"));
    }
    if (hasServices) {
        addActionPage(VbdActions::ContextMenu, i18nc("@title:group of toolbar buttons", "Right-click menu"), "overflow-menu");
    }
    if (hasTerminal) {
        addPage(Terminal, i18nc("@title:group of shortcuts", "Terminal"), QStringLiteral("vbd-terminal"));
        Section &section = addSection(Terminal, m_pages.last().title, false);
        QList<QAction *> actions = m_terminal->actions();
        std::sort(actions.begin(), actions.end(), [](const QAction *a, const QAction *b) {
            return plain(a->text()).localeAwareCompare(plain(b->text())) < 0;
        });
        for (QAction *action : std::as_const(actions)) {
            if (isUsable(action)) {
                addRow(section, m_terminal, action, {});
            }
        }
    }
    if (!globalActions.isEmpty()) {
        addPage(Everywhere, i18nc("@title:group of shortcuts that work in every program", "In every program"), QStringLiteral("vbd-place-desktop"));
        Section &section = addSection(Everywhere, m_pages.last().title, false);
        for (const auto &[collection, action] : std::as_const(globalActions)) {
            addRow(section, collection, action, {}, true);
        }
    }
    addCaption(i18nc("@title:group of pages", "Yours"));
    addPage(Changed, i18nc("@title:group of shortcuts", "Changed"), QStringLiteral("document-edit"));
}

/**
 * Adds the rows for \a page, which must be the last one that was added.
 *
 * Rare actions are hidden behind the button "More shortcuts", but not those that have keys.
 */
void VbdShortcutsDialog::addActions(VbdActions::Page page, const QList<VbdActions::Group> &groups, bool showRare)
{
    auto *collection = m_window->actionCollection();
    const auto usableAction = [collection](const VbdActions::Entry &entry) -> QAction * {
        QAction *action = collection->action(entry.name);
        return action && isUsable(action) && (!isField(entry.name) || !action->shortcuts().isEmpty()) ? action : nullptr;
    };
    Section &common = addSection(page, m_pages.last().title, false);
    QList<VbdActions::Group> rare;
    for (const VbdActions::Group &group : groups) {
        if (group.page != page) {
            continue;
        }
        VbdActions::Group rest{group.title, group.page, true, {}};
        for (const VbdActions::Entry &entry : group.actions) {
            QAction *action = usableAction(entry);
            if (!action) {
                continue;
            }
            if (group.rare && page != VbdActions::ContextMenu && keysOf(action, false).isEmpty()) {
                rest.actions << entry;
            } else {
                addRow(common, collection, action, entry.title);
            }
        }
        if (!rest.actions.isEmpty()) {
            rare << rest;
        }
    }
    if (rare.isEmpty()) {
        return;
    }

    auto *line = new QWidget(m_content);
    auto *lineLayout = new QHBoxLayout(line);
    lineLayout->setContentsMargins(12, 20, 12, 0);
    auto *more = createMoreButton(i18nc("@action:button", "More shortcuts"), i18nc("@action:button", "Fewer shortcuts"), line);
    more->setChecked(showRare);
    connect(more, &QAbstractButton::toggled, this, &VbdShortcutsDialog::filter);
    lineLayout->addWidget(more);
    m_content->layout()->addWidget(line);
    m_pages.last().more = more;
    for (const VbdActions::Group &group : std::as_const(rare)) {
        Section &section = addSection(page, group.title, true);
        for (const VbdActions::Entry &entry : group.actions) {
            addRow(section, collection, usableAction(entry), entry.title);
        }
    }
}

QList<VbdShortcutRow *> VbdShortcutsDialog::rows() const
{
    QList<VbdShortcutRow *> result;
    for (const Section &section : m_sections) {
        result << section.rows;
    }
    return result;
}

void VbdShortcutsDialog::showPage(int id)
{
    closeNotice();
    m_page = id;
    if (m_search->text().isEmpty()) {
        filter();
    } else {
        m_search->clear();
    }
    m_area->verticalScrollBar()->setValue(0);
}

void VbdShortcutsDialog::filter()
{
    const QStringList words = m_search->text().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const bool searching = !words.isEmpty();
    const bool fromAllPages = searching || m_page == Changed;
    const auto fits = [&](const VbdShortcutRow *row) {
        if (!m_searchKeys.isEmpty()) {
            return std::any_of(row->keys.cbegin(), row->keys.cend(), [this](const QKeySequence &keys) {
                return clash(keys, m_searchKeys);
            });
        }
        return searching ? VbdActions::fits(row->words(), words) : row->changed();
    };
    bool showRare = false;
    for (const Page &page : std::as_const(m_pages)) {
        page.button->setChecked(!searching && page.id == m_page);
        if (page.more) {
            page.more->parentWidget()->setVisible(!fromAllPages && page.id == m_page);
            showRare |= page.id == m_page && page.more->isChecked();
        }
        if (page.id == m_page) {
            m_title->setText(searching ? i18nc("@title", "Search") : page.title);
        }
    }
    if (searching) {
        m_navGroup->setExclusive(false); // an exclusive group always keeps one button checked
        for (const Page &page : std::as_const(m_pages)) {
            page.button->setChecked(false);
        }
        m_navGroup->setExclusive(true);
    }
    VbdShortcutRow *first = nullptr;
    bool reachable = false; // whether Tab can go to a visible row
    for (const Section &section : std::as_const(m_sections)) {
        bool any = false;
        for (VbdShortcutRow *row : section.rows) {
            const bool visible = fromAllPages ? fits(row) : section.page == m_page && (!section.rare || showRare);
            row->setVisible(visible);
            any |= visible;
            first = first || !visible ? first : row;
            reachable |= visible && row->focusPolicy() == Qt::StrongFocus;
        }
        section.title->setVisible(any && (fromAllPages || section.rare));
        section.box->setVisible(any);
    }
    if (first && !reachable) {
        first->focused();
    }
    m_hint->setText(m_page == Changed && !searching ? i18nc("@info", "Shortcuts that differ from the usual ones")
                                                    : i18nc("@info", "Click a row, then press the new keys. Esc leaves everything as it was."));
    m_hint->setVisible(first);
    m_nothing->setVisible(!first);
    QString nothing = searching ? i18nc("@info", "Nothing found. Try another word.") : i18nc("@info", "Nothing has been changed yet.");
    if (!m_searchKeys.isEmpty()) {
        nothing = i18nc("@info %1 is a shortcut", "Boring Files does nothing on %1.", text(m_searchKeys));
        const auto users = KGlobalAccel::globalShortcutsByKey(m_searchKeys);
        for (const KGlobalShortcutInfo &user : users) {
            nothing += QLatin1Char('\n')
                + i18nc("@info %1 is an action, %2 a program", "In every program it means “%1” (%2).", user.friendlyName(), user.componentFriendlyName());
        }
    }
    m_nothing->setText(nothing);
    if (searching) {
        m_area->verticalScrollBar()->setValue(0);
    }
}

void VbdShortcutsDialog::sync()
{
    bool changed = false;
    const auto all = rows();
    for (VbdShortcutRow *row : all) {
        row->sync();
        changed |= row->changed();
    }
    m_undoButton->setEnabled(!m_undo.isEmpty());
    m_resetButton->setEnabled(changed);
    m_setButton->setText(i18nc("@action:button %1 is the name of a set of shortcuts", "Set: %1", setTitle(currentSet())));
    m_setButton->setVisible(sets().size() > 1);
    if (m_page == Changed && m_search->text().isEmpty()) {
        filter();
    }
}

void VbdShortcutsDialog::step(VbdShortcutRow *from, int direction)
{
    const auto all = rows();
    for (qsizetype i = all.indexOf(from) + direction; i >= 0 && i < all.size(); i += direction) {
        if (all.at(i)->isVisible()) {
            all.at(i)->setFocus(Qt::TabFocusReason);
            m_area->ensureWidgetVisible(all.at(i), 0, 24);
            return;
        }
    }
}

// ---- The keys

void VbdShortcutsDialog::record(VbdShortcutRow *row, int index)
{
    stopRecording();
    closeNotice();
    m_row = row;
    m_index = index;
    // A modifier alone, for example Meta, can only be a shortcut for every program
    const auto patterns = KKeySequenceRecorder::Key | KKeySequenceRecorder::ModifierAndKey;
    m_recorder->setPatterns(row && row->global ? patterns | KKeySequenceRecorder::Modifier : patterns);
    m_recorder->setMultiKeyShortcutsAllowed(!row || !row->global);
    m_recorder->setWindow(windowHandle());
    m_recorder->startRecording();
    windowHandle()->removeEventFilter(this);
    windowHandle()->installEventFilter(this); // the last filter is asked first, so before the one of the recorder
    if (row) {
        row->setRecording(true);
    }
}

void VbdShortcutsDialog::searchByKeys()
{
    m_search->clear();
    record(nullptr, 0);
    m_search->setPlaceholderText(i18nc("@info in a field that waits for a shortcut", "Press the keys…"));
}

void VbdShortcutsDialog::stopRecording()
{
    if (m_recorder->isRecording()) {
        m_recorder->cancelRecording();
    }
}

void VbdShortcutsDialog::recorded(const QKeySequence &keys)
{
    if (keys.isEmpty()) {
        return;
    }
    if (m_row) {
        assign(m_row, m_index, keys);
        return;
    }
    m_search->setText(text(keys));
    m_searchKeys = keys;
    filter();
}

VbdShortcutsDialog::Conflict VbdShortcutsDialog::conflict(const VbdShortcutRow *row, const QKeySequence &keys) const
{
    Conflict result;
    findOwnConflicts(row, keys, &result);
    findGlobalConflicts(row, keys, &result);
    const auto standard = KStandardShortcut::find(keys);
    if (result.lines.isEmpty() && standard != KStandardShortcut::AccelNone && !row->usual.contains(keys)) {
        result.lines << i18nc("@info %1 is a shortcut, %2 what it does in most programs",
                              "%1 usually means “%2” in programs.",
                              text(keys),
                              plain(KStandardShortcut::label(standard)));
    }
    return result;
}

/** Looks for other actions of this program that use \a keys. */
void VbdShortcutsDialog::findOwnConflicts(const VbdShortcutRow *row, const QKeySequence &keys, Conflict *result) const
{
    QHash<const QAction *, QString> titles;
    const auto all = rows();
    for (const VbdShortcutRow *other : all) {
        titles.insert(other->action, other->text());
    }
    const QString shown = text(keys);
    const auto owners = collections();
    for (KActionCollection *collection : owners) {
        const auto actions = collection->actions();
        for (QAction *action : actions) {
            if (action == row->action) {
                continue;
            }
            const Keys before = keysOf(action, false);
            Keys after = before;
            after.removeIf([&keys](const QKeySequence &other) {
                return clash(other, keys);
            });
            if (after == before) {
                continue;
            }
            QString title = titles.value(action, plain(action->text()));
            if (collection == m_terminal) {
                title = i18nc("@info the name of an action in the panel with the terminal", "Terminal: %1", title);
            }
            if (before.contains(keys)) {
                result->lines << i18nc("@info %1 is a shortcut, %2 an action", "%1 is already used for “%2”.", shown, title);
            } else { // for example Ctrl+K and "Ctrl+K, B"
                result->lines << i18nc("@info %1 is a shortcut, %2 an action, %3 its shortcut", "%1 gets in the way of “%2”: %3.", shown, title, text(before));
            }
            if (!KActionCollection::isShortcutsConfigurable(action)) {
                result->blocked = true;
                result->lines << i18nc("@info", "Its keys cannot be changed.");
            }
            result->changes << Change{collection, action->objectName(), false, before, after};
        }
    }
}

/** Looks for shortcuts that work in every program and use one of \a keys. */
void VbdShortcutsDialog::findGlobalConflicts(const VbdShortcutRow *row, const QKeySequence &keys, Conflict *result) const
{
    for (int i = 0; i < keys.count(); ++i) {
        const QKeySequence single(keys[i]);
        const auto users = KGlobalAccel::globalShortcutsByKey(single);
        for (const KGlobalShortcutInfo &user : users) {
            if (user.uniqueName() == row->name && user.componentUniqueName() == QCoreApplication::applicationName()) {
                continue;
            }
            result->lines << i18nc("@info %1 is a shortcut, %2 an action, %3 a program",
                                   "In every program %1 means “%2” (%3). It will not work there any more.",
                                   text(single),
                                   user.friendlyName(),
                                   user.componentFriendlyName());
            if (!result->foreign.contains(single)) {
                result->foreign << single;
            }
        }
    }
}

void VbdShortcutsDialog::assign(VbdShortcutRow *row, int index, const QKeySequence &keys)
{
    if (!row->action || row->keys.value(index) == keys) {
        return;
    }
    Keys after = row->keys;
    if (index < after.size()) {
        after[index] = keys;
    } else {
        after << keys;
    }
    Keys unique;
    for (const QKeySequence &sequence : std::as_const(after)) {
        if (!unique.contains(sequence)) {
            unique << sequence;
        }
    }
    const Conflict found = conflict(row, keys);
    const auto commit = [this, found, change = Change{row->collection, row->name, row->global, row->keys, unique}] {
        Step step{found.changes, {}, {}};
        step.changes << change;
        for (const QKeySequence &foreign : found.foreign) {
            const auto users = KGlobalAccel::globalShortcutsByKey(foreign);
            for (const KGlobalShortcutInfo &user : users) {
                step.foreign << Foreign{{user.componentUniqueName(), user.uniqueName(), user.componentFriendlyName(), user.friendlyName()}, user.keys()};
            }
            KGlobalAccel::stealShortcutSystemwide(foreign);
        }
        apply(step.changes, false);
        remember(step);
    };
    if (found.lines.isEmpty()) {
        commit();
    } else if (found.blocked) {
        ask(
            found.lines.join(QLatin1Char('\n')),
            i18nc("@action:button", "Press other keys"),
            [this, row = QPointer(row), index] {
                if (row) {
                    record(row, index);
                }
            },
            row);
    } else {
        const bool taken = !found.changes.isEmpty() || !found.foreign.isEmpty();
        ask(found.lines.join(QLatin1Char('\n')), taken ? i18nc("@action:button", "Use it here") : i18nc("@action:button", "Use it anyway"), commit, row);
    }
}

void VbdShortcutsDialog::setKeys(VbdShortcutRow *row, const Keys &keys)
{
    if (!row->action || row->keys == keys) {
        return;
    }
    // Another action may use the usual keys by now
    Conflict found;
    for (const QKeySequence &sequence : keys) {
        if (!row->keys.contains(sequence)) {
            addConflict(conflict(row, sequence), &found);
        }
    }
    const auto commit = [this, found, change = Change{row->collection, row->name, row->global, row->keys, keys}] {
        Step step{found.changes, {}, {}};
        step.changes << change;
        apply(step.changes, false);
        remember(step);
    };
    closeNotice();
    if (found.changes.isEmpty() || found.blocked) {
        commit();
    } else {
        ask(found.lines.join(QLatin1Char('\n')), i18nc("@action:button", "Use it here"), commit, row);
    }
}

/** Adds the changes of \a conflict to \a sum. If both change the same action, only the keys remain that both leave to it. */
void VbdShortcutsDialog::addConflict(const Conflict &conflict, Conflict *sum)
{
    if (conflict.changes.isEmpty()) {
        return;
    }
    sum->lines << conflict.lines;
    sum->blocked |= conflict.blocked;
    for (const Change &change : conflict.changes) {
        const auto same = std::find_if(sum->changes.begin(), sum->changes.end(), [&change](const Change &other) {
            return other.collection == change.collection && other.name == change.name;
        });
        if (same == sum->changes.end()) {
            sum->changes << change;
        } else {
            same->after.removeIf([&change](const QKeySequence &kept) {
                return !change.after.contains(kept);
            });
        }
    }
}

void VbdShortcutsDialog::apply(const QList<Change> &changes, bool back)
{
    QList<KActionCollection *> written;
    for (const Change &change : changes) {
        QAction *action = change.collection ? change.collection->action(change.name) : nullptr;
        if (!action) {
            continue;
        }
        Keys keys = back ? change.before : change.after;
        if (const Keys usual = usualKeys(action, change.global); keys == cleaned(usual)) {
            keys = usual; // KDE compares the lists one to one, and without an empty entry it would save a change
        }
        if (change.global) {
            KGlobalAccel::self()->setShortcut(action, keys, KGlobalAccel::NoAutoloading);
        } else {
            action->setShortcuts(keys);
            if (!written.contains(change.collection)) {
                written << change.collection;
            }
        }
    }
    for (const KActionCollection *collection : std::as_const(written)) {
        collection->writeSettings();
    }
}

void VbdShortcutsDialog::remember(const Step &step)
{
    m_undo << step;
    sync();
}

void VbdShortcutsDialog::undo()
{
    stopRecording();
    closeNotice();
    if (m_undo.isEmpty()) {
        return;
    }
    const Step step = m_undo.takeLast();
    if (!step.set.isEmpty()) {
        switchSet(step.set);
    }
    apply(step.changes, true);
    for (const Foreign &foreign : step.foreign) {
        QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.kglobalaccel"),
                                                              QStringLiteral("/kglobalaccel"),
                                                              QStringLiteral("org.kde.KGlobalAccel"),
                                                              QStringLiteral("setForeignShortcutKeys"));
        message << foreign.action << QVariant::fromValue(foreign.keys); // KGlobalAccel has registered the types for D-Bus
        QDBusConnection::sessionBus().call(message);
    }
    sync();
}

void VbdShortcutsDialog::resetAll()
{
    stopRecording();
    closeNotice();
    Step step;
    const auto all = rows();
    for (const VbdShortcutRow *row : all) {
        if (row->action && row->changed()) {
            step.changes << Change{row->collection, row->name, row->global, row->keys, row->usual};
        }
    }
    apply(step.changes, false);
    remember(step);
}

void VbdShortcutsDialog::showRowMenu(VbdShortcutRow *row, const QPoint &globalPos)
{
    stopRecording();
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setObjectName(QStringLiteral("vbdShortcutMenu"));
    menu->addAction(row->keys.isEmpty() ? i18nc("@action:inmenu", "Set keys") : i18nc("@action:inmenu", "Change keys"), row, [this, row] {
        record(row, 0);
    });
    if (row->keys.size() == 1) {
        menu->addAction(i18nc("@action:inmenu", "Add second keys"), row, [this, row] {
            record(row, 1);
        });
    } else if (row->keys.size() > 1) {
        menu->addAction(i18nc("@action:inmenu", "Change second keys"), row, [this, row] {
            record(row, 1);
        });
    }
    if (!row->keys.contains(QKeySequence(Qt::Key_Escape))) {
        // Esc cancels the recording, so there has to be another way to set it
        menu->addAction(i18nc("@action:inmenu the key on the keyboard", "Use the Esc key"), row, [this, row] {
            closeNotice();
            assign(row, qMin<int>(row->keys.size(), 1), QKeySequence(Qt::Key_Escape));
        });
    }
    menu->addSeparator();
    for (int i = 0; i < row->keys.size(); ++i) {
        menu->addAction(i18nc("@action:inmenu %1 is a shortcut", "Remove %1", text(row->keys.at(i))), row, [this, row, i] {
            Keys keys = row->keys;
            keys.removeAt(i);
            setKeys(row, keys);
        });
    }
    if (row->changed()) {
        menu->addAction(row->usual.isEmpty() ? i18nc("@action:inmenu", "Back to usual: no keys")
                                             : i18nc("@action:inmenu %1 is a shortcut", "Back to usual: %1", text(row->usual)),
                        row,
                        [row] {
                            row->reset();
                        });
    }
    menu->popup(globalPos);
}

// ---- Questions

VbdShortcutNotice *VbdShortcutsDialog::ask(const QString &text, const QString &answer, const std::function<void()> &accepted, VbdShortcutRow *row, bool danger)
{
    closeNotice();
    auto *notice = new VbdShortcutNotice(text, answer, danger, m_content);
    m_notice = notice;
    auto *layout = static_cast<QVBoxLayout *>(row ? row->parentWidget()->layout() : m_content->layout());
    layout->insertWidget(row ? layout->indexOf(row) + 1 : 0, notice);
    connect(notice->answer, &QAbstractButton::clicked, this, [this, accepted] {
        closeNotice();
        accepted();
    });
    connect(notice->cancel, &QAbstractButton::clicked, this, &VbdShortcutsDialog::closeNotice);
    notice->show();
    (danger ? notice->cancel : notice->answer)->setFocus(Qt::TabFocusReason);
    QTimer::singleShot(0, notice, [this, notice] { // later, because it has no size yet
        m_area->ensureWidgetVisible(notice, 0, 16);
    });
    return notice;
}

void VbdShortcutsDialog::closeNotice()
{
    if (VbdShortcutNotice *notice = std::exchange(m_notice, nullptr)) {
        const bool hadFocus = notice->isAncestorOf(focusWidget());
        notice->hide();
        notice->deleteLater();
        if (hadFocus) {
            if (m_row && m_row->isVisible()) {
                m_row->setFocus(Qt::MouseFocusReason);
            } else {
                m_nav->setFocus();
            }
        }
    }
}

void VbdShortcutsDialog::tell(const QString &text)
{
    ask(text, i18nc("@action:button", "OK"), [] { });
}

// ---- Sets, files and printing. KDE calls the sets schemes.

QString VbdShortcutsDialog::currentSet()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("Shortcut Schemes")).readEntry("Current Scheme", DefaultSet);
}

QStringList VbdShortcutsDialog::sets()
{
    QStringList result;
    const auto dirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation,
                                                QCoreApplication::applicationName() + QLatin1String("/shortcuts"),
                                                QStandardPaths::LocateDirectory);
    for (const QString &dir : dirs) {
        result << QDir(dir).entryList(QDir::Files);
    }
    result << currentSet();
    result.removeDuplicates();
    result.removeAll(DefaultSet);
    result.sort(Qt::CaseInsensitive);
    result.prepend(DefaultSet);
    return result;
}

void VbdShortcutsDialog::switchSet(const QString &name)
{
    copyButtonLooks(currentSet(), name);

    const auto all = collections();
    for (const KActionCollection *collection : all) {
        if (auto *client = const_cast<KXMLGUIClient *>(collection->parentGUIClient())) {
            client->setXMLGUIBuildDocument(QDomDocument()); // so that the file is read again
        }
    }
    m_window->guiFactory()->changeShortcutScheme(name);
    const auto *terminal = m_terminal ? m_terminal->parentGUIClient() : nullptr;
    if (terminal && terminal->factory() && terminal->factory() != m_window->guiFactory()) {
        terminal->factory()->refreshActionProperties();
        completeSet(m_terminal);
    }
    sync();
}

/**
 * KDE saves the names and icons of the toolbar buttons together with the set of shortcuts. This copies them from \a from to
 * \a to if that set has none, so that the toolbar stays the same when the set changes.
 */
void VbdShortcutsDialog::copyButtonLooks(const QString &from, const QString &to)
{
    QDomDocument document;
    document.setContent(KXMLGUIFactory::readConfigFile(m_window->xmlFile(), m_window->componentName()));
    const auto find = [&document](const QString &set) {
        const QString tag = QStringLiteral("ActionProperties");
        QDomElement element = document.documentElement().firstChildElement(tag);
        while (!element.isNull() && element.attribute(QStringLiteral("scheme"), DefaultSet) != set) {
            element = element.nextSiblingElement(tag);
        }
        return element;
    };
    const QDomElement old = find(from);
    if (old.isNull() || !find(to).isNull()) {
        return;
    }
    QDomElement looks = old.cloneNode().toElement();
    looks.setAttribute(QStringLiteral("scheme"), to);
    for (QDomElement action = looks.firstChildElement(); !action.isNull(); action = action.nextSiblingElement()) {
        action.removeAttribute(QStringLiteral("shortcut"));
    }
    document.documentElement().appendChild(looks);
    KXMLGUIFactory::saveConfigFile(document, m_window->localXMLFile(), m_window->componentName());
}

void VbdShortcutsDialog::completeSet(KActionCollection *terminal)
{
    const QString set = currentSet();
    const KXMLGUIClient *client = terminal ? terminal->parentGUIClient() : nullptr;
    if (set == DefaultSet || !client || !client->factory()
        || !QStandardPaths::locate(QStandardPaths::GenericDataLocation, QLatin1String("%1/shortcuts/%2").arg(client->componentName(), set)).isEmpty()) {
        return;
    }
    const auto actions = terminal->actions();
    for (QAction *action : actions) {
        action->setShortcuts(action->property("_k_DefaultShortcut").value<Keys>()); // KXMLGUIFactory saves the usual keys there
    }
    if (writeSet(set, {terminal})) {
        client->factory()->refreshActionProperties();
    }
}

/** Writes one file for each component, in the format of KShortcutSchemesHelper. Returns false if that fails. */
bool VbdShortcutsDialog::writeSet(const QString &name, const QList<KActionCollection *> &collections)
{
    for (const KActionCollection *collection : collections) {
        const KXMLGUIClient *client = collection->parentGUIClient();
        if (!client) {
            continue;
        }
        QDomDocument document;
        QDomElement root = document.createElement(QStringLiteral("gui"));
        root.setAttribute(QStringLiteral("version"), QStringLiteral("1"));
        root.setAttribute(QStringLiteral("name"), client->componentName());
        document.appendChild(root);
        QDomElement properties = document.createElement(QStringLiteral("ActionProperties"));
        root.appendChild(properties);
        const auto actions = collection->actions();
        for (const QAction *action : actions) {
            const QString shortcut = QKeySequence::listToString(cleaned(action->shortcuts()));
            if (!shortcut.isEmpty()) {
                QDomElement element = document.createElement(QStringLiteral("Action"));
                element.setAttribute(QStringLiteral("name"), action->objectName());
                element.setAttribute(QStringLiteral("shortcut"), shortcut);
                properties.appendChild(element);
            }
        }
        const QString path = setFile(client->componentName(), name);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(document.toByteArray(2)) < 0 || !file.commit()) {
            return false;
        }
    }
    return true;
}

void VbdShortcutsDialog::addSet(const QString &name)
{
    const QString before = currentSet();
    if (!writeSet(name, collections())) {
        tell(i18nc("@info", "The set could not be saved."));
        return;
    }
    switchSet(name);
    remember(Step{{}, {}, before});
}

void VbdShortcutsDialog::removeSet(const QString &name)
{
    switchSet(DefaultSet);
    const auto all = collections();
    for (const KActionCollection *collection : all) {
        const KXMLGUIClient *client = collection->parentGUIClient();
        if (!client) {
            continue;
        }
        QFile::remove(setFile(client->componentName(), name));
        // Remove the changes of this set too, or they would come back with a new set of the same name
        QDomDocument document;
        document.setContent(KXMLGUIFactory::readConfigFile(client->xmlFile(), client->componentName()));
        QDomElement root = document.documentElement();
        bool found = false;
        for (QDomElement element = root.firstChildElement(QStringLiteral("ActionProperties")); !element.isNull();) {
            const QDomElement next = element.nextSiblingElement(QStringLiteral("ActionProperties"));
            if (element.attribute(QStringLiteral("scheme")) == name) {
                root.removeChild(element);
                found = true;
            }
            element = next;
        }
        if (found) {
            KXMLGUIFactory::saveConfigFile(document, client->localXMLFile(), client->componentName());
            const_cast<KXMLGUIClient *>(client)->setXMLGUIBuildDocument(QDomDocument());
        }
    }
    m_undo.clear();
    sync();
}

void VbdShortcutsDialog::fillMenu(QMenu *menu)
{
    stopRecording();
    const QString current = currentSet();
    menu->addSection(i18nc("@title:menu", "Set of shortcuts"));
    auto *group = new QActionGroup(menu);
    const auto names = sets();
    for (const QString &name : names) {
        QAction *entry = menu->addAction(setTitle(name), this, [this, name, current] {
            if (name != current) {
                closeNotice();
                switchSet(name);
                remember(Step{{}, {}, current});
            }
        });
        entry->setCheckable(true);
        entry->setChecked(name == current);
        group->addAction(entry);
    }
    menu->addAction(i18nc("@action:inmenu", "New set…"), this, &VbdShortcutsDialog::askForNewSet);
    if (current != DefaultSet) {
        menu->addAction(i18nc("@action:inmenu", "Make these the usual keys of “%1”", current), this, [this, current] {
            if (writeSet(current, collections())) {
                switchSet(current);
            } else {
                tell(i18nc("@info", "The set could not be saved."));
            }
        });
        QAction *remove = menu->addAction(i18nc("@action:inmenu", "Delete “%1”…", current), this, [this, current] {
            ask(
                i18nc("@info", "Delete the set “%1”? The default shortcuts come back, this cannot be undone.", current),
                i18nc("@action:button", "Delete"),
                [this, current] {
                    removeSet(current);
                },
                nullptr,
                true);
        });
        remove->setEnabled(QFileInfo::exists(setFile(m_window->componentName(), current))); // a set that came with the system cannot be deleted
    }
    menu->addSeparator();
    const QString kind = i18nc("@item:inlistbox", "Shortcuts") + QStringLiteral(" (*.shortcuts)");
    menu->addAction(i18nc("@action:inmenu", "Save to a file…"), this, [this, kind] {
        auto *files = new QFileDialog(this, i18nc("@title:window", "Save Shortcuts"), QDir::homePath(), kind);
        files->setAttribute(Qt::WA_DeleteOnClose);
        files->setAcceptMode(QFileDialog::AcceptSave);
        files->setDefaultSuffix(QStringLiteral("shortcuts"));
        connect(files, &QFileDialog::fileSelected, this, &VbdShortcutsDialog::exportTo);
        files->open();
    });
    menu->addAction(i18nc("@action:inmenu", "Take from a file…"), this, [this, kind] {
        auto *files = new QFileDialog(this, i18nc("@title:window", "Take Shortcuts from a File"), QDir::homePath(), kind);
        files->setAttribute(Qt::WA_DeleteOnClose);
        files->setFileMode(QFileDialog::ExistingFile);
        connect(files, &QFileDialog::fileSelected, this, &VbdShortcutsDialog::importFrom);
        files->open();
    });
    menu->addAction(i18nc("@action:inmenu", "Print…"), this, &VbdShortcutsDialog::print);
}

void VbdShortcutsDialog::askForNewSet()
{
    auto *field = new QLineEdit;
    VbdShortcutNotice *notice = ask(i18nc("@info", "A new set begins with the present shortcuts. The old one stays as it is."),
                                    i18nc("@action:button", "Create"),
                                    [this, field = QPointer(field)] {
                                        if (field) {
                                            addSet(field->text().trimmed());
                                        }
                                    });
    field->setPlaceholderText(i18nc("@info:placeholder", "Name of the set"));
    field->setAccessibleName(field->placeholderText());
    field->setFixedWidth(220);
    notice->line->insertWidget(0, field);
    notice->answer->setEnabled(false);
    connect(field, &QLineEdit::textChanged, notice, [notice, names = sets()](const QString &text) {
        const QString name = text.trimmed();
        const bool canBeFile = !name.isEmpty() && !name.startsWith(QLatin1Char('.')) && !name.contains(QLatin1Char('/'));
        notice->answer->setEnabled(canBeFile && !names.contains(name, Qt::CaseInsensitive));
    });
    connect(field, &QLineEdit::returnPressed, notice->answer, &QAbstractButton::click);
    field->setFocus();
}

void VbdShortcutsDialog::exportTo(const QString &path)
{
    QFile::remove(path); // the file dialog has already asked whether to replace it
    KConfig file(path, KConfig::SimpleConfig);
    const auto all = collections();
    for (const KActionCollection *collection : all) {
        // Dolphin and the terminal both have actions such as "edit_copy". KDE writes them into one group, and the shortcuts of
        // the terminal replace the others. Here the terminal has a group of its own
        const QString own = collection == m_terminal ? QStringLiteral(" of the terminal") : QString();
        KConfigGroup shortcuts(&file, QStringLiteral("Shortcuts") + own);
        collection->writeSettings(&shortcuts, true);
        KConfigGroup global(&file, QStringLiteral("Global Shortcuts") + own);
        collection->exportGlobalShortcuts(&global, true);
    }
    if (!QFileInfo::exists(path)) {
        tell(i18nc("@info", "The file could not be saved: %1", path));
    }
}

void VbdShortcutsDialog::importFrom(const QString &path)
{
    closeNotice();
    const KConfig file(path, KConfig::SimpleConfig);
    if (!file.hasGroup(QStringLiteral("Shortcuts")) && !file.hasGroup(QStringLiteral("Global Shortcuts"))) {
        tell(i18nc("@info", "There are no shortcuts in this file."));
        return;
    }
    Step step;
    const auto all = rows();
    for (const VbdShortcutRow *row : all) {
        const QString name = row->global ? QStringLiteral("Global Shortcuts") : QStringLiteral("Shortcuts");
        KConfigGroup group = file.group(name);
        if (row->collection == m_terminal) {
            if (const KConfigGroup own = file.group(name + QStringLiteral(" of the terminal")); own.exists()) {
                group = own;
            } else if (m_window->actionCollection()->action(row->name)) {
                continue; // the file is from KDE, and this entry is probably for the action of Dolphin
            }
        }
        if (!row->action || !group.hasKey(row->name)) {
            continue;
        }
        const QString entry = group.readEntry(row->name, QString());
        const Keys keys = entry == QLatin1String("none") ? Keys() : cleaned(QKeySequence::listFromString(entry));
        if (keys != row->keys) {
            step.changes << Change{row->collection, row->name, row->global, row->keys, keys};
        }
    }
    if (!step.changes.isEmpty()) {
        apply(step.changes, false);
        remember(step);
    }
}

QString VbdShortcutsDialog::document() const
{
    QString html =
        QStringLiteral("<h2>%1</h2>").arg(i18nc("@title of a printed page", "Shortcuts of %1", QGuiApplication::applicationDisplayName().toHtmlEscaped()));
    for (const Page &page : m_pages) {
        QString lines;
        for (const Section &section : m_sections) {
            for (const VbdShortcutRow *row : section.rows) {
                if (section.page == page.id && !row->keys.isEmpty()) {
                    lines += QStringLiteral("<tr><td width=\"60%\">%1</td><td>%2</td></tr>").arg(row->text().toHtmlEscaped(), text(row->keys).toHtmlEscaped());
                }
            }
        }
        if (!lines.isEmpty()) {
            html += QStringLiteral("<h3>%1</h3><table width=\"100%\" cellpadding=\"3\">%2</table>").arg(page.title.toHtmlEscaped(), lines);
        }
    }
    return html;
}

void VbdShortcutsDialog::print()
{
    auto printer = std::make_shared<QPrinter>();
    auto *dialog = new QPrintDialog(printer.get(), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, [this, printer] {
        QTextDocument page;
        page.setHtml(document());
        page.print(printer.get());
    });
    dialog->open();
}

// ---- The keyboard

void VbdShortcutsDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Find)) {
        m_search->setFocus(Qt::ShortcutFocusReason);
        m_search->selectAll();
        return;
    }
    if (event->matches(QKeySequence::Undo)) {
        undo();
        return;
    }
    if (event->key() == Qt::Key_Escape && m_notice) {
        closeNotice();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        return; // or QDialog would click some button
    }
    QDialog::keyPressEvent(event);
}

void VbdShortcutsDialog::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::ActivationChange && !isActiveWindow()) {
        stopRecording();
    }
    QDialog::changeEvent(event);
}

bool VbdShortcutsDialog::eventFilter(QObject *object, QEvent *event)
{
    if (object == windowHandle() && m_recorder->isRecording()) {
        if (event->type() == QEvent::KeyPress) {
            const auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape && key->modifiers() == Qt::NoModifier) {
                stopRecording();
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonPress) {
            stopRecording();
        }
    } else if (object == m_search && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape && !m_search->text().isEmpty()) {
            m_search->clear();
            return true;
        }
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Down) {
            const auto all = rows();
            for (VbdShortcutRow *row : all) {
                if (row->isVisible()) {
                    row->setFocus(Qt::TabFocusReason);
                    break;
                }
            }
            return true;
        }
    }
    return QDialog::eventFilter(object, event);
}

#include "moc_vbdshortcutsdialog.cpp"
