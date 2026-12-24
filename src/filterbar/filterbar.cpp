/*
 * SPDX-FileCopyrightText: 2006-2010 Peter Penz <peter.penz19@gmail.com>
 * SPDX-FileCopyrightText: 2006 Gregor Kališnik <gregor@podnapisi.net>
 * SPDX-FileCopyrightText: 2012 Stuart Citrin <ctrn3e8@gmail.com>
 * SPDX-FileCopyrightText: 2026 Alessio Bonfiglio <alessio.bonfiglio@mail.polimi.it>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "filterbar.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <KColorScheme>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPalette>
#include <QRegularExpression>
#include <QToolButton>

FilterBar::FilterBar(QWidget *parent)
    : AnimatedHeightWidget{parent}
{
    QWidget *contentsContainer = prepareContentsContainer();

    // Create filter editor
    m_filterInput = new QLineEdit(contentsContainer);
    m_filterInput->setObjectName(QStringLiteral("filterInput"));
    m_filterInput->setLayoutDirection(Qt::LeftToRight);
    m_filterInput->setClearButtonEnabled(true);
    m_filterInput->setAccessibleName(i18nc("@label:textbox", "Filter"));
    connect(m_filterInput, &QLineEdit::textChanged, this, &FilterBar::filterChanged);
    connect(m_filterInput, &QLineEdit::textChanged, this, &FilterBar::updateInvalidPatternView);
    setFocusProxy(m_filterInput);

    m_invalidPatternAction = new QAction(m_filterInput);
    m_invalidPatternAction->setCheckable(false);
    m_invalidPatternAction->setIcon(QIcon::fromTheme(QStringLiteral("error-symbolic")));
    m_invalidPatternAction->setToolTip(i18nc("@info:tooltip", "This expression is not finished or has a mistake"));
    m_filterInput->addAction(m_invalidPatternAction, QLineEdit::TrailingPosition);
    m_invalidPatternAction->setVisible(false);

    // VBD: create one button with a menu for all options
    m_optionsButton = new QToolButton(contentsContainer);
    m_optionsButton->setAutoRaise(true);
    m_optionsButton->setPopupMode(QToolButton::InstantPopup);
    m_optionsButton->setIcon(QIcon::fromTheme(QStringLiteral("view-choose")));
    m_optionsButton->setToolTip(i18nc("@info:tooltip", "How to filter"));
    m_optionsButton->setAccessibleName(m_optionsButton->toolTip());
    auto *menu = new QMenu(m_optionsButton);
    m_optionsButton->setMenu(menu);

    m_modes = new QActionGroup(this);
    const auto addMode = [this](const QString &text, KFileItemModelFilter::FilterMode mode) {
        auto *action = new QAction(text, m_modes);
        action->setCheckable(true);
        action->setData(static_cast<int>(mode));
    };
    // They have to be in the order of FilterMode, because the number is saved in the state file
    addMode(i18nc("@item:inmenu how to filter by name", "Plain text"), KFileItemModelFilter::FilterMode::PlainText);
    addMode(i18nc("@item:inmenu how to filter by name", "Text with * and ?"), KFileItemModelFilter::FilterMode::Glob);
    addMode(i18nc("@item:inmenu how to filter by name", "Regular expression"), KFileItemModelFilter::FilterMode::Regex);
    menu->addActions({m_modes->actions().at(1), m_modes->actions().at(0), m_modes->actions().at(2)});
    connect(m_modes, &QActionGroup::triggered, this, [this] {
        Q_EMIT filterModeChanged(filterMode());
        updateOptions();
    });
    menu->addSeparator();

    m_caseSensitiveAction = menu->addAction(i18nc("@option:check in a menu", "Match upper and lower case"));
    m_caseSensitiveAction->setCheckable(true);
    connect(m_caseSensitiveAction, &QAction::toggled, this, [this](bool on) {
        Q_EMIT caseSensitiveChanged(on);
        updateOptions();
    });
    m_lockAction = menu->addAction(i18nc("@option:check in a menu", "Keep when changing folders"));
    m_lockAction->setCheckable(true);
    connect(m_lockAction, &QAction::toggled, this, &FilterBar::slotToggleLock);

    // Create close button
    QToolButton *closeButton = new QToolButton(contentsContainer);
    closeButton->setObjectName(QStringLiteral("filterCloseButton"));
    closeButton->setAutoRaise(true);
    closeButton->setIcon(QIcon::fromTheme(QStringLiteral("dialog-close")));
    closeButton->setToolTip(i18nc("@info:tooltip", "Hide Filter Bar"));
    connect(closeButton, &QToolButton::clicked, this, &FilterBar::closeRequest);

    // Apply layout
    QHBoxLayout *hLayout = new QHBoxLayout(contentsContainer);
    hLayout->setContentsMargins(0, 4, 5, 0); // VBD: the area with the files is 5 px narrower than the view
    hLayout->setSpacing(4);
    hLayout->addWidget(m_filterInput, 1);
    hLayout->addWidget(m_optionsButton);
    hLayout->addWidget(closeButton);

    setTabOrder({m_filterInput, m_optionsButton, closeButton});

    KConfigGroup filterBarConfig(KSharedConfig::openStateConfig(), QStringLiteral("FilterBar"));
    const int mode = filterBarConfig.readEntry("filterMode", 1);
    m_modes->actions().at(qBound(0, mode, 2))->setChecked(true); // before the other options, because they use filterMode()
    m_caseSensitiveAction->setChecked(filterBarConfig.readEntry("caseSensitive", false));
    updateOptions();
}

FilterBar::~FilterBar()
{
    KConfigGroup filterBarConfig(KSharedConfig::openStateConfig(), QStringLiteral("FilterBar"));
    filterBarConfig.writeEntry("caseSensitive", isCaseSensitive());
    filterBarConfig.writeEntry("filterMode", m_modes->actions().indexOf(m_modes->checkedAction()));
}

void FilterBar::closeFilterBar()
{
    setVisible(false, WithAnimation);
    clear();
    m_lockAction->setChecked(false);
}

void FilterBar::selectAll()
{
    m_filterInput->selectAll();
}

KFileItemModelFilter::FilterMode FilterBar::filterMode() const
{
    return static_cast<KFileItemModelFilter::FilterMode>(m_modes->checkedAction()->data().toInt());
}

bool FilterBar::isCaseSensitive() const
{
    return m_caseSensitiveAction->isChecked();
}

void FilterBar::clear()
{
    m_filterInput->clear();
}

void FilterBar::clearIfUnlocked()
{
    if (!m_lockAction->isChecked()) {
        clear();
    }
}

void FilterBar::slotToggleLock(bool checked)
{
    if (!checked) {
        clear();
    }
    updateOptions();
}

void FilterBar::updateOptions()
{
    QStringList names;
    if (filterMode() != KFileItemModelFilter::FilterMode::Glob) {
        names << m_modes->checkedAction()->text();
    }
    if (isCaseSensitive()) {
        names << i18nc("@label an option of the filter that is on", "Match case");
    }
    if (m_lockAction->isChecked()) {
        names << i18nc("@label an option of the filter that is on", "Kept");
    }
    m_optionsButton->setText(names.join(QStringLiteral(" · ")));
    m_optionsButton->setToolButtonStyle(names.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    switch (filterMode()) {
    case KFileItemModelFilter::FilterMode::PlainText:
        m_filterInput->setPlaceholderText(i18nc("@info:placeholder", "Part of a name"));
        break;
    case KFileItemModelFilter::FilterMode::Glob:
        m_filterInput->setPlaceholderText(i18nc("@info:placeholder", "Part of a name or *.jpg"));
        break;
    case KFileItemModelFilter::FilterMode::Regex:
        m_filterInput->setPlaceholderText(i18nc("@info:placeholder", "Regular expression"));
        break;
    }
    updateInvalidPatternView();
}

void FilterBar::updateInvalidPatternView()
{
    bool valid = true;

    KFileItemModelFilter::FilterMode current_filter_mode = filterMode();
    if (current_filter_mode != KFileItemModelFilter::FilterMode::PlainText) {
        QRegularExpression regExp = QRegularExpression();
        QString pattern = m_filterInput->text();

        QRegularExpression::PatternOptions options = isCaseSensitive() ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption;
        if (current_filter_mode == KFileItemModelFilter::FilterMode::Regex) {
            regExp.setPattern(pattern);
            regExp.setPatternOptions(options);
        } else if (current_filter_mode == KFileItemModelFilter::FilterMode::Glob) {
            regExp.setPattern(QRegularExpression::wildcardToRegularExpression(pattern, QRegularExpression::UnanchoredWildcardConversion));
            regExp.setPatternOptions(options);
        }

        valid = regExp.isValid();
    }

    if (valid) {
        m_filterInput->setPalette(QPalette());
        m_invalidPatternAction->setVisible(false);
    } else {
        auto pal = m_filterInput->palette();
        KColorScheme::adjustBackground(pal, KColorScheme::NegativeBackground);
        m_filterInput->setPalette(pal);
        m_invalidPatternAction->setVisible(true);
    }
}

void FilterBar::showEvent(QShowEvent *event)
{
    if (!event->spontaneous()) {
        m_filterInput->setFocus();
    }
}

void FilterBar::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Escape:
        if (m_filterInput->text().isEmpty()) {
            Q_EMIT closeRequest();
        } else {
            m_filterInput->clear();
        }
        return;

    case Qt::Key_Enter:
    case Qt::Key_Return:
        Q_EMIT focusViewRequest();
        return;

    case Qt::Key_Down:
    case Qt::Key_PageDown:
    case Qt::Key_Up:
    case Qt::Key_PageUp: {
        Q_EMIT focusViewRequest();
        QWidget *focusWidget = QApplication::focusWidget();
        if (focusWidget && focusWidget != this) {
            QApplication::sendEvent(focusWidget, event);
        }
        return;
    }

    default:
        break;
    }

    QWidget::keyPressEvent(event);
}

int FilterBar::preferredHeight() const
{
    return std::max(m_filterInput->sizeHint().height(), m_optionsButton->sizeHint().height()) + 4;
}

#include "moc_filterbar.cpp"
