#include "validationstate.h"

ValidationTicket ValidationSession::ticket(const QString &project) const
{ return {m_generation, project}; }

bool ValidationSession::accepts(const ValidationTicket &ticket, const QString &project) const
{ return ticket.generation == m_generation && ticket.project == project; }

void ValidationSession::invalidate() { ++m_generation; }

QString validationGateText(const ValidationGateInput &input)
{
    if (input.running) return QStringLiteral("— 校验中");
    if (input.errors > 0) return QStringLiteral("❌ 存在错误，建议修复后再进行模拟/对点");
    if (input.requiredCategories.isEmpty()) return QStringLiteral("— 未校验");
    if (!input.completedCategories.contains(input.requiredCategories)
        || (input.coherenceRequired && !input.coherenceComplete))
        return QStringLiteral("— 校验未完成，请完成文件及一致性校验");
    if (input.warnings > 0) return QStringLiteral("⚠ 存在警告，建议确认");
    return QStringLiteral("✅ 可进入下一步");
}
