#include "preacceptancepolicy.h"
#include "projectdata/pointtypes.h"
#include <QSet>
#include <QJsonArray>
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
    int resumeSequence = 0;
    for (const auto& e : events)
        if (e.kind == "LIFECYCLE" && e.value == "RESUME") resumeSequence = qMax(resumeSequence, e.sequence);
    if (c.sampleSequence > 0 && c.sampleSequence <= resumeSequence)
        return QStringLiteral("继验后必须重新接收样本或执行命令，不能引用中断前记录。");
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
        const auto comparison = compare(run, events, c.type, c.ioa, c.sampleSequence);
        if (!comparison.consistent) return comparison.issue;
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

QVariantList PreAcceptancePolicy::channels(const PreAcceptanceRun& run)
{
    return run.channels.isEmpty()
        ? QVariantList{QVariantMap{{"channel", run.channel}, {"endpoint", run.endpoint}}}
        : run.channels;
}
QString PreAcceptancePolicy::validateResume(const PreAcceptanceRun& frozen, const PreAcceptanceRun& current)
{
    if (frozen.state != "INTERRUPTED" && frozen.state != "INCOMPLETE" && frozen.state != "RUNNING")
        return QStringLiteral("只能继续未完成或中断的批次。");
    if (QJsonArray::fromVariantList(frozen.files) != QJsonArray::fromVariantList(current.files) || frozen.points.size() != current.points.size())
        return QStringLiteral("工程文件版本或点表已变化，请新建批次。");
    QHash<int, MasterPointRecord> points;
    for (const auto& p : current.points) points[p.id] = p;
    for (const auto& p : frozen.points) {
        const auto q = points.value(p.id);
        if (!points.contains(p.id) || p.pointType != q.pointType || p.ioa != q.ioa
            || p.masterPointNo != q.masterPointNo || p.name != q.name || p.ratio != q.ratio
            || p.description != q.description || p.asdu != q.asdu || p.remark != q.remark
            || p.bayId != q.bayId || p.bayName != q.bayName)
            return QStringLiteral("工程点表已变化，请新建批次。");
    }
    if (frozen.channel != current.channel || channels(frozen) != channels(current)
        || frozen.comparisonWindowMs != current.comparisonWindowMs || frozen.ycTolerancePct != current.ycTolerancePct)
        return QStringLiteral("参与通道、控制通道或比对参数已变化，请恢复原配置或新建批次。");
    return validateRun(current);
}
QString PreAcceptancePolicy::validateRun(const PreAcceptanceRun& run)
{
    if (run.comparisonWindowMs < 10 || run.comparisonWindowMs > 300000
        || !std::isfinite(run.ycTolerancePct) || run.ycTolerancePct < 0 || run.ycTolerancePct > 10)
        return QStringLiteral("比对时间窗或遥测容差无效。");
    QSet<int> ids;
    for (const auto& v : channels(run)) {
        const auto c = v.toMap();
        bool ok = false;
        const int id = c.value("channel").toInt(&ok);
        if (!ok || id < 0 || id > 3 || ids.contains(id) || c.value("endpoint").toString().trimmed().isEmpty())
            return QStringLiteral("参与通道编号、地址无效或重复。");
        ids.insert(id);
    }
    if (!ids.contains(run.channel)) return QStringLiteral("控制通道必须属于参与验收通道。");
    return {};
}
QString PreAcceptancePolicy::validateEvent(const PreAcceptanceRun& run, const PreAcceptanceEvent& e)
{
    bool included = false;
    for (const auto& v : channels(run))
        included |= v.toMap().value("channel").toInt() == e.channel;
    if (e.kind != "RECEIVE" && e.kind != "COMMAND") return QStringLiteral("外部请求不能写入生命周期事件。");
    if (!included || (e.kind == "COMMAND" && e.channel != run.channel))
        return QStringLiteral("事件不属于批次参与通道或指定控制通道。");
    if (e.sequence <= 0 || !e.receivedAt.isValid()
        || (e.kind == "RECEIVE" && e.type != 1 && e.type != 2)
        || (e.kind == "COMMAND" && e.type != 3 && e.type != 4))
        return QStringLiteral("事件类型或记录时间无效。");
    return {};
}
PreAcceptanceComparison PreAcceptancePolicy::compare(const PreAcceptanceRun& run,
    const QVector<PreAcceptanceEvent>& events, int type, quint32 ioa, int cutoff)
{
    PreAcceptanceComparison result;
    QMap<int, PreAcceptanceEvent> latest;
    int resumeSequence = 0;
    for (const auto& e : events)
        if (e.kind == "LIFECYCLE" && e.value == "RESUME" && e.sequence <= cutoff)
            resumeSequence = qMax(resumeSequence, e.sequence);
    for (const auto& e : events) {
        if (e.type != type || e.ioa != ioa || e.sequence > cutoff || e.sequence <= resumeSequence
            || e.kind != (type <= 2 ? "RECEIVE" : "COMMAND")) continue;
        if (e.sequence > latest.value(e.channel).sequence) latest[e.channel] = e;
    }
    QStringList issues;
    for (const auto& v : channels(run)) {
        const int id = v.toMap().value("channel").toInt();
        if (type > 2 && id != run.channel) continue;
        if (!latest.contains(id)) {
            issues << QStringLiteral("通道 %1 缺报").arg(id + 1);
            continue;
        }
        const auto e = latest.value(id);
        result.samples.append(e);
        if (!e.receivedAt.isValid()) issues << QStringLiteral("通道 %1 接收时间无效").arg(id+1);
        if (!e.success || (type <= 2 && e.quality))
            issues << QStringLiteral("通道 %1 品质/回执异常").arg(id + 1);
        bool ok = false;
        const double value = e.value.toDouble(&ok);
        if (type <= 2 && (!ok || !std::isfinite(value) || (type == 1 && value != 0 && value != 1)))
            issues << QStringLiteral("通道 %1 值无效").arg(id + 1);
    }
    if (issues.isEmpty() && type <= 2 && result.samples.size() > 1) {
        double lo = result.samples[0].value.toDouble(), hi = lo;
        qint64 rxLo = result.samples[0].receivedAt.toMSecsSinceEpoch(), rxHi = rxLo;
        qint64 tsLo = 0, tsHi = 0;
        bool firstTime = true, allTimestamped = true;
        for (const auto& e : result.samples) {
            lo = qMin(lo, e.value.toDouble()); hi = qMax(hi, e.value.toDouble());
            rxLo = qMin(rxLo, e.receivedAt.toMSecsSinceEpoch());
            rxHi = qMax(rxHi, e.receivedAt.toMSecsSinceEpoch());
            allTimestamped &= e.protocolTime.isValid();
            if (e.protocolTime.isValid()) {
                const auto ts = e.protocolTime.toMSecsSinceEpoch();
                tsLo = firstTime ? ts : qMin(tsLo, ts); tsHi = firstTime ? ts : qMax(tsHi, ts);
                firstTime = false;
            }
        }
        const double tolerance = type == 1 ? 0 : run.ycTolerancePct / 100.0 * qMax(1.0, qMax(std::abs(lo), std::abs(hi)));
        if (hi - lo > tolerance) issues << QStringLiteral("多通道值不一致");
        if (rxHi - rxLo > run.comparisonWindowMs) issues << QStringLiteral("接收时间超窗，请重新同步发点");
        if (allTimestamped && tsHi - tsLo > run.comparisonWindowMs) issues << QStringLiteral("协议时标超差");
    }
    result.issue = issues.join(QStringLiteral("；"));
    result.consistent = issues.isEmpty() && !result.samples.isEmpty();
    return result;
}
QString PreAcceptancePolicy::describe(const PreAcceptanceRun& run, const PreAcceptanceComparison& c)
{
    QStringList rows;
    for (const auto& v : channels(run)) {
        const auto channel = v.toMap();
        const int id = channel.value("channel").toInt();
        for (const auto& e : c.samples) if (e.channel == id)
            rows << QStringLiteral("通道 %1 [%2] 值=%3 品质=0x%4 协议=%5 接收=%6")
                .arg(id + 1).arg(channel.value("endpoint").toString(), e.value,
                    QString::number(e.quality,16), e.protocolTime.isValid() ? e.protocolTime.toString(Qt::ISODateWithMs) : QStringLiteral("无时标"),
                    e.receivedAt.toString(Qt::ISODateWithMs));
    }
    if (!c.issue.isEmpty()) rows << c.issue;
    return rows.join(QStringLiteral("\n"));
}
