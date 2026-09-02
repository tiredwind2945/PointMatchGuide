#include "sequenceforwardingtable.h"

#include <QApplication>
#include <QPalette>
#include <QSignalBlocker>
#include <QTableWidget>
#include <memory>

namespace {
int pointId(QTableWidget *table, int row)
{
    const auto *item = table->item(row, SequenceForwardingTable::SelectColumn);
    return item ? item->data(SequenceForwardingTable::RcdPointIdRole).toInt() : 0;
}

void put(QTableWidget *table, int row, int column, const QString &text)
{
    auto cell = std::make_unique<QTableWidgetItem>(text);
    cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);
    table->setItem(row, column, cell.release());
}
}

void SequenceForwardingTable::beginRun(QTableWidget *table, const QSet<int> &selectedRcdIds,
                                       bool preserveUnselected)
{
    const QSignalBlocker blocker(table);
    for (int row = 0; row < table->rowCount(); ++row) {
        const bool selected = selectedRcdIds.contains(pointId(table, row));
        // 手动逐点操作是连续核对过程，不能让本次未点击的行丢失既有结果。
        if (!selected && preserveUnselected)
            continue;
        put(table, row, StatusColumn, selected ? QStringLiteral("未执行") : QStringLiteral("未参与本轮"));
        for (int column : {SentValueColumn, ReasonColumn, FinishedAtColumn})
            put(table, row, column, {});
    }
}

void SequenceForwardingTable::applyResult(QTableWidget *table,
                                         const SequenceForwardingResultRecord &result)
{
    const QSignalBlocker blocker(table);
    for (int row = 0; row < table->rowCount(); ++row) {
        if (pointId(table, row) != result.rcdPointId)
            continue;
        put(table, row, StatusColumn, SequenceForwardingPolicy::resultStatusText(result.status));
        auto *status = table->item(row, StatusColumn);
        const bool pending = result.status == QLatin1String("PENDING");
        status->setForeground(pending ? QApplication::palette().color(QPalette::Text)
            : result.status == QLatin1String("COMPLETED") ? QColor(0, 128, 0) : QColor(190, 35, 35));
        status->setToolTip(result.reason);
        put(table, row, SentValueColumn, pending ? QString() : result.sentValue);
        put(table, row, ReasonColumn, result.reason);
        put(table, row, FinishedAtColumn, pending ? QString()
            : result.finishedAt.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss")));
    }
}
