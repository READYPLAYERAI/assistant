#pragma once

#include <QStyledItemDelegate>

namespace ThreadItemRoles {
enum Role {
    Preview = Qt::UserRole + 1,
    LastMessageAt = Qt::UserRole + 2,
};
}

class ThreadItemDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit ThreadItemDelegate(QObject *parent = nullptr);
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};
