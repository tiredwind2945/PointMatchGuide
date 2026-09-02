#pragma once
#include <QSet>
#include <QString>
#include <QtGlobal>

/// 批次令牌同时限定数据世代与工程，迟到回调不能消费新批次的等待计数。
struct ValidationTicket { quint64 generation = 0; QString project; };
class ValidationSession
{
public:
    ValidationTicket ticket(const QString &project) const;
    bool accepts(const ValidationTicket &ticket, const QString &project) const;
    void invalidate();
private:
    quint64 m_generation = 0;
};

/// 总览与汇总报告共用门槛规则，未完成全部范围时不能显示可进入下一步。
struct ValidationGateInput {
    QSet<QString> requiredCategories;
    QSet<QString> completedCategories;
    bool running = false;
    bool coherenceRequired = false;
    bool coherenceComplete = false;
    int errors = 0;
    int warnings = 0;
};
QString validationGateText(const ValidationGateInput &input);
