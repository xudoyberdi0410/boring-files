/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "vbdrenamedialog.h"

#include "settings/vbdsettingsrows.h"
#include "settings/vbdwindowsize.h"

#include <KIO/ListJob>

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
constexpr int LineHeight = 28; // of a row in the list
constexpr int LabelWidth = 96;
constexpr int ColumnWidth = 760;

enum Role {
    NewNameRole = Qt::UserRole,
    ChangedRole,
    NoteRole, // a few words at the end of the row
    WrongRole,
};

/** What KIO saves for each VbdRenameRule::Way. */
const QStringList WayNames = {QStringLiteral("Enumerate"), QStringLiteral("Replace"), QStringLiteral("AddText")};

/** The settings of the same window in KIO. */
KConfigGroup wayConfig()
{
    return KConfigGroup(KSharedConfig::openStateConfig(QStringLiteral("kiostaterc")), QStringLiteral("Rename dialog"));
}

QStringList namesIn(const QUrl &localFolder)
{
    return QDir(localFolder.toLocalFile()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
}

/** For the end of a row. */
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

/** For the text below the list and for the tooltips. */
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

/** The old and the new names from a VbdRenamePlan. */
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

    /** To be called after every change of the plan. */
    void refresh()
    {
        Q_EMIT dataChanged(index(0), index(rowCount() - 1));
    }

private:
    const VbdRenamePlan *m_plan;
};

namespace
{
/** Paints a row: the icon, the old name, an arrow, the new name and a note. An item that stays as it is has only the old name. */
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

        paintArrow(painter, flip(QRect(middle, row.top() + 9, 10, 10)), mirrored);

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
    void paintArrow(QPainter *painter, const QRectF &rect, bool mirrored) const
    {
        const qreal y = rect.center().y();
        const qreal tail = mirrored ? rect.right() : rect.left();
        const qreal tip = mirrored ? rect.left() : rect.right();
        const qreal back = mirrored ? tip + 3.5 : tip - 3.5;
        painter->setPen(QPen(VbdMenu::tint(m_list, 0.5), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->drawLine(QPointF(tail, y), QPointF(tip, y));
        painter->drawPolyline(QPolygonF{QPointF(back, y - 3.5), QPointF(tip, y), QPointF(back, y + 3.5)});
    }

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

    auto *layout = bareLayout<QVBoxLayout>(this);
    addHeader(layout, title);
    auto *column = new QWidget(this);
    column->setMaximumWidth(ColumnWidth);
    auto *columnLayout = new QVBoxLayout(column);
    columnLayout->setContentsMargins(12, 0, 12, 12);
    columnLayout->setSpacing(8);
    addCentered(layout, column);

    auto *ways = new Segments({i18nc("@option:radio a way to rename files", "New name"),
                               i18nc("@option:radio a way to rename files", "Replace text"),
                               i18nc("@option:radio a way to rename files", "Add text")},
                              column);
    ways->setAccessibleName(i18nc("@title:group", "How to rename"));
    m_way = ways->group();
    columnLayout->addWidget(ways);
    addFields(columnLayout);
    addOptions(columnLayout);
    addList(columnLayout);
    addSummary(columnLayout);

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
    restoreWindowSize(this, QStringLiteral("RenameWindow"));
}

VbdRenameDialog::~VbdRenameDialog()
{
    saveWindowSize(this, QStringLiteral("RenameWindow"));
}

void VbdRenameDialog::addHeader(QVBoxLayout *layout, const QString &title)
{
    auto *header = new Header(this);
    header->setFixedHeight(46);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(20, 0, hasOwnHeader() ? 6 : 20, 0);
    auto *name = new QLabel(title, header);
    name->setFont(pixelFont(this, 15, QFont::DemiBold));
    headerLayout->addWidget(name, 1);
    addCloseButton(headerLayout, this, &QDialog::reject);
    layout->addWidget(header);
}

/** The list of the old and new names. */
void VbdRenameDialog::addList(QVBoxLayout *layout)
{
    auto *card = new Card(layout->parentWidget());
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
    layout->addWidget(card, 1);
}

/** The text below the list, which tells what will happen or what is wrong. */
void VbdRenameDialog::addSummary(QVBoxLayout *layout)
{
    auto *line = new QHBoxLayout;
    line->setContentsMargins(8, 0, 0, 0);
    line->setSpacing(12);
    m_summary = new QLabel(layout->parentWidget());
    m_summary->setWordWrap(true);
    m_summary->setMinimumHeight(28);
    line->addWidget(m_summary, 1);
    m_show = createCompactButton(i18nc("@action:button scrolls to the first name that is wrong", "Show"), layout->parentWidget());
    connect(m_show, &QAbstractButton::clicked, this, [this] {
        const QModelIndex index = m_model->index(m_plan.firstProblem());
        m_list->scrollTo(index, QAbstractItemView::PositionAtCenter);
        m_list->setCurrentIndex(index);
    });
    line->addWidget(m_show);
    layout->addLayout(line);
}

/** The fields of all ways to rename. showWay() shows those that are needed. */
void VbdRenameDialog::addFields(QVBoxLayout *layout)
{
    QWidget *parent = layout->parentWidget();
    auto *grid = new QGridLayout;
    grid->setContentsMargins(8, 4, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    grid->setColumnMinimumWidth(0, LabelWidth);
    grid->setColumnStretch(1, 1);
    layout->addLayout(grid);

    m_fields.resize(WayNames.size());
    int line = 0;
    // The label belongs to \a input, which is \a field or a widget inside it
    const auto add = [&](VbdRenameRule::Way way, const QString &title, QWidget *field, QWidget *input) {
        auto *label = new QLabel(title, parent);
        label->setBuddy(input);
        input->setAccessibleName(title);
        grid->addWidget(label, line, 0);
        grid->addWidget(field, line, 1);
        m_fields[way] << label << field;
        ++line;
    };
    const auto addEdit = [&](VbdRenameRule::Way way, const QString &title, const QString &placeholder) {
        auto *edit = new QLineEdit(parent);
        edit->setClearButtonEnabled(true);
        edit->setPlaceholderText(placeholder);
        connect(edit, &QLineEdit::textChanged, this, &VbdRenameDialog::update);
        add(way, title, edit, edit);
        return edit;
    };

    m_name = addEdit(VbdRenameRule::NewName,
                     i18nc("@label:textbox", "New name"),
                     i18nc("@info:placeholder an example of a name for photos", "For example, Trip to the sea"));
    m_numberFields = createNumberFields(parent);
    add(VbdRenameRule::NewName, i18nc("@label:spinbox the first number in the names of files", "Count from"), m_numberFields, m_first);

    m_find = addEdit(VbdRenameRule::ReplaceText, i18nc("@label:textbox", "Find"), i18nc("@info:placeholder", "Text in the names"));
    m_with = addEdit(VbdRenameRule::ReplaceText, i18nc("@label:textbox", "Replace with"), i18nc("@info:placeholder", "Nothing, the text is taken away"));

    m_text = addEdit(VbdRenameRule::AddText, i18nc("@label:textbox", "Text"), i18nc("@info:placeholder", "Text to add to each name"));
    auto *place =
        new Segments({i18nc("@option:radio where to add text", "Before the name"), i18nc("@option:radio where to add text", "After the name")}, parent);
    m_place = place->group();
    m_place->button(0)->setChecked(true);
    connect(m_place, &QButtonGroup::idToggled, this, &VbdRenameDialog::update);
    add(VbdRenameRule::AddText, i18nc("@label where to add text", "Place"), place, place);
}

/** The first number and the look of the numbers, side by side. */
QWidget *VbdRenameDialog::createNumberFields(QWidget *parent)
{
    auto *fields = new QWidget(parent);
    auto *layout = new QHBoxLayout(fields);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    m_first = new QSpinBox(fields);
    m_first->setRange(0, 1'000'000'000);
    m_first->setValue(1);
    m_first->setMinimumWidth(96);
    connect(m_first, &QSpinBox::valueChanged, this, &VbdRenameDialog::update);
    m_digits = new QComboBox(fields);
    for (int digits = 1; digits <= 6; ++digits) {
        const auto number = [digits](int value) {
            return QString::number(value).rightJustified(digits, QLatin1Char('0'));
        };
        m_digits->addItem(i18nc("@item:inlistbox how numbers look, for example 01, 02, 03…", "%1, %2, %3…", number(1), number(2), number(3)));
    }
    m_digits->setAccessibleName(i18nc("@label:listbox", "How the numbers look"));
    connect(m_digits, &QComboBox::currentIndexChanged, this, &VbdRenameDialog::update);
    layout->addWidget(m_first);
    layout->addWidget(m_digits);
    layout->addStretch(1);
    return fields;
}

/** The options that are hidden behind the button "More options". */
void VbdRenameDialog::addOptions(QVBoxLayout *layout)
{
    QWidget *parent = layout->parentWidget();
    const auto addPage = [&] {
        auto *page = new QWidget(parent);
        layout->addWidget(page);
        m_options << page;
        return bareLayout<QVBoxLayout>(page);
    };
    QVBoxLayout *newName = addPage();
    auto *oldName = new Segments({i18nc("@option:radio the old name of a file is", "Removed"),
                                  i18nc("@option:radio the old name of a file is", "At the start"),
                                  i18nc("@option:radio the old name of a file is", "At the end")},
                                 parent);
    m_oldName = oldName->group();
    m_oldName->button(0)->setChecked(true);
    connect(m_oldName, &QButtonGroup::idToggled, this, &VbdRenameDialog::update);
    newName->addWidget(new Row(i18nc("@label", "Old name"), {}, oldName));
    m_number = new Toggle(parent);
    m_number->setChecked(true);
    connect(m_number, &QAbstractButton::toggled, this, &VbdRenameDialog::update);
    newName->addWidget(new Row(i18nc("@option:check", "Add a number"), i18nc("@info", "To put it inside the name, type # there: “Day # in Rome”."), m_number));

    QVBoxLayout *replaceText = addPage();
    m_exactCase = new Toggle(parent);
    m_exactCase->setChecked(true);
    connect(m_exactCase, &QAbstractButton::toggled, this, &VbdRenameDialog::update);
    replaceText->addWidget(new Row(i18nc("@option:check", "Tell capital letters from small ones"), {}, m_exactCase));

    m_more = createMoreButton(i18nc("@action:button", "More options"), i18nc("@action:button", "Fewer options"), parent);
    connect(m_more, &QAbstractButton::toggled, this, [this] {
        showWay(m_way->checkedId());
    });
    layout->addWidget(m_more);
}

void VbdRenameDialog::showWay(int way)
{
    for (int i = 0; i < m_fields.size(); ++i) {
        for (QWidget *widget : std::as_const(m_fields[i])) {
            widget->setVisible(i == way);
        }
    }
    for (int i = 0; i < m_options.size(); ++i) {
        m_options[i]->setVisible(i == way && m_more->isChecked());
    }
    m_more->setVisible(way < m_options.size());
    if (!m_more->hasFocus()) { // it has the focus when it was clicked
        (way == VbdRenameRule::NewName ? m_name : way == VbdRenameRule::ReplaceText ? m_find : m_text)->setFocus();
    }
    update();
}

void VbdRenameDialog::readFolders()
{
    const auto folders = m_plan.folders();
    for (const QUrl &folder : folders) {
        if (folder.isLocalFile()) {
            m_plan.setContents(folder, namesIn(folder));
            continue;
        }
        // Until the list is here, new names are not compared with the other items in the folder. The job does that again anyway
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

    showSummary(rule);
    m_show->setVisible(m_plan.problems() > 0);
    m_button->setEnabled(m_plan.changed() > 0 && m_plan.problems() == 0);
}

void VbdRenameDialog::showSummary(const VbdRenameRule &rule)
{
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
        const bool textIsMissing =
            rule.way == VbdRenameRule::ReplaceText && std::none_of(m_plan.items().cbegin(), m_plan.items().cend(), [&rule](const KFileItem &item) {
                return item.url().fileName().contains(rule.find, rule.exactCase ? Qt::CaseSensitive : Qt::CaseInsensitive);
            });
        text = textIsMissing ? i18nc("@info", "No name has this text.") : i18nc("@info", "Nothing changes in the names.");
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
}

const VbdRenamePlan &VbdRenameDialog::plan() const
{
    return m_plan;
}

void VbdRenameDialog::accept()
{
    for (const QUrl &folder : m_plan.folders()) { // new items may have appeared while the window was open
        if (folder.isLocalFile()) {
            m_plan.setContents(folder, namesIn(folder));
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
