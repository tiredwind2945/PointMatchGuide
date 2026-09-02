#pragma once

#include <QSet>
#include "core/sequenceforwarding.h"

class QTableWidget;

/// 任务表的本轮结果投影；不访问数据库、不决定执行规则。
namespace SequenceForwardingTable {
constexpr int SelectColumn = 0;
constexpr int StatusColumn = 11;
constexpr int SentValueColumn = 12;
constexpr int ReasonColumn = 13;
constexpr int FinishedAtColumn = 14;
constexpr int RcdPointIdRole = Qt::UserRole + 2;
/// 初始化本轮展示；单点手动任务可保留未参与行的既有状态和结果。
void beginRun(QTableWidget *table, const QSet<int> &selectedRcdIds,
              bool preserveUnselected = false);
void applyResult(QTableWidget *table, const SequenceForwardingResultRecord &result);
}
