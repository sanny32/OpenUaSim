// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file itemdelegate.cpp
/// \brief Implements the item delegate turning the custom item roles into decorations.
///

#include <QAbstractItemView>
#include <QApplication>
#include <QFontMetricsF>
#include <QHelpEvent>
#include <QPainter>

#include "appcolors.h"
#include "appicons.h"
#include "itemdelegate.h"
#include "itemroles.h"
#include "texttooltip.h"

namespace {

constexpr int kMinimumRowHeight = 27;
constexpr int kSeparatorSpace = 17;
constexpr double kStatusDotScale = 0.75;

///
/// \brief Tells whether a row is set apart from the rows above it by a line.
/// \param index Cell of the row.
/// \return Value of the SeparatorAbove role.
///
bool hasSeparatorAbove(const QModelIndex &index)
{
    return index.data(ItemRoles::SeparatorAbove).toBool();
}

///
/// \brief Reserves space for the bold prefix before eliding the remaining plain text.
///
void paintPrefixedText(QPainter *painter, QStyleOptionViewItem item, int length)
{
    const auto *style = item.widget ? item.widget->style() : QApplication::style();
    QRect rect = style->subElementRect(QStyle::SE_ItemViewItemText, &item, item.widget);
    const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &item, item.widget) + 1;
    rect.adjust(margin, 0, -margin, 0);
    const auto text = item.text;
    item.text.clear();
    style->drawControl(QStyle::CE_ItemViewItem, &item, painter, item.widget);

    QFont bold = item.font;
    bold.setBold(true);
    const QFontMetrics metrics(bold, painter->device());
    const auto prefix = text.left(length);
    painter->save();
    painter->setClipRect(rect, Qt::IntersectClip);
    painter->setPen(item.palette.color(item.state & QStyle::State_Selected ? QPalette::HighlightedText : QPalette::Text));
    painter->setFont(bold);
    const int flags = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine;
    painter->drawText(rect, flags, metrics.elidedText(prefix, Qt::ElideRight, rect.width()));
    rect.setLeft(rect.left() + metrics.horizontalAdvance(prefix));
    if (rect.width() > 0) {
        painter->setFont(item.font);
        painter->drawText(rect, flags, item.fontMetrics.elidedText(text.mid(length), Qt::ElideRight, rect.width()));
    }
    painter->restore();
}

}

///
/// \brief Constructs the delegate.
/// \param parent Owning QObject, usually the view.
///
ItemDelegate::ItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

///
/// \brief Returns the cell size with the row height raised to the minimum, plus room for a separator line.
/// \param option Style option of the cell.
/// \param index Cell index.
/// \return Cell size.
///
QSize ItemDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    size.setHeight(qMax(size.height(), kMinimumRowHeight));
    if (hasSeparatorAbove(index))
        size.rheight() += kSeparatorSpace;
    return size;
}

///
/// \brief Draws the cell, below a separator line when its row asks for one.
/// \param painter Painter to draw with.
/// \param option Style option of the cell.
/// \param index Cell index.
///
void ItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const int prefix = index.data(ItemRoles::BoldPrefixLength).toInt();
    if (prefix > 0) {
        QStyleOptionViewItem item(option);
        initStyleOption(&item, index);
        paintPrefixedText(painter, item, prefix);
        return;
    }
    if (!hasSeparatorAbove(index)) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }
    const int y = option.rect.top() + kSeparatorSpace / 2;
    painter->save();
    painter->setPen(option.palette.color(QPalette::Mid));
    painter->drawLine(option.rect.left(), y, option.rect.right(), y);
    painter->restore();
    QStyleOptionViewItem item(option);
    item.rect.setTop(option.rect.top() + kSeparatorSpace);
    QStyledItemDelegate::paint(painter, item, index);
}

///
/// \brief Shows the complete text as a tooltip while the cell elides it and the model gives no tooltip.
/// \param event Help event.
/// \param view View containing the cell.
/// \param option Cell geometry and state.
/// \param index Cell index.
/// \return Whether the event was handled.
///
bool ItemDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                             const QModelIndex &index)
{
    if (event->type() == QEvent::ToolTip && !index.data(Qt::ToolTipRole).isValid()) {
        QStyleOptionViewItem styled(option);
        initStyleOption(&styled, index);
        if (!styled.text.isEmpty() && textOverflows(styled)) {
            showTextTip(event, view, option.rect, styled.text);
            return true;
        }
    }
    return QStyledItemDelegate::helpEvent(event, view, option, index);
}

///
/// \brief Tells whether the text of a cell is wider than the room the style gives it.
/// \param styled Cell option already filled by initStyleOption().
/// \return True when the style elides the text.
///
bool ItemDelegate::textOverflows(const QStyleOptionViewItem &styled) const
{
    const QStyle *style = styled.widget ? styled.widget->style() : QApplication::style();
    const QRect text = style->subElementRect(QStyle::SE_ItemViewItemText, &styled, styled.widget);
    const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &styled, styled.widget) + 1;
    // The style elides by fractional width; a rounded advance misses overflows below half a pixel.
    const int prefix = styled.index.data(ItemRoles::BoldPrefixLength).toInt();
    QFont bold = styled.font;
    bold.setBold(true);
    const qreal width = QFontMetricsF(styled.font).horizontalAdvance(styled.text.mid(prefix))
        + (prefix ? QFontMetricsF(bold).horizontalAdvance(styled.text.left(prefix)) : 0);
    return width > text.width() - 2 * margin;
}

///
/// \brief Shows text as a tooltip over a cell.
/// \param event Help event that asked for the tooltip.
/// \param view View containing the cell.
/// \param cell Cell rectangle; the tooltip hides when the pointer leaves it.
/// \param text Plain text to show.
///
void ItemDelegate::showTextTip(const QHelpEvent *event, QAbstractItemView *view, const QRect &cell,
                               const QString &text)
{
    TextToolTip::show(event, view->viewport(), text, cell);
}

///
/// \brief Adds the icon or status dot the model describes through the custom roles, mutes the text of
///        muted items and drops the focus frame of the current cell.
/// \param option Option to fill.
/// \param index Cell index.
///
void ItemDelegate::initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const
{
    QStyledItemDelegate::initStyleOption(option, index);
    // Rows are selected whole; a focus frame around the current cell alone reads as a stray selection.
    option->state &= ~QStyle::State_HasFocus;
    if (index.data(ItemRoles::Muted).toBool())
        option->palette.setColor(QPalette::Text, AppColors::secondaryText(option->palette));

    const QVariant iconName = index.data(ItemRoles::IconName);
    if (iconName.isValid()) {
        const QIcon icon = AppIcons::icon(iconName.toString());
        if (icon.isNull())
            return;
        option->icon = icon;
        option->features |= QStyleOptionViewItem::HasDecoration;
        if (!option->decorationSize.isValid() || option->decorationSize.width() < 16)
            option->decorationSize = QSize(16, 16);
        return;
    }

    const QIcon dot = AppIcons::statusDot(ItemRoles::statusFrom(index.data(ItemRoles::Status)));
    if (dot.isNull())
        return;
    // Status dots stay text-sized even in views with large icons.
    const int side = qRound(option->fontMetrics.height() * kStatusDotScale);
    option->icon = dot;
    option->features |= QStyleOptionViewItem::HasDecoration;
    option->decorationSize = QSize(side, side);
}
