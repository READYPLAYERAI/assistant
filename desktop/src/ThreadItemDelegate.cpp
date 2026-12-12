#include "ThreadItemDelegate.h"

#include "TimeFormat.h"

#include <QApplication>
#include <QFontMetrics>
#include <QPainter>
#include <QStyle>

ThreadItemDelegate::ThreadItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

QSize ThreadItemDelegate::sizeHint(const QStyleOptionViewItem &option,
                                   const QModelIndex &index) const
{
    Q_UNUSED(index)
    return QSize(0, 2 * QFontMetrics(option.font).height() + 14);
}

void ThreadItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                               const QModelIndex &index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    opt.text.clear();

    QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

    const QRect content = opt.rect.adjusted(8, 5, -8, -5);

    const QString title = index.data(Qt::DisplayRole).toString();
    const QString preview = index.data(ThreadItemRoles::Preview).toString().simplified();

    const QString lastMessageAt = index.data(ThreadItemRoles::LastMessageAt).toString();
    const QString timeText = lastMessageAt.isEmpty()
        ? QString()
        : formatRelativeTime(parseMessageTime(lastMessageAt));

    const QFont titleFont = opt.font;
    QFont subtitleFont = opt.font;
    subtitleFont.setPointSizeF(qMax(7.0, opt.font.pointSizeF() * 0.9));

    const QColor titleColor = opt.state & QStyle::State_Selected
        ? opt.palette.color(QPalette::HighlightedText)
        : opt.palette.color(QPalette::Text);

    QColor subtitleColor = opt.palette.color(QPalette::PlaceholderText);
    if (!subtitleColor.isValid())
        subtitleColor = opt.palette.color(QPalette::Disabled, QPalette::Text);
    if (opt.state & QStyle::State_Selected)
        subtitleColor = titleColor;

    const QFontMetrics titleMetrics(titleFont);
    const QFontMetrics subtitleMetrics(subtitleFont);

    const int lineHeight = titleMetrics.height();
    const QRect titleLine(content.left(), content.top(), content.width(), lineHeight);
    const QRect previewLine(content.left(), content.top() + lineHeight, content.width(),
                            content.height() - lineHeight);

    const int timeWidth = timeText.isEmpty()
        ? 0
        : subtitleMetrics.horizontalAdvance(timeText) + 8;
    const QRect titleRect(titleLine.left(), titleLine.top(), titleLine.width() - timeWidth,
                          titleLine.height());

    painter->save();
    painter->setClipRect(opt.rect);

    painter->setFont(titleFont);
    painter->setPen(titleColor);
    painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                      titleMetrics.elidedText(title, Qt::ElideRight, titleRect.width()));

    if (!timeText.isEmpty()) {
        painter->setFont(subtitleFont);
        painter->setPen(subtitleColor);
        painter->drawText(titleLine, Qt::AlignRight | Qt::AlignVCenter,
                          subtitleMetrics.elidedText(timeText, Qt::ElideRight,
                                                     titleLine.width()));
    }

    painter->setFont(subtitleFont);
    painter->setPen(subtitleColor);
    painter->drawText(previewLine, Qt::AlignLeft | Qt::AlignVCenter,
                      subtitleMetrics.elidedText(preview, Qt::ElideRight,
                                                 previewLine.width()));

    painter->restore();
}
