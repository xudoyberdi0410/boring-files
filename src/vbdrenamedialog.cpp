/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdrenamedialog.h"

#include "settings/vbdsettingsrows.h"

#include <KIO/ListJob>
#include <KWindowConfig>

#include <QAbstractListModel>
#include <QDialogButtonBox>
#include <QDir>
#include <QGridLayout>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSpinBox>
#include <QStyledItemDelegate>

using namespace VbdSettings;

namespace
{
constexpr int LineHeight = 28, LabelWidth = 96, ColumnWidth = 760;

enum Role {
    NewNameRole = Qt::UserRole,
    ChangedRole,
    NoteRole, // a few words at the end of the line
    WrongRole,
};

const QStringList WayNames = {QStringLiteral("Enumerate"), QStringLiteral("Replace"), QStringLiteral("AddText")}; // as in KIO

KConfigGroup wayConfig()
{
    return KConfigGroup(KSharedConfig::openStateConfig(QStringLiteral("kiostaterc")), QStringLiteral("Rename dialog"));
}

QString shortProblem(VbdRenamePlan::Problem problem)
{
    switch (problem) {
    case VbdRenamePlan::Empty:
        return i18nc("@info what is wrong with a new name", "empty name");
    case VbdRenamePlan::Reserved:
    case VbdRenamePlan::Forbidden:
        return i18nc("@info what is wrong with a new name", "not allowed");
    case VbdRenamePlan::TooLong:
        return i18nc("@info what is wrong with a new name", "too long");
    case VbdRenamePlan::Repeated:
        return i18nc("@info what is wrong with a new name", "repeated");
    case VbdRenamePlan::Taken:
        return i18nc("@info what is wrong with a new name", "taken");
    case VbdRenamePlan::NoProblem:
        break;
    }
    return {};
}

QString longProblem(VbdRenamePlan::Problem problem)
{
    switch (problem) {
    case VbdRenamePlan::Empty:
        return i18nc("@info", "Nothing is left of the name.");
    case VbdRenamePlan::Reserved:
        return i18nc("@info", "The system needs this name for itself.");
    case VbdRenamePlan::Forbidden:
        return i18nc("@info", "This disk can’t store names with < > : \" \\ | ? *");
    case VbdRenamePlan::TooLong:
        return i18nc("@info", "The name is too long.");
    case VbdRenamePlan::Repeated:
        return i18nc("@info", "Two or more of these items would get the same name.");
    case VbdRenamePlan::Taken:
        return i18nc("@info", "The folder has another item with this name.");
    case VbdRenamePlan::NoProblem:
        break;
    }
    return {};
}
}

class VbdRenameModel : public QAbstractListModel
{
public:
    VbdRenameModel(const VbdRenamePlan *plan, QObject *parent)
        : QAbstractListModel(parent)
        , m_plan(plan)
    {
    }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : int(m_plan->items().size());
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        const int row = index.row();
        const VbdRenamePlan::Problem problem = m_plan->problem(row);
        const bool hidden = m_plan->isChanged(row) && m_plan->becomesHidden(row);
        switch (role) {
        case Qt::DisplayRole:
            return m_plan->oldName(row);
        case Qt::DecorationRole:
            return QIcon::fromTheme(m_plan->items().at(row).iconName());
        case NewNameRole:
            return m_plan->newName(row);
        case ChangedRole:
            return m_plan->isChanged(row);
        case WrongRole:
            return problem != VbdRenamePlan::NoProblem;
        case NoteRole:
            return problem != VbdRenamePlan::NoProblem ? shortProblem(problem)
                : hidden                               ? i18nc("@info of a file, after renaming", "will be hidden")
                                                       : QString();
        case Qt::ToolTipRole:
        case Qt::AccessibleTextRole: {
            if (!m_plan->isChanged(row)) {
                return i18nc("@info %1 is a file name", "%1 stays as it is", m_plan->oldName(row));
            }
            const QString names = i18nc("@info %1 and %2 are file names", "%1 → %2", m_plan->oldName(row), m_plan->newName(row));
            const QString more = problem != VbdRenamePlan::NoProblem ? longProblem(problem)
                : hidden                                             ? i18nc("@info", "The name starts with a dot, so the item will be hidden.")
                                                                     : QString();
            return more.isEmpty() ? names : names + QLatin1Char('\n') + more;
        }
        default:
            return {};
        }
    }

    void refresh()
    {
        Q_EMIT dataChanged(index(0), index(rowCount() - 1));
    }

private:
    const VbdRenamePlan *m_plan;
};

namespace
{
class NameDelegate : public QStyledItemDelegate
{
public:
    explicit NameDelegate(QListView *list)
        : QStyledItemDelegate(list)
        , m_list(list)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(120, LineHeight);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect row = option.rect;
        const bool mirrored = option.direction == Qt::RightToLeft;
        const auto flip = [&](const QRect &rect) {
            return QStyle::visualRect(option.direction, row, rect);
        };
        const Qt::Alignment leading = Qt::AlignVCenter | Qt::AlignAbsolute | (mirrored ? Qt::AlignRight : Qt::AlignLeft);
        const Qt::Alignment trailing = Qt::AlignVCenter | Qt::AlignAbsolute | (mirrored ? Qt::AlignLeft : Qt::AlignRight);
        const KColorScheme scheme(QPalette::Active, KColorScheme::View);
        const bool wrong = index.data(WrongRole).toBool();
        const bool changed = index.data(ChangedRole).toBool();

        if (wrong) {
            QColor red = scheme.foreground(KColorScheme::NegativeText).color();
            red.setAlphaF(0.12);
            VbdMenu::plate(painter, row, 6, red);
        } else if (option.state & QStyle::State_MouseOver) {
            VbdMenu::plate(painter, row, 6, VbdMenu::tint(m_list, 0.05));
        }
        if (option.state & QStyle::State_HasFocus && option.state & QStyle::State_KeyboardFocusChange) {
            VbdMenu::plate(painter, row, 6, Qt::transparent, VbdMenu::styleColor("BorderFocus", m_list->palette().color(QPalette::Highlight)), 2);
        }

        index.data(Qt::DecorationRole).value<QIcon>().paint(painter, flip(QRect(row.left() + 8, row.top() + 6, 16, 16)));
        const int middle = row.left() + 32 + (row.width() - 32) * 45 / 100;
        const QRect oldRect(row.left() + 32, row.top(), middle - row.left() - 32 - 12, row.height());
        const auto draw = [&](const QRect &rect, Qt::Alignment alignment, const QString &text, const QColor &color) {
            painter->setPen(color);
            painter->drawText(flip(rect), alignment, painter->fontMetrics().elidedText(text, Qt::ElideMiddle, rect.width()));
        };
        draw(oldRect, leading, index.data().toString(), VbdMenu::tint(m_list, changed ? 0.7 : 0.6));
        if (!changed) {
            painter->restore();
            return;
        }

        painter->setPen(QPen(VbdMenu::tint(m_list, 0.5), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QRectF arrow = flip(QRect(middle, row.top() + 9, 10, 10));
        const qreal tip = mirrored ? arrow.left() : arrow.right(), tail = mirrored ? arrow.right() : arrow.left(), back = mirrored ? 3.5 : -3.5;
        painter->drawLine(QPointF(tail, arrow.center().y()), QPointF(tip, arrow.center().y()));
        painter->drawPolyline(
            QPolygonF{QPointF(tip + back, arrow.center().y() - 3.5), QPointF(tip, arrow.center().y()), QPointF(tip + back, arrow.center().y() + 3.5)});

        QRect newRect(middle + 22, row.top(), row.right() - middle - 22 - 8, row.height());
        if (const QString note = index.data(NoteRole).toString(); !note.isEmpty()) {
            painter->setFont(pixelFont(m_list, 12));
            const int width = painter->fontMetrics().horizontalAdvance(note);
            draw(QRect(newRect.right() - width, row.top(), width + 1, row.height()),
                 trailing,
                 note,
                 scheme.foreground(wrong ? KColorScheme::NegativeText : KColorScheme::NeutralText).color());
            painter->setFont(option.font);
            newRect.adjust(0, 0, -width - 12, 0);
        }
        draw(newRect, leading, index.data(NewNameRole).toString(), wrong ? scheme.foreground(KColorScheme::NegativeText).color() : VbdMenu::tint(m_list, 1));
        painter->restore();
    }

private:
    QListView *m_list;
};
}

VbdRenameDialog::VbdRenameDialog(const KFileItemList &items, QWidget *parent)
    : QDialog(parent)
    , m_plan(items)
{
    setObjectName(QStringLiteral("renamedialog"));
    const QString title = i18ncp("@title:window", "Rename %1 item", "Rename %1 items", items.size());
    setWindowTitle(markedTitle(title));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *header = new Header(this);
    header->setFixedHeight(46);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(20, 0, hasOwnHeader() ? 6 : 20, 0);
    auto *name = new QLabel(title, header);
    name->setFont(pixelFont(this, 15, QFont::DemiBold));
    headerLayout->addWidget(name, 1);
    if (hasOwnHeader()) {
        auto *close = new CloseButton(header);
        close->setAccessibleName(i18nc("@action:button", "Close"));
        connect(close, &QAbstractButton::clicked, this, &QDialog::reject);
        headerLayout->addWidget(close);
    }
    layout->addWidget(header);

    // in a wide window the contents stay in a column
    auto *column = new QWidget(this);
    column->setMaximumWidth(ColumnWidth);
    auto *columnLayout = new QVBoxLayout(column);
    columnLayout->setContentsMargins(12, 0, 12, 12);
    columnLayout->setSpacing(8);
    auto *center = new QHBoxLayout;
    center->addStretch(1);
    center->addWidget(column, 1000);
    center->addStretch(1);
    layout->addLayout(center, 1);

    auto *ways = new Segments({i18nc("@option:radio a way to rename files", "New name"),
                               i18nc("@option:radio a way to rename files", "Replace text"),
                               i18nc("@option:radio a way to rename files", "Add text")},
                              column);
    ways->setAccessibleName(i18nc("@title:group", "How to rename"));
    m_way = ways->group();
    columnLayout->addWidget(ways);

    createFields(column);

    auto *card = new Card(column);
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(4, 4, 4, 4);
    m_model = new VbdRenameModel(&m_plan, this);
    m_list = new QListView(card);
    m_list->setAccessibleName(i18nc("@title", "Old and new names"));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setModel(m_model);
    m_list->setItemDelegate(new NameDelegate(m_list));
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    m_list->setUniformItemSizes(true);
    m_list->setMouseTracking(true);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->viewport()->setAutoFillBackground(false);
    m_list->setMinimumHeight(4 * LineHeight);
    cardLayout->addWidget(m_list);
    columnLayout->addWidget(card, 1);

    auto *foot = new QHBoxLayout;
    foot->setContentsMargins(8, 0, 0, 0);
    foot->setSpacing(12);
    m_summary = new QLabel(column);
    m_summary->setWordWrap(true);
    m_summary->setMinimumHeight(28);
    foot->addWidget(m_summary, 1);
    m_show = new FootButton(i18nc("@action:button scrolls to the first name that is wrong", "Show"), column);
    m_show->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(m_show, &QAbstractButton::clicked, this, [this] {
        const QModelIndex index = m_model->index(m_plan.firstProblem());
        m_list->scrollTo(index, QAbstractItemView::PositionAtCenter);
        m_list->setCurrentIndex(index);
    });
    foot->addWidget(m_show);
    columnLayout->addLayout(foot);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, column);
    m_button = buttons->button(QDialogButtonBox::Ok);
    m_button->setText(i18nc("@action:button", "Rename"));
    m_button->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &VbdRenameDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    columnLayout->addWidget(buttons);
    connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), this), &QShortcut::activated, this, &VbdRenameDialog::accept);

    readFolders();
    connect(m_way, &QButtonGroup::idClicked, this, &VbdRenameDialog::showWay);
    const int way = qMax(0, int(WayNames.indexOf(wayConfig().readEntry("RenameOperation", QString()))));
    m_way->button(way)->setChecked(true);
    showWay(way);

    setMinimumSize(420, 460);
    resize(620, 600);
    create();
    KWindowConfig::restoreWindowSize(windowHandle(), KConfigGroup(KSharedConfig::openStateConfig(), QStringLiteral("RenameWindow")));
    resize(windowHandle()->size());
}

VbdRenameDialog::~VbdRenameDialog()
{
    KConfigGroup size(KSharedConfig::openStateConfig(), QStringLiteral("RenameWindow"));
    KWindowConfig::saveWindowSize(windowHandle(), size);
}

void VbdRenameDialog::createFields(QWidget *parent)
{
    auto *layout = static_cast<QVBoxLayout *>(parent->layout());
    auto *grid = new QGridLayout;
    grid->setContentsMargins(8, 4, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    grid->setColumnMinimumWidth(0, LabelWidth);
    grid->setColumnStretch(1, 1);
    layout->addLayout(grid);

    m_pages.resize(3);
    int line = 0;
    const auto add = [&](int way, const QString &title, QWidget *field, QWidget *buddy) {
        auto *label = new QLabel(title, parent);
        label->setBuddy(buddy);
        buddy->setAccessibleName(title);
        grid->addWidget(label, line, 0);
        grid->addWidget(field, line, 1);
        m_pages[way] << label << field;
        ++line;
    };
    const auto changed = [this] {
        update();
    };
    const auto edit = [&](int way, const QString &title, const QString &placeholder) {
        auto *field = new QLineEdit(parent);
        field->setClearButtonEnabled(true);
        field->setPlaceholderText(placeholder);
        connect(field, &QLineEdit::textChanged, this, changed);
        add(way, title, field, field);
        return field;
    };

    m_name = edit(VbdRenameRule::NewName,
                  i18nc("@label:textbox", "New name"),
                  i18nc("@info:placeholder an example of a name for photos", "For example, Trip to the sea"));

    m_numberFields = new QWidget(parent);
    auto *numbers = new QHBoxLayout(m_numberFields);
    numbers->setContentsMargins(0, 0, 0, 0);
    numbers->setSpacing(8);
    m_first = new QSpinBox(m_numberFields);
    m_first->setRange(0, 1'000'000'000);
    m_first->setValue(1);
    m_first->setMinimumWidth(96);
    connect(m_first, &QSpinBox::valueChanged, this, changed);
    m_digits = new QComboBox(m_numberFields);
    for (int digits = 1; digits <= 6; ++digits) {
        const auto number = [digits](int value) {
            return QString::number(value).rightJustified(digits, QLatin1Char('0'));
        };
        m_digits->addItem(i18nc("@item:inlistbox how numbers look, for example 01, 02, 03…", "%1, %2, %3…", number(1), number(2), number(3)));
    }
    m_digits->setAccessibleName(i18nc("@label:listbox", "How the numbers look"));
    connect(m_digits, &QComboBox::currentIndexChanged, this, changed);
    numbers->addWidget(m_first);
    numbers->addWidget(m_digits);
    numbers->addStretch(1);
    add(VbdRenameRule::NewName, i18nc("@label:spinbox the first number in the names of files", "Count from"), m_numberFields, m_first);

    m_find = edit(VbdRenameRule::ReplaceText, i18nc("@label:textbox", "Find"), i18nc("@info:placeholder", "Text in the names"));
    m_with = edit(VbdRenameRule::ReplaceText, i18nc("@label:textbox", "Replace with"), i18nc("@info:placeholder", "Nothing, the text is taken away"));

    m_text = edit(VbdRenameRule::AddText, i18nc("@label:textbox", "Text"), i18nc("@info:placeholder", "Text to add to each name"));
    auto *place =
        new Segments({i18nc("@option:radio where to add text", "Before the name"), i18nc("@option:radio where to add text", "After the name")}, parent);
    m_place = place->group();
    m_place->button(0)->setChecked(true);
    connect(m_place, &QButtonGroup::idToggled, this, changed);
    add(VbdRenameRule::AddText, i18nc("@label where to add text", "Place"), place, place);

    const auto options = [&] {
        auto *widget = new QWidget(parent);
        auto *rows = new QVBoxLayout(widget);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(0);
        layout->addWidget(widget);
        m_extras << widget;
        return rows;
    };
    QVBoxLayout *rows = options();
    auto *oldName = new Segments({i18nc("@option:radio the old name of a file is", "Removed"),
                                  i18nc("@option:radio the old name of a file is", "At the start"),
                                  i18nc("@option:radio the old name of a file is", "At the end")},
                                 parent);
    m_oldName = oldName->group();
    m_oldName->button(0)->setChecked(true);
    connect(m_oldName, &QButtonGroup::idToggled, this, changed);
    rows->addWidget(new Row(i18nc("@label", "Old name"), {}, oldName));
    m_number = new Toggle(parent);
    m_number->setChecked(true);
    connect(m_number, &QAbstractButton::toggled, this, changed);
    rows->addWidget(new Row(i18nc("@option:check", "Add a number"), i18nc("@info", "To put it inside the name, type # there: “Day # in Rome”."), m_number));

    rows = options();
    m_exactCase = new Toggle(parent);
    m_exactCase->setChecked(true);
    connect(m_exactCase, &QAbstractButton::toggled, this, changed);
    rows->addWidget(new Row(i18nc("@option:check", "Tell capital letters from small ones"), {}, m_exactCase));

    auto *more = new LineButton(i18nc("@action:button", "More options"), {}, parent);
    more->centered = true;
    more->setCheckable(true);
    connect(more, &QAbstractButton::toggled, this, [this](bool on) {
        m_more->setText(on ? i18nc("@action:button", "Fewer options") : i18nc("@action:button", "More options"));
        showWay(m_way->checkedId());
    });
    m_more = more;
    layout->addWidget(more);
}

void VbdRenameDialog::showWay(int way)
{
    for (int i = 0; i < m_pages.size(); ++i) {
        for (QWidget *widget : std::as_const(m_pages[i])) {
            widget->setVisible(i == way);
        }
    }
    for (int i = 0; i < m_extras.size(); ++i) {
        m_extras[i]->setVisible(i == way && m_more->isChecked());
    }
    m_more->setVisible(way < m_extras.size());
    if (!m_more->hasFocus()) {
        (way == VbdRenameRule::NewName ? m_name : way == VbdRenameRule::ReplaceText ? m_find : m_text)->setFocus();
    }
    update();
}

void VbdRenameDialog::readFolders()
{
    const auto folders = m_plan.folders();
    for (const QUrl &folder : folders) {
        if (folder.isLocalFile()) {
            m_plan.setContents(folder, QDir(folder.toLocalFile()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot));
            continue;
        }
        // until the list has come the names of the others are not checked, the job does that too
        auto *job = KIO::listDir(folder, KIO::HideProgressInfo, KIO::ListJob::ListFlag::IncludeHidden);
        job->setUiDelegate(nullptr);
        auto names = std::make_shared<QStringList>();
        connect(job, &KIO::ListJob::entries, this, [names](KIO::Job *, const KIO::UDSEntryList &entries) {
            for (const KIO::UDSEntry &entry : entries) {
                *names << entry.stringValue(KIO::UDSEntry::UDS_NAME);
            }
        });
        connect(job, &KJob::result, this, [this, folder, names] {
            m_plan.setContents(folder, *names);
            update();
        });
    }
}

VbdRenameRule VbdRenameDialog::rule() const
{
    VbdRenameRule rule;
    rule.way = VbdRenameRule::Way(m_way->checkedId());
    rule.name = m_name->text();
    rule.number = m_number->isChecked();
    rule.first = m_first->value();
    rule.digits = m_digits->currentIndex() + 1;
    rule.oldName = VbdRenameRule::OldName(m_oldName->checkedId());
    rule.find = m_find->text();
    rule.with = m_with->text();
    rule.exactCase = m_exactCase->isChecked();
    rule.text = m_text->text();
    rule.textAtEnd = m_place->checkedId() == 1;
    return rule;
}

void VbdRenameDialog::update()
{
    const VbdRenameRule rule = this->rule();
    m_plan.setRule(rule);
    m_model->refresh();
    m_numberFields->setEnabled(rule.number);

    int hidden = 0;
    for (int i = 0; i < m_plan.items().size(); ++i) {
        hidden += m_plan.isChanged(i) && m_plan.becomesHidden(i);
    }
    QString text;
    auto role = KColorScheme::InactiveText;
    if (!rule.isReady()) {
        text = i18nc("@info", "The endings after the dot, such as .jpg, stay as they are.");
    } else if (m_plan.problems() > 0) {
        role = KColorScheme::NegativeText;
        text = i18ncp("@info", "%1 new name can’t be used.", "%1 new names can’t be used.", m_plan.problems()) + QLatin1Char(' ')
            + longProblem(m_plan.problem(m_plan.firstProblem()));
    } else if (m_plan.changed() == 0) {
        text = rule.way == VbdRenameRule::ReplaceText
                && !std::any_of(m_plan.items().cbegin(),
                                m_plan.items().cend(),
                                [&rule](const KFileItem &item) {
                                    return item.url().fileName().contains(rule.find, rule.exactCase ? Qt::CaseSensitive : Qt::CaseInsensitive);
                                })
            ? i18nc("@info", "No name has this text.")
            : i18nc("@info", "Nothing changes in the names.");
        role = KColorScheme::NeutralText;
    } else if (hidden > 0) {
        role = KColorScheme::NeutralText;
        text = i18ncp("@info", "%1 name will start with a dot, the item will be hidden.", "%1 names will start with a dot, the items will be hidden.", hidden);
    } else {
        text = i18nc("@info", "%1 of %2 will be renamed.", m_plan.changed(), m_plan.items().size());
    }
    QPalette colors = palette();
    colors.setBrush(QPalette::WindowText, KColorScheme(QPalette::Active, KColorScheme::Window).foreground(role));
    m_summary->setPalette(colors);
    m_summary->setText(text);
    m_show->setVisible(m_plan.problems() > 0);
    m_button->setEnabled(m_plan.changed() > 0 && m_plan.problems() == 0);
}

const VbdRenamePlan &VbdRenameDialog::plan() const
{
    return m_plan;
}

void VbdRenameDialog::accept()
{
    for (const QUrl &folder : m_plan.folders()) { // something may have come while the window was open
        if (folder.isLocalFile()) {
            m_plan.setContents(folder, QDir(folder.toLocalFile()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot));
        }
    }
    update();
    if (!m_button->isEnabled()) {
        return;
    }
    KConfigGroup config = wayConfig();
    config.writeEntry("RenameOperation", WayNames.at(m_way->checkedId()));
    config.sync();
    QDialog::accept();
}

#include "moc_vbdrenamedialog.cpp"
