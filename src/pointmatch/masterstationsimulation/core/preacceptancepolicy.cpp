#include "preacceptancepolicy.h"
#include "projectdata/pointtypes.h"
#include <QSet>
#include <cmath>
QString PreAcceptancePolicy::validateBasis(
    const QVector<MasterPointRecord>& points, const QVariantList& files)
{
    int masterFiles = 0;
    for (const auto& v : files)
        if (v.toMap().value("file_type").toInt() == 4)
            ++masterFiles;
    if (masterFiles != 1)
        return QStringLiteral("正式预验收需要唯一的工程主站点表，临时或 RCD 点表不能代替。");
    if (points.isEmpty() || points.size() > 10000)
        return QStringLiteral("主站点表为空或超过 10000 点。");
    QSet<quint64> keys;
    for (const auto& p : points)
    {
        if (p.pointType < 1 || p.pointType > 4 || p.ioa <= 0 || p.ioa > 0xffffff
            || p.name.trimmed().isEmpty())
            return QStringLiteral("主站点表存在非法类型、IOA 或空点名。");
        const auto k = key(p.pointType, normalize104Ioa(p.pointType, p.ioa));
        if (keys.contains(k))
            return QStringLiteral("主站点表存在同类型重复 IOA，请修正后再验收。");
        keys.insert(k);
        if (p.pointType == 2 && (!std::isfinite(p.ratio) || p.ratio <= 0))
            return QStringLiteral("遥测变比无效。");
    }
    return { };
}
QString PreAcceptancePolicy::validateConfirmation(const PreAcceptanceRun& run,
    const QVector<PreAcceptanceEvent>& events, const PreAcceptanceConfirmation& c)
{
    bool known = false;
    for (const auto& p : run.points)
        if (p.pointType == c.type && quint32(p.ioa) == c.ioa)
            known = true;
    if (!known)
        return QStringLiteral("未知点不能归入主站点表验收。");
    if (c.status != "PASS" && c.status != "FAIL" && c.status != "UNTESTED")
        return QStringLiteral("验收状态无效。");
    if (c.operatorName.trimmed().isEmpty() || !c.acceptedAt.isValid())
        return QStringLiteral("验收人或确认时间无效。");
    if (c.status != "UNTESTED" && c.note.trimmed().isEmpty())
        return QStringLiteral("请填写现场核对说明，再确认通过或失败。");
    if (c.status == "UNTESTED")
        return { };
    PreAcceptanceEvent sample;
    for (const auto& e : events)
        if (e.sequence == c.sampleSequence && e.type == c.type && e.ioa == c.ioa)
            sample = e;
    if (c.status == "PASS")
    {
        if (!sample.sequence || !sample.success
            || sample.kind != (c.type <= 2 ? QStringLiteral("RECEIVE") : QStringLiteral("COMMAND"))
            || (sample.kind == "RECEIVE" && sample.quality != 0))
            return QStringLiteral("没有本轮有效接收值或成功执行回执，不能确认通过。");
        if (sample.type == 2)
        {
            bool ok = false;
            const double value = sample.value.toDouble(&ok);
            if (!ok || !std::isfinite(value))
                return QStringLiteral("遥测接收值无效，不能确认通过。");
        }
    }
    else if (c.sampleSequence && !sample.sequence)
        return QStringLiteral("接收记录已变化，请重新选择。");
    return { };
}
