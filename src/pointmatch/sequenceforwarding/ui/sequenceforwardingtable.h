#pragma once

#include <QSet>
#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"

class QTableWidget;
class QIcon;

/// 任务表的本轮结果投影；不访问数据库、不决定执行规则。
namespace SequenceForwardingTable {
/// 执行状态使用不同图形表达不同阶段，避免仅靠相近的绿色文字判断。
enum class ExecutionStatusVisual {
    Ready,
    Completed,
    Accepted
};

/// 同一原因列区分启动前不可执行、运行后失败和停止未执行，避免语义混用。
enum class ReasonKind {
    None,
    StaticUnavailable,
    RuntimeUnavailable,
    ExecutionFailure,
    NotExecuted
};

constexpr int SelectColumn = 0;
constexpr int StatusColumn = 11;
constexpr int SentValueColumn = 12;
constexpr int ReasonColumn = 13;
constexpr int FinishedAtColumn = 14;
constexpr int ExecutableRole = Qt::UserRole + 1;
constexpr int RcdPointIdRole = Qt::UserRole + 2;
constexpr int ReasonKindRole = Qt::UserRole + 20;
constexpr int ReasonCodeRole = Qt::UserRole + 21;
/// 返回跨平台一致的状态图标：可执行、已完成和已验收分别使用三角、勾和徽章。
QIcon executionStatusIcon(ExecutionStatusVisual visual);
/// 统一原因列的前缀、技术代码提示和语义角色。
void setReason(QTableWidget *table, int row, const QString &detail, ReasonKind kind,
               const QString &technicalCode = {});
/// 初始化本轮展示；静态不可执行行保留当前原因，单点手动任务可保留其他可执行行。
void beginRun(QTableWidget *table, const QSet<int> &selectedRcdIds,
              bool preserveUnselected = false);
void applyResult(QTableWidget *table, const SequenceForwardingResultRecord &result);
/// 已知稳定行号时只更新该行，避免连续手动转发反复扫描整张任务表。
void applyResultAtRow(QTableWidget *table, int row,
                      const SequenceForwardingResultRecord &result);
}
