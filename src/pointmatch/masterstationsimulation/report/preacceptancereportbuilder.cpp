#include "preacceptancereportbuilder.h"
#include "pointmatch/masterstationsimulation/core/preacceptancepolicy.h"
#include "projectdata/pointtypes.h"
#include <QHash>
ReportData PreAcceptanceReportBuilder::build(const QString& name, const PreAcceptanceRun& run,
    const QVector<PreAcceptanceEvent>& events, const QVector<PreAcceptanceConfirmation>& confirmations)
{
    ReportData d;
    d.mode = "master_station_simulation";
    d.projectName = name;
    d.title = QStringLiteral("厂站侧模拟主站人工预验收报告（非外部调度主站正式验收）");
    d.generatedTime = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    d.runState = run.state;
    d.runStartTime = run.startedAt.toString(Qt::ISODateWithMs);
    d.runFinishTime = run.finishedAt.toString(Qt::ISODateWithMs);
    d.contextNotes = { QStringLiteral("批次 %1 · 104 通道 %2 · %3 · 操作员 %4")
                           .arg(run.id)
                           .arg(run.channel + 1)
                           .arg(run.endpoint, run.operatorName),
        QStringLiteral("结果由现场人员确认；接收、执行回执不自动形成通过结论。") };
    d.contextNotes.append(QStringLiteral("多通道比对：时间窗 %1 ms；遥测容差 %2% × max(1, 各通道绝对值最大值)；无协议时标时仅比较接收时间。").arg(run.comparisonWindowMs).arg(run.ycTolerancePct));
    for (const auto& v : PreAcceptancePolicy::channels(run)) {
        const auto channel=v.toMap();
        d.contextNotes.append(QStringLiteral("参与通道 %1：%2").arg(channel.value("channel").toInt()+1).arg(channel.value("endpoint").toString()));
    }
    d.contextNotes.append(run.validationSummary);
    for (const auto& v : run.files)
    {
        const auto f = v.toMap();
        d.contextNotes.append(QStringLiteral("%1 · %2 · 版本 %3 · MD5 %4")
                .arg(f.value("file_type").toInt() == 4 ? QStringLiteral("主站点表")
                                                       : QStringLiteral("可选 RCD"),
                    f.value("file_name").toString(), f.value("version").toString(),
                    f.value("md5").toString()));
    }
    QVector<PreAcceptanceEvent> lifecycle;
    QHash<int, PreAcceptanceEvent> bySequence;
    QHash<quint64, QVector<PreAcceptanceEvent>> byPoint;
    QHash<quint64, PreAcceptanceEvent> latest;
    QHash<quint64, PreAcceptanceConfirmation> verdicts;
    for (const auto& e : events)
    {
        if (e.kind == "LIFECYCLE") lifecycle.append(e);
        bySequence[e.sequence] = e;
        byPoint[PreAcceptancePolicy::key(e.type,e.ioa)].append(e);
        latest[PreAcceptancePolicy::key(e.type, e.ioa)] = e;
        const bool isLifecycle = e.kind == "LIFECYCLE";
        d.auditRows.append({ QString::number(e.sequence), isLifecycle ? QStringLiteral("批次") : pointTypeName(e.type), isLifecycle ? QStringLiteral("—") : QString::number(e.ioa),
            e.kind, e.value, QString::number(e.quality), e.success ? "成功" : "失败或未确认",
            e.protocolTime.isValid() ? e.protocolTime.toString(Qt::ISODateWithMs)
                                     : QStringLiteral("无协议时标"),
            e.receivedAt.toString(Qt::ISODateWithMs), e.note, isLifecycle ? QStringLiteral("—") : QString::number(e.channel + 1) });
    }
    d.auditHeaders
        = { "序号", "类型", "IOA", "来源", "值", "品质", "回执", "协议时标", "本机记录时间", "说明", "通道" };
    for (const auto& c : confirmations)
        verdicts[PreAcceptancePolicy::key(c.type, c.ioa)] = c;
    QVector<ReportTypeStat> stats;
    for (int t = 1; t <= 4; ++t)
    {
        ReportTypeStat s;
        s.type = pointTypeName(t);
        stats.append(s);
    }
    for (const auto& p : run.points)
    {
        const auto key = PreAcceptancePolicy::key(p.pointType, p.ioa);
        const auto c = verdicts.value(key);
        const auto e = c.sampleSequence ? bySequence.value(c.sampleSequence) : latest.value(key);
        ReportRow r;
        r.name = p.name;
        r.ioa = p.ioa;
        r.pointNumber = QString::number(p.masterPointNo);
        r.type = pointTypeName(p.pointType);
        r.status = c.status.isEmpty() ? QStringLiteral("UNTESTED") : c.status;
        r.recv = e.value;
        r.quality = e.sequence ? QStringLiteral("0x%1").arg(e.quality, 2, 16, QLatin1Char('0'))
                               : QStringLiteral("—");
        r.testTime = e.protocolTime.isValid() ? e.protocolTime.toString(Qt::ISODateWithMs)
            : e.sequence                      ? QStringLiteral("无协议时标")
                                              : QString();
        r.acceptorName = c.operatorName;
        r.acceptanceTime = c.acceptedAt.toString(Qt::ISODateWithMs);
        r.reason = c.note;
        if (r.reason.isEmpty())
            r.reason = e.note;
        if (p.pointType == 2 && e.sequence)
        {
            bool ok = false;
            const double value = e.value.toDouble(&ok);
            if (ok)
                r.converted = QString::number(value * p.ratio, 'g', 12);
        }
        // 确认引用的序号也是多通道证据截止线，后续变化不重写已确认报告。
        const int cutoff = c.sampleSequence ? c.sampleSequence : e.sequence;
        const auto pointEvents=byPoint.value(key) + lifecycle;
        const auto comparison=PreAcceptancePolicy::compare(run,pointEvents,p.pointType,p.ioa,cutoff);
        r.channelResults=PreAcceptancePolicy::describe(run,comparison);
        if (p.pointType == 2) {
            QStringList values;
            for (const auto& v : PreAcceptancePolicy::channels(run)) {
                const int channel = v.toMap().value("channel").toInt();
                QString value = QStringLiteral("未收到");
                for (const auto& sample : comparison.samples)
                    if (sample.channel == channel) { value = sample.value; break; }
                values << QStringLiteral("通道 %1：%2").arg(channel + 1).arg(value);
            }
            r.channelValues = values.join('\n');
        }
        int resumeSequence = 0;
        for (const auto& event : lifecycle)
            if (event.value == "RESUME" && event.sequence <= cutoff) resumeSequence = qMax(resumeSequence, event.sequence);
        if (p.pointType == 1) {
            QStringList actions, resets;
            for (const auto& v : PreAcceptancePolicy::channels(run)) {
                const int channel=v.toMap().value("channel").toInt();
                PreAcceptanceEvent action, reset;
                for (const auto& event : pointEvents) {
                    if (event.channel!=channel || event.type!=1 || event.ioa!=quint32(p.ioa)
                        || event.sequence>cutoff || event.sequence<=resumeSequence || event.kind!="RECEIVE") continue;
                    if (event.value=="1" && event.sequence>action.sequence) action=event;
                    if (event.value=="0" && event.sequence>reset.sequence) reset=event;
                }
                auto time=[](const PreAcceptanceEvent& event) {
                    return !event.sequence ? QStringLiteral("未收到") : event.protocolTime.isValid()
                        ? event.protocolTime.toString(Qt::ISODateWithMs) : QStringLiteral("无协议时标");
                };
                actions << QStringLiteral("通道 %1：%2").arg(channel+1).arg(time(action));
                resets << QStringLiteral("通道 %1：%2").arg(channel+1).arg(time(reset));
            }
            r.actionTime=actions.join("；"); r.resetTime=resets.join("；");
        }
        r.ref = QStringLiteral("主站点号 %1").arg(p.masterPointNo);
        d.rows.append(r);
        auto& s = stats[p.pointType - 1];
        ++s.total;
        s.executed += r.status == "PASS" || r.status == "FAIL";
        s.pass += r.status == "PASS";
        s.fail += r.status == "FAIL";
    }
    for (auto& s : stats)
    {
        s.unexecuted = s.total - s.executed;
        s.rate = s.executed ? 100.0 * s.pass / s.executed : 0;
        d.total += s.total;
        d.executed += s.executed;
        d.pass += s.pass;
        d.fail += s.fail;
        d.unexecuted += s.unexecuted;
    }
    d.rate = d.executed ? 100.0 * d.pass / d.executed : 0;
    d.typeStats = stats;
    return d;
}

QString PreAcceptanceReportBuilder::selectReportType(ReportData& data, int scope)
{
    if (scope < 0 || scope > 2) return QStringLiteral("报告范围无效。");
    if (scope == 0) return {};
    const QString type = scope == 1 ? QStringLiteral("遥信") : QStringLiteral("遥测");
    QVector<ReportRow> rows;
    for (const auto& row : data.rows) if (row.type == type) rows.append(row);
    if (rows.isEmpty()) return QStringLiteral("本批次没有可导出的%1点。").arg(type);
    data.rows = rows;
    QVector<ReportTypeStat> stats;
    for (const auto& stat : data.typeStats) if (stat.type == type) stats.append(stat);
    data.typeStats = stats;
    data.total = rows.size(); data.executed = 0; data.pass = 0; data.fail = 0;
    for (const auto& row : rows) {
        if (row.status == QLatin1String("PASS")) { ++data.executed; ++data.pass; }
        else if (row.status == QLatin1String("FAIL")) { ++data.executed; ++data.fail; }
    }
    data.unexecuted = data.total - data.executed;
    data.rate = data.executed ? 100.0 * data.pass / data.executed : 0;
    data.title = QStringLiteral("厂站侧%1人工预验收报告（非外部调度主站正式验收）").arg(type);
    data.contextNotes.append(QStringLiteral("报告明细及统计仅含%1；接收与命令审计保留完整批次。").arg(type));
    return {};
}
