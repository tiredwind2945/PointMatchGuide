#include "pointmatch/sequenceforwarding/ui/sequenceforwardingtable.h"

#include <QApplication>
#include <QTableWidget>
#include <QDebug>
#include <memory>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTableWidget table(3, 15);
    using namespace SequenceForwardingTable;
    const qint64 readyIcon = executionStatusIcon(ExecutionStatusVisual::Ready).cacheKey();
    const qint64 completedIcon = executionStatusIcon(ExecutionStatusVisual::Completed).cacheKey();
    const qint64 acceptedIcon = executionStatusIcon(ExecutionStatusVisual::Accepted).cacheKey();
    bool ok = readyIcon != 0 && completedIcon != 0 && acceptedIcon != 0
        && readyIcon != completedIcon && readyIcon != acceptedIcon
        && completedIcon != acceptedIcon;
    for (int row = 0; row < 3; ++row) {
        auto cell = std::make_unique<QTableWidgetItem>();
        cell->setData(ExecutableRole, true);
        cell->setData(RcdPointIdRole, row < 2 ? 1 : 2); // 同一 RCD 可对应多条展示行。
        table.setItem(row, SelectColumn, cell.release());
    }
    beginRun(&table, {1, 2});
    SequenceForwardingResultRecord result;
    result.rcdPointId = 1;
    result.status = QStringLiteral("COMPLETED");
    result.sentValue = QStringLiteral("分→合");
    result.reason = QStringLiteral("上一轮原因");
    result.finishedAt = QDateTime::currentDateTime();
    applyResult(&table, result);
    ok &= table.item(0, StatusColumn)->text() == QStringLiteral("已完成")
        && table.item(0, StatusColumn)->icon().cacheKey() == completedIcon
        && table.item(0, ReasonColumn)->text().isEmpty()
        && table.item(1, SentValueColumn)->text() == result.sentValue;
    setReason(&table, 2, QStringLiteral("未建立映射"), ReasonKind::StaticUnavailable,
              QStringLiteral("UNMAPPED"));
    ok &= table.item(2, ReasonColumn)->text() == QStringLiteral("不可执行：未建立映射")
        && table.item(2, ReasonColumn)->toolTip().contains(QStringLiteral("UNMAPPED"));
    // 手动单点开始时只重置当前点，其他行保留此前的状态和结果。
    table.item(2, StatusColumn)->setText(QStringLiteral("历史状态"));
    table.item(2, SentValueColumn)->setText(QStringLiteral("历史值"));
    beginRun(&table, {1}, true);
    ok &= table.item(0, StatusColumn)->text() == QStringLiteral("未执行")
        && table.item(0, SentValueColumn)->text().isEmpty()
        && table.item(2, StatusColumn)->text() == QStringLiteral("历史状态")
        && table.item(2, SentValueColumn)->text() == QStringLiteral("历史值");
    // 第二轮缩小选择，可执行行清掉旧运行结果；静态不可执行行保留当前原因。
    table.item(2, SelectColumn)->setData(ExecutableRole, false);
    setReason(&table, 2, QStringLiteral("未建立映射"), ReasonKind::StaticUnavailable,
              QStringLiteral("UNMAPPED"));
    beginRun(&table, {1});
    for (int row = 0; row < 2; ++row) {
        ok &= table.item(row, StatusColumn)->text() == QStringLiteral("未执行");
        for (int column : {SentValueColumn, ReasonColumn, FinishedAtColumn})
            ok &= table.item(row, column)->text().isEmpty();
    }
    ok &= table.item(2, StatusColumn)->text() == QStringLiteral("历史状态")
        && table.item(2, SentValueColumn)->text().isEmpty()
        && table.item(2, ReasonColumn)->text() == QStringLiteral("不可执行：未建立映射")
        && table.item(2, FinishedAtColumn)->text().isEmpty();
    table.item(0, StatusColumn)->setText(QStringLiteral("执行中（1/1）"));
    result.status = QStringLiteral("PENDING");
    applyResult(&table, result);
    ok &= table.item(0, StatusColumn)->text() == QStringLiteral("未执行")
        && table.item(0, ReasonColumn)->text() == QStringLiteral("未执行：上一轮原因")
        && table.item(0, SentValueColumn)->text().isEmpty()
        && table.item(0, FinishedAtColumn)->text().isEmpty();
    result.status = QStringLiteral("PARTIAL");
    result.sentValue = QStringLiteral("分");
    applyResult(&table, result);
    ok &= table.item(1, StatusColumn)->text() == QStringLiteral("部分完成")
        && table.item(1, ReasonColumn)->text() == QStringLiteral("执行失败：上一轮原因")
        && table.item(1, SentValueColumn)->text() == QStringLiteral("分");
    // 运行期已有 RCD 行索引时只改指定行，不再扫描或误改同 ID 投影行。
    table.item(0, StatusColumn)->setText(QStringLiteral("保留"));
    result.status = QStringLiteral("COMPLETED");
    result.sentValue = QStringLiteral("合");
    applyResultAtRow(&table, 1, result);
    ok &= table.item(0, StatusColumn)->text() == QStringLiteral("保留")
        && table.item(1, StatusColumn)->text() == QStringLiteral("已完成")
        && table.item(1, SentValueColumn)->text() == QStringLiteral("合");
    if (!ok)
        qCritical() << "Run reset/stop projection retained stale or incomplete row data";
    return ok ? 0 : 1;
}
