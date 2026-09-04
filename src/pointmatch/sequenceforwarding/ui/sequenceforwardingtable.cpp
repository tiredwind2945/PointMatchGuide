#include "sequenceforwardingtable.h"

#include <QApplication>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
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

QIcon drawExecutionStatusIcon(SequenceForwardingTable::ExecutionStatusVisual visual)
{
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);

    if (visual == SequenceForwardingTable::ExecutionStatusVisual::Ready) {
        // 播放三角表示该点具备条件、等待用户或任务触发。
        QPainterPath path;
        path.moveTo(5.0, 3.0);
        path.lineTo(13.0, 8.0);
        path.lineTo(5.0, 13.0);
        path.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 105, 190));
        painter.drawPath(path);
    } else if (visual == SequenceForwardingTable::ExecutionStatusVisual::Completed) {
        // 圆形勾只表达本轮发送完成，不与累计验收混用。
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(27, 145, 72));
        painter.drawEllipse(QRectF(1.0, 1.0, 14.0, 14.0));
        QPen checkPen(Qt::white, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(checkPen);
        painter.drawLine(QPointF(4.0, 8.0), QPointF(7.0, 11.0));
        painter.drawLine(QPointF(7.0, 11.0), QPointF(12.0, 5.0));
    } else {
        // 金色徽章表示该点已累计满足验收条件，和单轮完成形成明显区分。
        const QPolygonF badge({QPointF(8.0, 1.0), QPointF(10.0, 5.0),
                              QPointF(15.0, 5.0), QPointF(11.0, 9.0),
                              QPointF(13.0, 14.0), QPointF(8.0, 11.0),
                              QPointF(3.0, 14.0), QPointF(5.0, 9.0),
                              QPointF(1.0, 5.0), QPointF(6.0, 5.0)});
        painter.setPen(QPen(QColor(166, 105, 0), 1.0, Qt::SolidLine, Qt::RoundCap,
                            Qt::RoundJoin));
        painter.setBrush(QColor(230, 163, 25));
        painter.drawPolygon(badge);
    }
    return QIcon(pixmap);
}

void applyResultRow(QTableWidget *table, int row,
                    const SequenceForwardingResultRecord &result)
{
    using namespace SequenceForwardingTable;
    put(table, row, StatusColumn, SequenceForwardingPolicy::resultStatusText(result.status));
    auto *status = table->item(row, StatusColumn);
    const bool pending = result.status == QLatin1String("PENDING");
    status->setForeground(pending ? QApplication::palette().color(QPalette::Text)
        : result.status == QLatin1String("COMPLETED") ? QColor(0, 128, 0)
                                                       : QColor(190, 35, 35));
    if (result.status == QLatin1String("COMPLETED"))
        status->setIcon(executionStatusIcon(ExecutionStatusVisual::Completed));
    status->setToolTip(result.reason);
    put(table, row, SentValueColumn, pending ? QString() : result.sentValue);
    const ReasonKind reasonKind = result.status == QLatin1String("COMPLETED")
        ? ReasonKind::None
        : pending ? ReasonKind::NotExecuted : ReasonKind::ExecutionFailure;
    setReason(table, row,
              result.status == QLatin1String("COMPLETED") ? QString() : result.reason,
              reasonKind);
    put(table, row, FinishedAtColumn, pending ? QString()
        : result.finishedAt.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss")));
}
}

QIcon SequenceForwardingTable::executionStatusIcon(ExecutionStatusVisual visual)
{
    // 缓存三张小图，避免大点表刷新时重复进行像素绘制。
    static const QIcon ready = drawExecutionStatusIcon(ExecutionStatusVisual::Ready);
    static const QIcon completed = drawExecutionStatusIcon(ExecutionStatusVisual::Completed);
    static const QIcon accepted = drawExecutionStatusIcon(ExecutionStatusVisual::Accepted);
    if (visual == ExecutionStatusVisual::Ready)
        return ready;
    if (visual == ExecutionStatusVisual::Completed)
        return completed;
    return accepted;
}

void SequenceForwardingTable::setReason(QTableWidget *table, int row, const QString &detail,
                                        ReasonKind kind, const QString &technicalCode)
{
    if (!table || row < 0 || row >= table->rowCount())
        return;
    QString text;
    if (!detail.isEmpty()) {
        if (kind == ReasonKind::StaticUnavailable || kind == ReasonKind::RuntimeUnavailable)
            text = QStringLiteral("不可执行：") + detail;
        else if (kind == ReasonKind::ExecutionFailure)
            text = QStringLiteral("执行失败：") + detail;
        else if (kind == ReasonKind::NotExecuted)
            text = QStringLiteral("未执行：") + detail;
        else
            text = detail;
    } else {
        kind = ReasonKind::None;
    }
    put(table, row, ReasonColumn, text);
    QTableWidgetItem *item = table->item(row, ReasonColumn);
    item->setData(ReasonKindRole, static_cast<int>(kind));
    item->setData(ReasonCodeRole, technicalCode);
    item->setToolTip(technicalCode.isEmpty()
        ? text : QStringLiteral("%1\n原因代码：%2").arg(text, technicalCode));
}

void SequenceForwardingTable::beginRun(QTableWidget *table, const QSet<int> &selectedRcdIds,
                                       bool preserveUnselected)
{
    const QSignalBlocker blocker(table);
    for (int row = 0; row < table->rowCount(); ++row) {
        const QTableWidgetItem *selection = table->item(row, SelectColumn);
        const bool selected = selectedRcdIds.contains(pointId(table, row));
        const QVariant executableData = selection ? selection->data(ExecutableRole) : QVariant();
        const bool executable = !executableData.isValid() || executableData.toBool();
        // 手动逐点操作是连续核对过程，不能让本次未点击的行丢失既有结果。
        if (!selected && preserveUnselected && executable)
            continue;
        for (int column : {SentValueColumn, FinishedAtColumn})
            put(table, row, column, {});
        // 静态不可执行是本轮仍然有效的准入结论，只清除它可能残留的上轮结果值。
        if (!selected && !executable)
            continue;
        put(table, row, StatusColumn, selected ? QStringLiteral("未执行") : QStringLiteral("未参与本轮"));
        setReason(table, row, {}, ReasonKind::None);
    }
}

void SequenceForwardingTable::applyResult(QTableWidget *table,
                                         const SequenceForwardingResultRecord &result)
{
    const QSignalBlocker blocker(table);
    for (int row = 0; row < table->rowCount(); ++row) {
        if (pointId(table, row) != result.rcdPointId)
            continue;
        applyResultRow(table, row, result);
    }
}

void SequenceForwardingTable::applyResultAtRow(
    QTableWidget *table, int row, const SequenceForwardingResultRecord &result)
{
    if (!table || row < 0 || row >= table->rowCount())
        return;
    const QSignalBlocker blocker(table);
    applyResultRow(table, row, result);
}
