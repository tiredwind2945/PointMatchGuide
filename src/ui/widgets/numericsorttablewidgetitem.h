#pragma once

#include <QTableWidgetItem>

/// QTableWidget 数值感知单元格。
///
/// QTableWidgetItem 默认会将文本形式的点号、序号按字典序排列，
/// 导致 10 排在 2 前面。当比较两侧都是有效数值时改用数值比较，
/// 否则保留 Qt 原有的文本排序语义。
class NumericSortTableWidgetItem final : public QTableWidgetItem
{
public:
    explicit NumericSortTableWidgetItem(const QString &text = QString())
        : QTableWidgetItem(text)
    {
    }

    bool operator<(const QTableWidgetItem &other) const override
    {
        bool leftOk = false;
        bool rightOk = false;
        const double leftValue = text().trimmed().toDouble(&leftOk);
        const double rightValue = other.text().trimmed().toDouble(&rightOk);
        if (leftOk && rightOk)
            return leftValue < rightValue;

        return QTableWidgetItem::operator<(other);
    }
};
