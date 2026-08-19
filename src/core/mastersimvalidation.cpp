#include "mastersimvalidation.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QtMath>

namespace MasterSimValidation {
namespace {

constexpr int kMaxIoa = 0xFFFFFF;

bool validIoa(int ioa)
{
    return ioa > 0 && ioa <= kMaxIoa;
}

bool validType(int type)
{
    return type >= PointType::YX && type <= PointType::YT;
}

double similarity(const QString &left, const QString &right)
{
    if (left == right)
        return 1.0;
    if (left.isEmpty() || right.isEmpty())
        return 0.0;

    QVector<int> previous(right.size() + 1);
    QVector<int> current(right.size() + 1);
    for (int j = 0; j <= right.size(); ++j)
        previous[j] = j;
    for (int i = 1; i <= left.size(); ++i) {
        current[0] = i;
        for (int j = 1; j <= right.size(); ++j) {
            const int cost = left.at(i - 1) == right.at(j - 1) ? 0 : 1;
            current[j] = qMin(qMin(current[j - 1] + 1, previous[j] + 1),
                              previous[j - 1] + cost);
        }
        previous.swap(current);
    }
    return 1.0 - static_cast<double>(previous.last()) / qMax(left.size(), right.size());
}

} // namespace

QString normalizeName(const QString &name)
{
    QString result = name.normalized(QString::NormalizationForm_KC).trimmed().toLower();
    result.replace(QRegularExpression(QStringLiteral("[（【〔]")), QStringLiteral("("));
    result.replace(QRegularExpression(QStringLiteral("[）】〕]")), QStringLiteral(")"));
    result.replace(QRegularExpression(QStringLiteral("[，、；：]")), QStringLiteral(","));
    result.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    return result;
}

Admission evaluateAdmission(bool imported, bool parsed,
                            const QVector<MasterPointRecord> &points)
{
    Admission result;
    if (!imported)
        result.reasons.append(QStringLiteral("未导入主站点表"));
    else if (!parsed)
        result.reasons.append(QStringLiteral("主站点表解析失败"));
    if (!imported || !parsed) {
        result.conclusion = QStringLiteral("不允许开始验收");
        return result;
    }

    if (points.isEmpty())
        result.reasons.append(QStringLiteral("主站点表没有有效点"));
    QHash<int, int> ioaCounts;
    for (const auto &point : points) {
        if (!validIoa(point.ioa))
            result.reasons.append(QStringLiteral("存在非法 IOA：%1").arg(point.ioa));
        else
            ++ioaCounts[point.ioa];
        if (!validType(point.pointType))
            result.reasons.append(QStringLiteral("存在未识别点类型：%1").arg(point.name));
        if (point.name.trimmed().isEmpty())
            result.reasons.append(QStringLiteral("存在点名称为空"));
        if (point.pointType == PointType::YC && (!qIsFinite(point.ratio) || point.ratio <= 0.0))
            result.reasons.append(QStringLiteral("存在无效遥测变比：%1").arg(point.name));
    }
    for (auto it = ioaCounts.cbegin(); it != ioaCounts.cend(); ++it) {
        if (it.value() > 1)
            result.reasons.append(QStringLiteral("存在重复 IOA：%1").arg(it.key()));
    }

    result.allowed = result.reasons.isEmpty();
    result.conclusion = result.allowed ? QStringLiteral("可以开始验收")
                                       : QStringLiteral("不允许开始验收");
    return result;
}

Report compare(const QVector<MasterPointRecord> &masterPoints,
               const QVector<RcdPointRecord> &rcdPoints,
               const QSet<int> &manuallyConfirmedMasterIds)
{
    Report report;
    report.statistics.total = masterPoints.size();

    QHash<int, QVector<RcdPointRecord>> rcdByIoa;
    for (const auto &point : rcdPoints)
        rcdByIoa[point.pointNo].append(point);
    QHash<int, int> masterIoaCounts;
    for (const auto &point : masterPoints)
        ++masterIoaCounts[point.ioa];
    QSet<int> usedRcdIds;

    for (const auto &master : masterPoints) {
        PointResult point;
        point.master = master;
        point.manuallyConfirmed = manuallyConfirmedMasterIds.contains(master.id);

        if (!validIoa(master.ioa) || masterIoaCounts.value(master.ioa) > 1) {
            point.severity = Severity::Blocking;
            point.conclusion = QStringLiteral("阻断");
            point.description = !validIoa(master.ioa) ? QStringLiteral("IOA 非法")
                                                       : QStringLiteral("IOA 重复，无法唯一对应");
            ++report.statistics.blocking;
            report.points.append(point);
            continue;
        }
        if (rcdPoints.isEmpty()) {
            point.severity = Severity::Skipped;
            point.conclusion = QStringLiteral("已跳过");
            point.description = QStringLiteral("未导入 RCD，已跳过主站点表与 RCD 对比");
            report.points.append(point);
            continue;
        }

        const auto candidates = rcdByIoa.value(master.ioa);
        if (candidates.size() != 1) {
            point.severity = candidates.isEmpty() ? Severity::Failure : Severity::Blocking;
            point.conclusion = candidates.isEmpty() ? QStringLiteral("不一致") : QStringLiteral("阻断");
            point.description = candidates.isEmpty() ? QStringLiteral("RCD 缺失")
                                                       : QStringLiteral("RCD IOA 重复，无法唯一对应");
            candidates.isEmpty() ? ++report.statistics.rcdMissing : ++report.statistics.blocking;
            if (candidates.isEmpty())
                ++report.statistics.inconsistent;
            report.points.append(point);
            continue;
        }

        point.hasRcd = true;
        point.rcd = candidates.first();
        point.ioaPassed = true;
        usedRcdIds.insert(point.rcd.id);
        point.typePassed = validType(master.pointType) && master.pointType == point.rcd.pointType;
        const QString masterName = normalizeName(master.name);
        const QString rcdName = normalizeName(point.rcd.name.isEmpty() ? point.rcd.description
                                                                       : point.rcd.name);
        point.namePassed = !masterName.isEmpty() && masterName == rcdName;
        point.nameSimilar = !point.namePassed && similarity(masterName, rcdName) >= 0.80;

        if (!point.typePassed) {
            point.severity = Severity::Failure;
            point.conclusion = QStringLiteral("不一致");
            point.description = QStringLiteral("点类型不一致");
            ++report.statistics.typeMismatch;
            ++report.statistics.inconsistent;
        } else if (point.namePassed) {
            point.severity = Severity::Pass;
            point.conclusion = QStringLiteral("一致");
            ++report.statistics.consistent;
        } else if (point.nameSimilar && point.manuallyConfirmed) {
            point.severity = Severity::Warning;
            point.conclusion = QStringLiteral("基本一致");
            point.description = QStringLiteral("名称相似，已人工确认");
            ++report.statistics.nameSimilar;
            ++report.statistics.manuallyConfirmed;
            ++report.statistics.basicallyConsistent;
        } else {
            point.severity = Severity::Failure;
            point.conclusion = QStringLiteral("不一致");
            point.description = point.nameSimilar ? QStringLiteral("名称相似，待人工确认")
                                                   : QStringLiteral("名称不一致或缺失");
            point.nameSimilar ? ++report.statistics.nameSimilar
                              : ++report.statistics.nameMismatch;
            ++report.statistics.inconsistent;
        }
        report.points.append(point);
    }

    for (const auto &rcd : rcdPoints) {
        if (!usedRcdIds.contains(rcd.id))
            report.extraRcdPoints.append(rcd);
    }
    report.statistics.rcdExtra = report.extraRcdPoints.size();
    if (report.statistics.total > 0) {
        report.statistics.consistencyRate =
            100.0 * (report.statistics.consistent + report.statistics.basicallyConsistent)
            / report.statistics.total;
    }
    return report;
}

} // namespace MasterSimValidation
