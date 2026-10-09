#include "yxautoresetpolicy.h"
#include <limits>

namespace {
QDateTime sourceTime(const QVariantMap& sample)
{ return QDateTime::fromString(sample.value("protocolTime").toString(), Qt::ISODateWithMs); }
}
QString YxAutoResetPolicy::validate(int delay, int tolerance, int skew, int hold, int timeout)
{
    if(delay<10 || delay>300000 || tolerance<0 || tolerance>=delay || skew<0 || skew>300000
        || hold<10 || hold>300000 || timeout<10 || timeout>300000
        || qint64(delay)+tolerance+hold>timeout)
        return QStringLiteral("复归延时须为 10～300000 ms，允许偏差须小于延时，通道时差须为 0～300000 ms；超时须覆盖延时、偏差及稳定保持时间。");
    return {};
}
void YxAutoResetPolicy::begin(const QVariantList& channels,const QDateTime& trigger,
                            int delay,int tolerance,int skew,int hold,int timeout,bool actionValue)
{
    m_actionValue=actionValue;
    m_channels=channels;m_trigger=trigger;m_delay=delay;m_tolerance=tolerance;m_skew=skew;m_hold=hold;m_timeout=timeout;
    m_actions.clear();m_resets.clear();m_error.clear();
}
void YxAutoResetPolicy::receive(const QVariantMap& sample)
{
    if(!m_error.isEmpty())return;
    const int id=sample.value("channel").toInt();bool included=false;
    for(const auto& v:m_channels)included |= v.toMap().value("channel").toInt()==id;
    if(!included)return;
    const auto ts=sourceTime(sample);
    if(sample.value("quality").toInt()!=0) {m_error=QStringLiteral("通道 %1 品质异常。").arg(id+1);return;}
    if(sample.value("elapsedMs").toLongLong()<0 || sample.value("elapsedMs").toLongLong()>m_timeout
        || (ts.isValid() && (ts<m_trigger || m_trigger.msecsTo(ts)>m_timeout))) {
        m_error=QStringLiteral("通道 %1 时标过期、逆序或超出观察窗口。").arg(id+1);return;
    }
    if(sample.value("value").toBool()==m_actionValue) {
        if(m_resets.contains(id))m_error=QStringLiteral("通道 %1 自然复归后再次动作，存在重复变位。").arg(id+1);
        else if(!m_actions.contains(id))m_actions[id]=sample;
        return;
    }
    if(!m_actions.contains(id)) {m_error=QStringLiteral("通道 %1 未观察到动作即收到复归，不能证明自然复归。").arg(id+1);return;}
    if(m_resets.contains(id))return; // 同值重复上送不是重复变位。
    m_resets[id]=sample;
    const auto action=m_actions.value(id);const auto actionTs=sourceTime(action);
    const qint64 duration=actionTs.isValid() && ts.isValid() ? actionTs.msecsTo(ts)
        : sample.value("elapsedMs").toLongLong()-action.value("elapsedMs").toLongLong();
    if(duration<0)m_error=QStringLiteral("通道 %1 动作/复归时标逆序。").arg(id+1);
    else if(duration<m_delay-m_tolerance)m_error=QStringLiteral("通道 %1 提前复归：%2 ms。").arg(id+1).arg(duration);
    else if(duration>m_delay+m_tolerance)m_error=QStringLiteral("通道 %1 延迟复归超差：%2 ms。").arg(id+1).arg(duration);
}
QVariantMap YxAutoResetPolicy::assess(qint64 elapsed) const
{
    QVariantList rows;
    bool allProtocol=true;
    qint64 lastReset=0;
    for(const auto& v:m_channels) {
        const int id=v.toMap().value("channel").toInt();const auto action=m_actions.value(id),reset=m_resets.value(id);
        const auto at=sourceTime(action),rt=sourceTime(reset);
        QVariantMap row{{"channel",id},{"action",action},{"reset",reset},{"timingBasis",at.isValid() && rt.isValid()?"PROTOCOL":"RECEIVE_MONOTONIC"}};
        if(!action.isEmpty() && !reset.isEmpty()) {
            const auto duration=at.isValid() && rt.isValid()?at.msecsTo(rt):reset.value("elapsedMs").toLongLong()-action.value("elapsedMs").toLongLong();
            row["durationMs"]=duration;row["deviationMs"]=duration-m_delay;
            lastReset=qMax(lastReset,reset.value("elapsedMs").toLongLong());
        }
        allProtocol &= at.isValid() && rt.isValid();rows.append(row);
    }
    QVariantMap out{{"status","PENDING"},{"actionValue",m_actionValue},{"resetValue",!m_actionValue},{"reason",m_error},{"channels",rows},{"nextWakeupMs",m_timeout+1}};
    if(!m_error.isEmpty()){out["status"]="FAIL";return out;}
    const bool complete=m_actions.size()==m_channels.size() && m_resets.size()==m_channels.size();
    if(complete) {
        qint64 actionLo=std::numeric_limits<qint64>::max(),actionHi=0,resetLo=actionLo,resetHi=0;
        for(const auto& v:rows){const auto row=v.toMap(),a=row.value("action").toMap(),r=row.value("reset").toMap();
            const auto av=allProtocol?sourceTime(a).toMSecsSinceEpoch():a.value("elapsedMs").toLongLong();
            const auto rv=allProtocol?sourceTime(r).toMSecsSinceEpoch():r.value("elapsedMs").toLongLong();
            actionLo=qMin(actionLo,av);actionHi=qMax(actionHi,av);resetLo=qMin(resetLo,rv);resetHi=qMax(resetHi,rv);
        }
        out["actionSkewMs"]=actionHi-actionLo;out["resetSkewMs"]=resetHi-resetLo;
        out["skewBasis"]=allProtocol?"PROTOCOL":"RECEIVE_MONOTONIC";
        if(actionHi-actionLo>m_skew || resetHi-resetLo>m_skew){out["status"]="FAIL";out["reason"]=QStringLiteral("参与通道动作或复归时差超限。");return out;}
        const auto stableAt=lastReset+m_hold;
        if(stableAt<=m_timeout && elapsed>=stableAt){out["status"]="PASS";out["reason"]=QStringLiteral("各通道自然复归延时、时差及稳定保持检查通过。");return out;}
        out["nextWakeupMs"]=qMin(qint64(m_timeout)+1,stableAt);
    }
    if(elapsed>m_timeout){out["status"]="FAIL";out["reason"]=QStringLiteral("观察超时：未收到全部动作/自然复归，或剩余时间不足以完成稳定保持。");}
    return out;
}
