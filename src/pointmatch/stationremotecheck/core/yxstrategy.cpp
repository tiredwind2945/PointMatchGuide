#include "yxstrategy.h"
#include "yxcompositepolicy.h"
#include <QUuid>
#include <QSet>

namespace {
QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
QVariantList normalized(QVariantList channels) {
    for (auto& v : channels) { auto c=v.toMap(); c.remove("connected"); v=c; }
    return channels;
}
}
YxStrategy::YxStrategy(PointMatchTransport* transport, Save save, QObject* parent)
    : QObject(parent), m_transport(transport), m_save(std::move(save))
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (m_holding) {
            m_holding=false;
            if(!persist("HELD",QStringLiteral("阶段 %1 稳定保持完成。").arg(m_stage))) return;
            if(m_stage+1==stageCount()) complete("PASS",composite()?QStringLiteral("合成真值组合及最终全零输入均通过全部参与通道反馈和稳定保持检查。"):QStringLiteral("三个阶段均收到全部参与通道的正确反馈，并完成稳定保持。"));
            else { ++m_stage; dispatch(); }
        }
        else if(autoReset() && m_stage==1 && !m_request) evaluateAutoReset();
        else interrupt(QStringLiteral("阶段超时；缺报或值/品质/时标不满足，请检查后重新确认现场状态。"));
    });
    connect(transport, &PointMatchTransport::channelYxReceived, this,
        [this](int channel,quint32 ioa,bool value,quint8 quality,const QDateTime& time){receive(channel,ioa,value,quality,time);});
    connect(transport,&PointMatchTransport::interrogationYxReceived,this,
        [this](int channel,quint64 id,quint32 ioa,bool value,quint8 quality,const QDateTime& time){
            if(id && m_interrogations.value(channel)==id && !m_interrogationDone.contains(channel))receive(channel,ioa,value,quality,time,true);
        });
    connect(transport,&PointMatchTransport::interrogationFinished,this,
        [this](int channel,quint64 id,bool success,const QString& reason){
            if(!m_active || m_failedSave || m_stopping || !id || m_interrogations.value(channel)!=id || m_interrogationDone.contains(channel))return;
            m_interrogationDone.insert(channel);
            if(!persist("WAITING",QStringLiteral("通道 %1 总召 %2 结束：%3 %4").arg(channel+1).arg(id).arg(success?QStringLiteral("成功"):QStringLiteral("失败"),reason)))return;
            if(!success || !m_samples.contains(channel)){interrupt(QStringLiteral("总召失败或未返回目标合成点；停止验收。"));return;}
            evaluate();
        });
    if (!transport->hasChannelSamples())
        connect(transport, &PointMatchTransport::yxReceived, this,
                [this](quint32 ioa,bool value,quint8 quality,const QDateTime& time){receive(0,ioa,value,quality,time);});
    connect(transport, &PointMatchTransport::channelStateChanged, this, [this] {
        if (m_active && !m_failedSave && !ready()) interrupt(QStringLiteral("参与通道或目标 IED 断线。"));
    });
    connect(transport, &PointMatchTransport::updateFinished, this,
        [this](quint64 id, PointMatchTransport::UpdateResult result) {
            if (!m_active || id!=m_request) return;
            m_request=0;
            if(autoReset() && m_stage==2) {
                auto cleanup=m_snapshot.value("cleanup").toMap();
                cleanup["status"]=result==PointMatchTransport::UpdateResult::Updated?"UPDATED":"FAILED";cleanup["settledAt"]=now();m_snapshot["cleanup"]=cleanup;
                const auto observation=m_snapshot.value("autoResetResult").toMap();
                complete(!m_stopping && result==PointMatchTransport::UpdateResult::Updated ? observation.value("status").toString():QStringLiteral("INTERRUPTED"),
                    QStringLiteral("自然复归结论已冻结；输入清理%1，不作为自然复归证据。")
                    .arg(result==PointMatchTransport::UpdateResult::Updated?QStringLiteral("成功"):QStringLiteral("失败，请现场处理")) + (m_stopping?m_stopReason:QString()));
                return;
            }
            if (m_stopping) {
                complete("INTERRUPTED",m_stopReason + (result==PointMatchTransport::UpdateResult::Updated
                    ? QStringLiteral("；在途更新已实际执行，未自动复归，请确认现场状态。") : QStringLiteral("；在途更新已结算。")));
                return;
            }
            if (result!=PointMatchTransport::UpdateResult::Updated) { complete("INTERRUPTED",QStringLiteral("MMS 更新未成功，停止策略。")); return; }
            if(composite()) {
                if(!persist("INPUT_UPDATED",QStringLiteral("组合 %1 的第 %2 个输入已实际更新成功。").arg(m_stage+1).arg(m_inputIndex+1)))return;
                const auto writes=m_compositeStages[m_stage].toMap().value("writes").toList();
                if(m_inputIndex+1<writes.size()) {++m_inputIndex;dispatchCompositeInput();return;}
                // 多输入更新不是原子操作；只从全部回执成功之后收集输出反馈。
                m_samples.clear();m_snapshot["samples"]=QVariantList{};
                interrogateComposite();return;
            }
            if(autoReset() && !inverted() && m_stage==1)m_snapshot["actionTime"]=m_snapshot.value("triggerTime");
            m_waiting=true;
            if (!persist("WAITING",QStringLiteral("MMS 更新成功，等待全部通道反馈。"))) return;
            evaluate();
        });
}
YxStrategy::~YxStrategy() { releaseInterrogations(); if(m_request) m_transport->cancelUpdate(m_request); }
QString YxStrategy::validate(const QVariantMap& basis,const QVariantList& channels,int hold,int timeout)
{
    if (basis.value("mappingId").toInt()<=0 || basis.value("ioa").toInt()<=0 || basis.value("ioa").toInt()>0xffffff
        || basis.value("reference").toString().trimmed().isEmpty() || basis.value("type").toInt()!=1
        || basis.value("reference").toString().contains(';')) return QStringLiteral("请选择一个普通遥信及其唯一 SCD/RCD 映射。");
    if(basis.contains("inverted") && basis.value("inverted").metaType().id()!=QMetaType::Bool)
        return QStringLiteral("取反标志必须为布尔值。");
    if(basis.value("inverted").toBool() && !basis.value("composite").toMap().isEmpty())
        return QStringLiteral("合成极性必须记录在合成定义中，不能叠加普通点取反标志。");
    if(!basis.value("composite").toMap().isEmpty()) {
        const auto definition=basis.value("composite").toMap();
        if(!definition.value("error").toString().isEmpty())return definition.value("error").toString();
        QString error;YxCompositePolicy::stages(definition,&error);if(!error.isEmpty())return error;
    }
    if (hold<10 || hold>300000 || timeout<10 || timeout>300000) return QStringLiteral("保持时间及超时须为 10～300000 ms。");
    QSet<int> ids;
    for(const auto& v:channels) { const auto c=v.toMap(); bool ok=false; int id=c.value("channel").toInt(&ok);
        if(!ok || id<0 || id>3 || ids.contains(id) || c.value("endpoint").toString().isEmpty()) return QStringLiteral("参与通道无效。");
        ids.insert(id);
    }
    return ids.isEmpty()?QStringLiteral("请启用至少一个 104 通道。"):QString();
}
bool YxStrategy::ready() const
{
    const auto basis=m_snapshot.value("basis").toMap();
    if(!m_transport->is104Connected() || !m_transport->is61850ServerRunning() || !m_transport->hasRequiredReportReceivers()) return false;
    if(composite()) {
        for(const auto& v:basis.value("composite").toMap().value("inputs").toList())
            if(!m_transport->is61850PointReady(v.toMap().value("reference").toString(),1))return false;
    } else if(!m_transport->is61850PointReady(basis.value("reference").toString(),1)) return false;
    const auto live=m_transport->acceptanceChannels();
    for(const auto& v:live) if(!v.toMap().value("connected").toBool()) return false;
    return normalized(live)==m_snapshot.value("channels").toList();
}
bool YxStrategy::start(const QVariantMap& basis,const QVariantList& channels,int hold,int timeout,
                       const QString& operatorName,const QVariantMap& previous,const QVariantMap& autoResetSettings)
{
    if(m_active) return false;
    m_message=validate(basis,channels,hold,timeout);
    if(!autoResetSettings.isEmpty() && m_message.isEmpty())
        m_message=YxAutoResetPolicy::validate(autoResetSettings.value("delayMs").toInt(),autoResetSettings.value("toleranceMs").toInt(),
            autoResetSettings.value("skewMs").toInt(),hold,timeout);
    if(!basis.value("composite").toMap().isEmpty() && !autoResetSettings.isEmpty())m_message=QStringLiteral("合成逻辑与延时自动复归策略不能混用。");
    if(operatorName.trimmed().isEmpty()) m_message=QStringLiteral("操作员不能为空。");
    if(!previous.isEmpty() && (previous.value("state")=="PASS" || previous.value("basis").toMap()!=basis
        || previous.value("channels").toList()!=normalized(channels) || previous.value("holdMs").toInt()!=hold
        || previous.value("timeoutMs").toInt()!=timeout || previous.value("autoReset").toMap()!=autoResetSettings)) m_message=QStringLiteral("已完成或验收依据/通道/参数变化，不能继验。");
    if(!m_message.isEmpty()) {emit changed();return false;}
    m_compositeStages.clear();
    if(!basis.value("composite").toMap().isEmpty())m_compositeStages=YxCompositePolicy::stages(basis.value("composite").toMap(),nullptr);
    m_snapshot=previous;
    if(previous.isEmpty()) m_snapshot={{"runId",QUuid::createUuid().toString(QUuid::WithoutBraces)}, {"revision",0},
        {"basis",basis},{"channels",normalized(channels)},{"holdMs",hold},{"timeoutMs",timeout},{"history",QVariantList{}}};
    m_snapshot["autoReset"]=autoResetSettings;
    m_snapshot.remove("autoResetResult");m_snapshot.remove("cleanup");
    if(!ready()) {m_message=QStringLiteral("全部 104 通道和目标 IED 必须就绪。");emit changed();return false;}
    m_snapshot["operator"]=operatorName;
    m_stage=0; m_sampleCount=0; m_samples.clear(); m_snapshot["samples"]=QVariantList{}; m_snapshot["stage"]=0; m_snapshot["actionTime"]=QString(); m_snapshot["resetTime"]=QString();
    m_active=true; m_failedSave=false; m_stopping=false; m_request=0; m_waiting=false; m_holding=false;
    if(!persist("READY", previous.isEmpty()?(composite()?QStringLiteral("开始合成逻辑真值组合验收；最后全零输入单独验证。"):autoReset()?QStringLiteral("开始延时自动复归验收；自然复归结论保存后单独清理 MMS 输入。"):(inverted()?QStringLiteral("开始取反遥信：MMS 输入 0→1→0，104 输出 1→0→1。"):QStringLiteral("开始普通遥信 0→1→0 策略。")))
                :QStringLiteral("操作员确认现场状态后继验；清空阶段样本，从初始 0 重新执行所选策略。"))) return true;
    dispatch(); return true;
}
bool YxStrategy::persist(const QString& state,const QString& note)
{
    m_snapshot["state"]=state; m_snapshot["stage"]=m_stage; m_snapshot["updatedAt"]=now();
    m_snapshot["revision"]=m_snapshot.value("revision").toInt()+1;
    auto history=m_snapshot.value("history").toList();
    history.append(QVariantMap{{"time",now()},{"stage",m_stage},{"state",state},{"note",note},{"operator",m_snapshot.value("operator")}});
    m_snapshot["history"]=history;
    m_message=note;
    const auto error=m_save(m_snapshot);
    if(!error.isEmpty()) {m_failedSave=true;releaseInterrogations();m_timer.stop();m_message=error+QStringLiteral("；已停止派发，请重试保存。");}
    emit changed(); return !m_failedSave;
}
void YxStrategy::dispatch()
{
    if(!m_active || m_failedSave || m_stopping) return;
    if(!ready()) {interrupt(QStringLiteral("发送前链路未就绪。"));return;}
    m_samples.clear(); m_snapshot["samples"]=QVariantList{}; m_waiting=false;
    if(composite()){m_inputIndex=0;dispatchCompositeInput();return;}
    const bool value=m_stage==1;
    m_snapshot["triggerTime"]=now();
    if(autoReset() && m_stage==1) {
        m_phaseClock.start();const auto settings=m_snapshot.value("autoReset").toMap();
        m_autoResetPolicy.begin(m_snapshot.value("channels").toList(),QDateTime::fromString(m_snapshot.value("triggerTime").toString(),Qt::ISODateWithMs),
            settings.value("delayMs").toInt(),settings.value("toleranceMs").toInt(),settings.value("skewMs").toInt(),
            m_snapshot.value("holdMs").toInt(),m_snapshot.value("timeoutMs").toInt(),!inverted());
    }
    if(autoReset() && m_stage==2) m_snapshot["cleanup"]=QVariantMap{{"status","PLANNED"},{"requestedAt",now()}};
    if(!persist(autoReset() && m_stage==2?"CLEANUP_DISPATCHING":"DISPATCHING",QStringLiteral("阶段 %1：请求 MMS 输入 %2，预期 104 输出 %3（此记录不代表已执行）。").arg(m_stage).arg(value?1:0).arg(expectedValue()?1:0))) return;
    m_timer.start(m_snapshot.value("timeoutMs").toInt());
    m_request=m_transport->requestUpdate(m_snapshot.value("basis").toMap().value("reference").toString(),1,value,QDateTime::currentDateTimeUtc());
    if(!m_request) {
        if(autoReset() && m_stage==2) m_snapshot["cleanup"]=QVariantMap{{"status","NOT_SUBMITTED"},{"settledAt",now()}};
        complete("INTERRUPTED",QStringLiteral("MMS 请求未提交；如处于清理阶段，自然复归结论保留，输入须现场处理。"));
    }
}
bool YxStrategy::expectedValue() const
{
    return composite()?m_compositeStages[m_stage].toMap().value("expected").toBool():((m_stage==1)!=inverted());
}
void YxStrategy::dispatchCompositeInput()
{
    if(!m_active || m_failedSave || m_stopping)return;
    if(!ready()){interrupt(QStringLiteral("合成参与输入或通道未就绪。"));return;}
    const auto stage=m_compositeStages[m_stage].toMap();const auto input=stage.value("writes").toList()[m_inputIndex].toMap();
    m_snapshot["triggerTime"]=now();m_snapshot["inputIndex"]=m_inputIndex;m_snapshot["inputValues"]=stage.value("values");m_snapshot["expected"]=stage.value("expected");m_snapshot["formulaValue"]=stage.value("formulaValue");
    QStringList values;for(const auto& v:stage.value("values").toList())values<<QString::number(v.toBool()?1:0);
    if(!persist("DISPATCHING",QStringLiteral("合成组合 %1/%2 输入=[%3] 期望输出=%4（公式原值=%7）；请求 %5=%6（未代表执行）。")
        .arg(m_stage+1).arg(stageCount()).arg(values.join(',' )).arg(expectedValue()?1:0).arg(input.value("reference").toString()).arg(input.value("value").toBool()?1:0).arg(stage.value("formulaValue").toBool()?1:0)))return;
    m_timer.start(m_snapshot.value("timeoutMs").toInt());
    m_request=m_transport->requestUpdate(input.value("reference").toString(),1,input.value("value"),QDateTime::currentDateTimeUtc());
    if(!m_request)complete("INTERRUPTED",QStringLiteral("合成输入请求未提交；停止，保留已执行输入，须确认现场状态。"));
}
void YxStrategy::receive(int channel,quint32 ioa,bool value,quint8 quality,const QDateTime& time,bool interrogated)
{
    if(!m_active || m_failedSave || m_stopping || (!m_request && !m_waiting && !m_holding)
        || ioa!=m_snapshot.value("basis").toMap().value("ioa").toUInt()) return;
    if(composite() && ((!m_waiting && !m_holding) || (m_waiting && !interrogated && !m_samples.contains(channel))))return;
    if(autoReset() && m_stage==2)return; // 清理后的 104 值永不回填自然复归证据。
    bool included=false;
    for(const auto& v:m_snapshot.value("channels").toList()) included |= v.toMap().value("channel").toInt()==channel;
    if(!included) return;
    const auto previous=m_samples.value(channel);
    m_samples[channel]={{"channel",channel},{"value",value},{"quality",int(quality)},
        {"source",interrogated?"GI":"EVENT"},{"requestId",QString::number(interrogated?m_interrogations.value(channel):0)},
        {"protocolTime",time.isValid()?time.toUTC().toString(Qt::ISODateWithMs):QStringLiteral("无协议时标")},{"receivedAt",now()}};
    if(autoReset() && m_stage==1) {
        m_samples[channel]["elapsedMs"]=m_phaseClock.elapsed();
        m_autoResetPolicy.receive(m_samples[channel]);
    }
    auto history=m_snapshot.value("history").toList();
    history.append(QVariantMap{{"time",now()},{"stage",m_stage},{"state",m_holding?"HOLD_SAMPLE":"SAMPLE"},
        {"note",autoReset() && m_stage==1?QStringLiteral("观察自然动作/复归，MMS 输入保持 1"):QStringLiteral("阶段期望 %1；反馈值/品质见下行").arg(expectedValue()?1:0)},
        {"samples",QVariantList{m_samples.value(channel)}}});
    m_snapshot["history"]=history;
    if((interrogated || (composite() && m_waiting)) && (value!=expectedValue() || quality!=0)) {
        interrupt(QStringLiteral("总召目标点值或品质异常，停止当前组合验收。"));return;
    }
    if(++m_sampleCount>2048) {interrupt(QStringLiteral("单点反馈超过 2048 条，停止并保留证据。"));return;}
    if(m_holding) {
        const auto sent=QDateTime::fromString(m_snapshot.value("triggerTime").toString(),Qt::ISODateWithMs);
        const auto priorTime=QDateTime::fromString(previous.value("protocolTime").toString(),Qt::ISODateWithMs);
        // 反馈等待预算与保持预算分开；保持期间重复上送不重启计时。
        const qint64 window=qint64(m_snapshot.value("timeoutMs").toInt())+m_snapshot.value("holdMs").toInt();
        const bool validTime=!time.isValid() || (time>=sent && sent.msecsTo(time)<=window
            && (!priorTime.isValid() || time>=priorTime));
        if(value!=expectedValue() || quality!=0 || !validTime) {
            interrupt(QStringLiteral("阶段 %1 保持期间通道 %2 值、品质或时标异常；停止策略，未自动复归，请确认现场状态。")
                .arg(m_stage).arg(channel+1));
        } else persist("HOLDING",QStringLiteral("阶段 %1 保持期间收到通道 %2 的正确反馈。").arg(m_stage).arg(channel+1));
        return;
    }
    // 等待 MMS 回执时先缓冲反馈；回执失败不能产生通过结论。
    if(m_waiting && persist("WAITING",QStringLiteral("收到通道 %1 的本阶段反馈。").arg(channel+1))) evaluate();
}
void YxStrategy::evaluate()
{
    if(!m_waiting || m_failedSave || m_stopping) return;
    if(autoReset() && m_stage==1){evaluateAutoReset();return;}
    if(composite() && m_interrogationDone.size()!=m_interrogations.size())return;
    QVariantList samples; bool good=true;
    const auto sent=QDateTime::fromString(m_snapshot.value("triggerTime").toString(),Qt::ISODateWithMs);
    for(const auto& v:m_snapshot.value("channels").toList()) {
        const int id=v.toMap().value("channel").toInt();
        if(!m_samples.contains(id)) {good=false;continue;}
        const auto sample=m_samples.value(id); samples.append(sample);
        const auto ts=QDateTime::fromString(sample.value("protocolTime").toString(),Qt::ISODateWithMs);
        good &= sample.value("value").toBool()==expectedValue() && sample.value("quality").toInt()==0
            && (sample.value("source")=="GI" || !ts.isValid() || (ts>=sent && sent.msecsTo(ts)<=m_snapshot.value("timeoutMs").toInt()));
    }
    m_snapshot["samples"]=samples;
    if(!good) return;
    m_timer.stop(); m_waiting=false;releaseInterrogations();
    if(!composite() && !inverted() && m_stage==1) m_snapshot["actionTime"]=m_snapshot.value("triggerTime");
    if(!composite() && !inverted() && m_stage==2) m_snapshot["resetTime"]=m_snapshot.value("triggerTime");
    // 每一步独立冻结证据；下一步不能沿用上一步同值样本。
    auto history=m_snapshot.value("history").toList();
    history.append(QVariantMap{{"time",now()},{"stage",m_stage},{"state","FEEDBACK"},{"samples",samples}});
    m_snapshot["history"]=history;
    if(!persist("HOLDING",QStringLiteral("阶段 %1 反馈到齐，开始稳定保持 %2 ms。").arg(m_stage).arg(m_snapshot.value("holdMs").toInt()))) return;
    m_holding=true; m_timer.start(m_snapshot.value("holdMs").toInt());
}
void YxStrategy::evaluateAutoReset()
{
    if(!m_waiting || m_failedSave || m_stopping)return;
    const auto result=m_autoResetPolicy.assess(m_phaseClock.elapsed());
    m_snapshot["autoResetResult"]=result;
    if(result.value("status")=="PENDING") {
        m_timer.start(int(qMax(qint64(1),result.value("nextWakeupMs").toLongLong()-m_phaseClock.elapsed())));
        return;
    }
    m_timer.stop();m_waiting=false;
    // 先冻结自然复归结论，随后置零只是输入清理，不能补齐缺失反馈。
    QString summary=result.value("reason").toString();
    for(const auto& v:result.value("channels").toList()) {
        const auto row=v.toMap();
        if(row.contains("durationMs"))summary+=QStringLiteral("\n通道 %1 自然复归持续 %2 ms，偏差 %3 ms，计时 %4")
            .arg(row.value("channel").toInt()+1).arg(row.value("durationMs").toString(),row.value("deviationMs").toString(),row.value("timingBasis").toString());
    }
    if(!persist("OBSERVED",summary))return;
    m_stage=2;dispatch();
}
void YxStrategy::interrupt(const QString& reason)
{
    if(!m_active || m_failedSave || m_stopping) return;
    releaseInterrogations();m_timer.stop(); m_stopping=true; m_stopReason=reason;
    if(m_request) {m_message=reason+QStringLiteral(" 正在等待在途 MMS 请求结算。");m_transport->cancelUpdate(m_request);emit changed();}
    else complete("INTERRUPTED",reason);
}
void YxStrategy::complete(const QString& state,const QString& note)
{
    m_timer.stop(); m_waiting=false; m_holding=false;
    if(autoReset() && m_stage==1 && (m_snapshot.value("autoResetResult").toMap().isEmpty()
        || m_snapshot.value("autoResetResult").toMap().value("status")=="PENDING")) {
        auto result=m_autoResetPolicy.assess(m_phaseClock.elapsed());
        if(state=="INTERRUPTED"){result["status"]="INTERRUPTED";result["reason"]=note;}
        m_snapshot["autoResetResult"]=result;
    }
    QVariantList samples;for(const auto& s:m_samples)samples.append(s);m_snapshot["samples"]=samples;
    if(!persist(state,note)) return;
    m_active=false;emit changed();emit finished();
}
void YxStrategy::stop() {interrupt(QStringLiteral("操作员停止；未自动复归，请确认现场状态。"));}
void YxStrategy::retrySave()
{
    if(!m_active || !m_failedSave) return;
    const auto error=m_save(m_snapshot);
    if(!error.isEmpty()) {m_message=error;emit changed();return;}
    m_failedSave=false;
    // 持久化恢复只收口，不自动继续之前可能已执行的协议操作。
    complete("INTERRUPTED",QStringLiteral("保存已恢复；请确认现场状态后重新继验。"));
}

void YxStrategy::releaseInterrogations()
{
    for(auto it=m_interrogations.cbegin();it!=m_interrogations.cend();++it)m_transport->releaseInterrogation(it.key(),it.value());
    m_interrogations.clear();m_interrogationDone.clear();
}
void YxStrategy::interrogateComposite()
{
    releaseInterrogations();m_waiting=true;
    if(!persist("WAITING",QStringLiteral("输入更新完成，逐通道请求总召核验当前组合。")))return;
    m_timer.start(m_snapshot.value("timeoutMs").toInt());
    for(const auto& v:m_snapshot.value("channels").toList()) {
        const int channel=v.toMap().value("channel").toInt();
        const auto id=m_transport->requestInterrogation(channel);
        if(!id){interrupt(QStringLiteral("通道 %1 总召未提交：忙碌或不可用。").arg(channel+1));return;}
        m_interrogations.insert(channel,id);
        if(!persist("WAITING",QStringLiteral("通道 %1 总召请求 %2 已提交；等待目标点和成功终态。").arg(channel+1).arg(id)))return;
    }
}
