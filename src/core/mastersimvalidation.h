#pragma once

#include "dbtypes.h"

#include <QSet>
#include <QStringList>
#include <QVector>

/// 模拟主站模式的静态校验结论。
namespace MasterSimValidation {

enum class Severity { Pass, Warning, Failure, Blocking, Skipped };

struct PointResult
{
    MasterPointRecord master;
    RcdPointRecord rcd;
    bool hasRcd = false;
    bool ioaPassed = false;
    bool typePassed = false;
    bool namePassed = false;
    bool nameSimilar = false;
    bool manuallyConfirmed = false;
    Severity severity = Severity::Failure;
    QString conclusion;
    QString description;
};

struct Statistics
{
    int total = 0;
    int consistent = 0;
    int basicallyConsistent = 0;
    int inconsistent = 0;
    int blocking = 0;
    int rcdMissing = 0;
    int rcdExtra = 0;
    int typeMismatch = 0;
    int nameSimilar = 0;
    int nameMismatch = 0;
    int manuallyConfirmed = 0;
    double consistencyRate = 0.0;
};

struct Report
{
    QVector<PointResult> points;
    QVector<RcdPointRecord> extraRcdPoints;
    Statistics statistics;
};

struct Admission
{
    bool allowed = false;
    bool warning = false;
    QString conclusion;
    QStringList reasons;
};

/// 校验主站点表是否达到动态验收最低条件。
Admission evaluateAdmission(bool imported, bool parsed,
                            const QVector<MasterPointRecord> &points);

/// 以主站点表为基准，严格按 IOA 关联 RCD；RCD 为空时返回“已跳过”。
Report compare(const QVector<MasterPointRecord> &masterPoints,
               const QVector<RcdPointRecord> &rcdPoints,
               const QSet<int> &manuallyConfirmedMasterIds = {});

/// 名称比较归一化：保留分、合、动作、告警、闭锁等业务关键词。
QString normalizeName(const QString &name);

} // namespace MasterSimValidation
