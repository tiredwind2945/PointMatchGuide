#include "stationsequence.h"
#include "projectdata/matching/gatewaynetworkpolicy.h"
#include <QUuid>
#include <QPointer>
#include <algorithm>
#include <cmath>

namespace {
QString now(){return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);}
QVariantList normalized(QVariantList channels){for(auto& v:channels){auto c=v.toMap();c.remove("connected");v=c;}return channels;}
}
StationSequence::StationSequence(PointMatchTransport* transport,Save save,QObject* parent)
    :QObject(parent),m_transport(transport),m_save(std::move(save))
{
    m_timer.setSingleShot(true);m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer,&QTimer::timeout,this,[this]{
        if(m_settling){m_settling=false;interrogate();return;}
        if(!m_holding){interrupt(QStringLiteral("更新或总召超时，未自动恢复现场值。"));return;}
        m_holding=false;
        m_snapshot["verifiedStep"]=m_step;
        persist("VERIFIED",QStringLiteral("阶段 %1 全部点和通道稳定校核完成。").arg(m_step),[this]{
            if(m_step==finalStep()){complete("COMPLETED");return;}
            m_restoring=false;++m_step;m_write=ordinary()?(m_step-1)/2:m_step-1;dispatch();
        });
    });
    connect(transport,&PointMatchTransport::updateFinished,this,[this](quint64 id,PointMatchTransport::UpdateResult result){
        if(!m_active || !id || id!=m_request)return;
        m_request=0;m_timer.stop();
        if(m_stopping || result!=PointMatchTransport::UpdateResult::Updated){
            if(!m_stopping)m_message=QStringLiteral("模拟更新未成功，停止批次。");
            m_message+=QStringLiteral(" 在途请求 %1 已结算，结果代码 %2。").arg(id).arg(int(result));complete("INTERRUPTED");return;
        }
        persist("UPDATED",QStringLiteral("点 %1 实际更新成功。").arg(m_write+1),[this]{
            if((m_step==0 || m_restoring) && ++m_write<m_points.size())dispatch();
            else {
                m_settling=true;
                persist("SETTLING",QStringLiteral("输入更新完成，等待 %1 ms 后总召核验。").arg(m_snapshot.value("holdMs").toInt()),
                    [this]{m_timer.start(m_snapshot.value("holdMs").toInt());});
            }
        });
    });
    connect(transport,&PointMatchTransport::interrogationYxReceived,this,[this](int c,quint64 id,quint32 ioa,bool v,quint8 q,const QDateTime& t){if(communication() || ordinary())receive(c,id,ioa,v?1:0,q,t);});
    connect(transport,&PointMatchTransport::interrogationYcReceived,this,[this](int c,quint64 id,quint32 ioa,double v,quint8 q,const QDateTime& t){if(!communication() && !ordinary())receive(c,id,ioa,v,q,t);});
    connect(transport,&PointMatchTransport::channelYxReceived,this,[this](int c,quint32 ioa,bool v,quint8 q,const QDateTime& t){if(communication() || ordinary())receive(c,0,ioa,v?1:0,q,t);});
    connect(transport,&PointMatchTransport::channelYcReceived,this,[this](int c,quint32 ioa,float v,quint8 q,const QDateTime& t){if(!communication() && !ordinary())receive(c,0,ioa,v,q,t);});
    connect(transport,&PointMatchTransport::interrogationFinished,this,[this](int c,quint64 id,bool success,const QString& reason){
        if(!m_active || m_failed || m_stopping || !id || m_gi.value(c)!=id || m_done.contains(c))return;
        if(!success || m_seen.value(c).size()!=m_points.size()){interrupt(QStringLiteral("通道 %1 总召失败或缺点：%2").arg(c+1).arg(reason));return;}
        m_done.insert(c);
        if(m_done.size()==m_channels.size()){
            m_timer.stop();release();m_holding=true;
            persist("HOLDING",QStringLiteral("全部通道总召完成，稳定保持。"),
                [this]{m_timer.start(m_snapshot.value("holdMs").toInt());});
        }
    });
    connect(transport,&PointMatchTransport::channelStateChanged,this,[this]{if(m_active && !m_failed && !ready())interrupt(QStringLiteral("参与通道或模拟服务失去就绪状态。"));});
}
StationSequence::StationSequence(PointMatchTransport* transport,AsyncSave save,QObject* parent)
    :StationSequence(transport,Save{},parent)
{m_asyncSave=std::move(save);}
StationSequence::~StationSequence(){release();if(m_request)m_transport->cancelUpdate(m_request);}
bool StationSequence::communication() const{return m_snapshot.value("sequence").toMap().value("kind")=="COMM";}
bool StationSequence::ordinary() const{return m_snapshot.value("sequence").toMap().value("kind")=="YX";}
int StationSequence::finalStep() const{return m_points.size()*(ordinary()?2:1)+1;}
QString StationSequence::validate(const QVariantList& points,const QVariantList& channels,const QVariantMap& settings)
{
    const bool comm=settings.value("kind")=="COMM";
    const bool yx=settings.value("kind")=="YX";
    if(!comm && !yx && settings.value("kind")!="YC")return QStringLiteral("策略类型无效。");
    if(points.isEmpty() || points.size()>10000)return QStringLiteral("可执行点须为 1～10000 个。");
    for(const auto& key:{"holdMs","timeoutMs"})if(settings.value(key).toInt()<10 || settings.value(key).toInt()>300000)return QStringLiteral("保持及超时须为 10～300000 ms。");
    const double offset=settings.value("offset").toDouble(), tolerance=settings.value("tolerance").toDouble();
    if(!std::isfinite(offset) || std::abs(offset)>1e6 || !std::isfinite(tolerance) || tolerance<0 || tolerance>100)return QStringLiteral("偏移量须为有限数且绝对值不超过 1000000，绝对容差须为 0～100。");
    QSet<int> ids,ioas,channelIds;QSet<QString> refs;
    for(const auto& v:points){const auto p=v.toMap();const auto ref=p.value("reference").toString().trimmed();const int id=p.value("mappingId").toInt(),ioa=p.value("ioa").toInt();
        if(id<=0 || ioa<=0 || ioa>0xffffff || p.value("type").toInt()!=((comm || yx)?1:2) || refs.contains(ref) || ids.contains(id) || ioas.contains(ioa) || ref.trimmed().isEmpty())return QStringLiteral("点映射、地址或类型无效，或存在重复目标。");
        if(comm && (!gatewayNetworkTarget(ref).isValid() || p.value("inverted").toBool()))return QStringLiteral("通讯策略只支持正极性 Gate.LD0.<IED>.netErr/netAErr/netBErr。");
        if(yx && p.contains("inverted") && p.value("inverted").metaType().id()!=QMetaType::Bool)return QStringLiteral("遥信极性标志必须为布尔值。");
        if(yx && gatewayNetworkTarget(ref).isValid())return QStringLiteral("普通遥信策略不能包含通讯中断信号。");
        if(!comm && !yx && (p.value("pointNo").toInt()<=0 || !std::isfinite(p.value("ratio").toDouble()) || p.value("ratio").toDouble()<=0
            || !std::isfinite((p.value("pointNo").toDouble()+offset)/p.value("ratio").toDouble())
            || std::abs((p.value("pointNo").toDouble()+offset)/p.value("ratio").toDouble())>1e30))return QStringLiteral("遥测点号或变比无效。");
        refs.insert(ref);ids.insert(id);ioas.insert(ioa);
    }
    for(const auto& v:channels){const auto c=v.toMap();const int id=c.value("channel",-1).toInt();if(id<0 || id>3 || channelIds.contains(id) || c.value("endpoint").toString().isEmpty())return QStringLiteral("通道配置无效。");channelIds.insert(id);}
    return channels.isEmpty()?QStringLiteral("至少启用一个 104 通道。"):QString();
}
bool StationSequence::ready(bool checkPoints) const
{
    if(!m_transport->is61850ServerRunning())return false;
    const auto live=m_transport->acceptanceChannels();
    if(normalized(live)!=m_channels)return false;
    for(const auto& v:live)if(!v.toMap().value("connected").toBool())return false;
    if(checkPoints)for(const auto& v:m_points){const auto p=v.toMap();if(!m_transport->isAsyncPointReady(p.value("reference").toString(),p.value("type").toInt()))return false;}
    return true;
}
bool StationSequence::start(QVariantList points,QVariantList channels,const QVariantMap& settings,const QString& operatorName,const QVariantMap& previous)
{
    if(m_active)return false;
    m_message=validate(points,channels,settings);
    std::sort(points.begin(),points.end(),[](const QVariant& a,const QVariant& b){return a.toMap().value("ioa").toInt()<b.toMap().value("ioa").toInt();});
    channels=normalized(channels);
    if(operatorName.trimmed().isEmpty())m_message=QStringLiteral("操作员不能为空。");
    if(!previous.isEmpty() && (previous.value("state")=="COMPLETED" || previous.value("points").toList()!=points || previous.value("channels").toList()!=channels
        || previous.value("sequence").toMap()!=settings || previous.value("verifiedStep").toInt() < -1 || previous.value("verifiedStep").toInt()>points.size()*(settings.value("kind")=="YX"?2:1)+1))m_message=QStringLiteral("已完成或冻结依据改变，不能继验。");
    if(!m_message.isEmpty()){emit changed();return false;}
    m_points=points;m_channels=channels;m_snapshot=previous;
    m_pointIndex.clear();m_channelIds.clear();
    for(int i=0;i<points.size();++i)m_pointIndex.insert(points[i].toMap().value("ioa").toUInt(),i);
    for(const auto& value:channels)m_channelIds.insert(value.toMap().value("channel").toInt());
    // Reserve the complete GI baseline plus a bounded budget for repeats during holding.
    m_sampleLimit=qMax(16384,int(points.size()*channels.size()*2));
    if(m_asyncSave){
        if(!m_snapshot.contains("historyOffset"))m_snapshot["historyOffset"]=m_snapshot.value("history").toList().size();
        m_snapshot["history"]=QVariantList{};
    }
    m_snapshot.remove("results");
    m_snapshot.remove("unsettledUpdate");
    if(previous.isEmpty())m_snapshot={{"runId",QUuid::createUuid().toString(QUuid::WithoutBraces)},{"revision",0},{"points",points},{"channels",channels},{"sequence",settings},{"holdMs",settings.value("holdMs")},{"timeoutMs",settings.value("timeoutMs")},{"verifiedStep",-1}};
    if(!ready()){m_message=QStringLiteral("全部参与 104 通道及目标模拟接口须就绪。");emit changed();return false;}
    m_snapshot["operator"]=operatorName;m_step=qMax(0,m_snapshot.value("verifiedStep").toInt());m_write=0;
    m_restoring=!previous.isEmpty();m_active=true;m_failed=m_stopping=m_holding=m_settling=false;m_request=0;
    persist("READY",m_restoring?QStringLiteral("继验：先重建并重新校核上次已验证全点状态，再继续；不复用旧样本。"):QStringLiteral("开始全点初始态、逐点及最终态校核。"),[this]{dispatch();});
    return true;
}
double StationSequence::expected(int index) const
{
    if(ordinary())return (m_step==2*index+1)!=m_points[index].toMap().value("inverted").toBool()?1:0;
    if(communication())return index<m_step?0:1;
    return index<m_step?m_points[index].toMap().value("pointNo").toDouble()+m_snapshot.value("sequence").toMap().value("offset").toDouble():0;
}
void StationSequence::persist(const QString& state,const QString& note,std::function<void()> next)
{
    m_snapshot["state"]=state;m_snapshot["stage"]=m_step;m_snapshot["updatedAt"]=now();m_snapshot["revision"]=m_snapshot.value("revision").toInt()+1;
    QVariantMap entry{{"time",now()},{"state",state},{"stage",m_step},{"operator",m_snapshot.value("operator")},{"note",note},{"samples",m_samples}};
    if(state=="INTERRUPTED" && m_snapshot.contains("unsettledUpdate"))entry["unsettledUpdate"]=m_snapshot.value("unsettledUpdate");
    if((state=="DISPATCHING" || state=="UPDATED") && m_write<m_points.size())entry["mappingId"]=m_points[m_write].toMap().value("mappingId");
    auto history=m_snapshot.value("history").toList();history.append(entry);m_snapshot["history"]=history;m_samples.clear();m_message=note;
    saveCheckpoint(std::move(next));
}
void StationSequence::saveCheckpoint(std::function<void()> next)
{
    m_saving=true;
    const auto state=m_snapshot.value("state").toString();
    QPointer<StationSequence> guard(this);
    auto done=[guard,state,next=std::move(next)](const QString& error){
        if(!guard)return;
        auto* self=guard.data();self->m_saving=false;
        if(!error.isEmpty()){
            self->m_failed=true;self->m_timer.stop();self->release();
            self->m_message=error+QStringLiteral("；已停止派发，请重试保存。");emit self->changed();return;
        }
        if(self->m_asyncSave){
            self->m_snapshot["historyOffset"]=self->m_snapshot.value("historyOffset").toInt()+self->m_snapshot.value("history").toList().size();
            self->m_snapshot["history"]=QVariantList{};
        }
        emit self->changed();
        if(!guard || !self->m_active)return;
        if(self->m_stopping && state!="INTERRUPTED"){self->complete("INTERRUPTED");return;}
        if(next)next();
    };
    if(m_asyncSave)m_asyncSave(m_snapshot,std::move(done));
    else done(m_save?m_save(m_snapshot):QStringLiteral("未配置检查点保存接口。"));
}
void StationSequence::dispatch()
{
    if(!m_active || m_failed || m_stopping)return;
    if(!ready(false)){interrupt(QStringLiteral("发送前通道未就绪。"));return;}
    if(m_step==finalStep() && !m_restoring){interrogate();return;}
    const auto p=m_points[m_write].toMap();const double target=expected(m_write);
    if(!m_transport->isAsyncPointReady(p.value("reference").toString(),p.value("type").toInt())){interrupt(QStringLiteral("发送前目标未就绪。"));return;}
    const QVariant value=ordinary()?QVariant(m_step==2*m_write+1):communication()?QVariant(target!=0):QVariant(target/p.value("ratio").toDouble());
    persist("DISPATCHING",QStringLiteral("请求 %1=%2，预期 104=%3；等待实际回执。").arg(p.value("reference").toString(),value.toString(),QString::number(target,'g',16)),[this,p,value]{
        m_timer.start(m_snapshot.value("timeoutMs").toInt());m_request=m_transport->requestUpdate(p.value("reference").toString(),p.value("type").toInt(),value,QDateTime::currentDateTimeUtc());
        if(!m_request)interrupt(QStringLiteral("模拟请求未提交。"));
    });
}
void StationSequence::release(){for(auto i=m_gi.cbegin();i!=m_gi.cend();++i)m_transport->releaseInterrogation(i.key(),i.value());m_gi.clear();m_done.clear();m_seen.clear();}
void StationSequence::interrogate()
{
    if(!m_active || m_failed || m_stopping)return;
    if(!ready()){interrupt(QStringLiteral("总召前通道或模拟目标未就绪。"));return;}
    release();m_samples.clear();
    persist("WAITING",QStringLiteral("请求全部参与通道总召，核验本阶段完整点集。"),[this]{
        m_timer.start(m_snapshot.value("timeoutMs").toInt());
        for(const auto& v:m_channels){const int c=v.toMap().value("channel").toInt();const auto id=m_transport->requestInterrogation(c);if(!id){interrupt(QStringLiteral("通道 %1 总召未提交或忙碌。").arg(c+1));return;}m_gi[c]=id;}
    });
}
void StationSequence::receive(int c,quint64 id,quint32 ioa,double value,quint8 quality,const QDateTime& time)
{
    if(!m_active || m_failed || m_stopping)return;
    if(id && (m_gi.value(c)!=id || m_done.contains(c)))return;
    if(!m_channelIds.contains(c))return;
    const int index=m_pointIndex.value(ioa,-1);if(index<0)return;
    // Monitor each point after its GI sample, even while other channels are still waiting.
    if(!id && !m_holding && !m_seen.value(c).contains(index))return;
    const double target=expected(index),tolerance=(communication() || ordinary())?0:m_snapshot.value("sequence").toMap().value("tolerance").toDouble();
    m_samples.append(QVariantMap{{"channel",c},{"ioa",ioa},{"value",value},{"expected",target},{"quality",int(quality)},{"requestId",QString::number(id)},{"protocolTime",time.toString(Qt::ISODateWithMs)},{"receivedAt",now()}});
    if(!std::isfinite(value) || quality!=0 || std::abs(value-target)>tolerance){interrupt(QStringLiteral("通道 %1 IOA %2 值或品质不合格；期望 %3，实际 %4。").arg(c+1).arg(ioa).arg(target).arg(value));return;}
    if(m_samples.size()>m_sampleLimit){interrupt(QStringLiteral("本阶段样本超过 %1 条，停止并保留证据。").arg(m_sampleLimit));return;}
    if(id)m_seen[c].insert(index);
}
void StationSequence::interrupt(const QString& reason)
{
    if(!m_active || m_failed || m_stopping)return;
    m_message=reason;m_stopping=true;m_timer.stop();release();m_holding=m_settling=false;
    if(m_request){m_transport->cancelUpdate(m_request);emit changed();}else if(!m_saving)complete("INTERRUPTED");
}
void StationSequence::complete(const QString& state)
{
    m_timer.stop();release();m_holding=m_settling=false;
    const QString note=state=="COMPLETED"?QStringLiteral("全点初始态、逐点及最终态全部参与通道校核通过。"):m_message;
    QVariantList results;for(const auto& v:m_points)results.append(QVariantMap{{"mappingId",v.toMap().value("mappingId")},{"state",state=="COMPLETED"?"PASS":"FAIL"}});m_snapshot["results"]=results;
    persist(state,note,[this]{m_active=false;emit changed();emit finished();});
}
void StationSequence::stop(){interrupt(QStringLiteral("操作员停止；未自动恢复网络或点值，请确认现场状态。"));}
void StationSequence::prepareForTeardown()
{
    if(!m_active)return;
    if(!m_request){stop();return;}
    const auto request=m_request;m_stopping=true;m_timer.stop();
    m_transport->cancelUpdate(request);
    // Some adapters can settle cancellation immediately. Preserve that real receipt and its
    // terminal save rather than replacing it with an unknown teardown result.
    if(m_request!=request || !m_active)return;
    m_request=0;
    const auto point=m_points.value(m_write).toMap();
    m_snapshot["unsettledUpdate"]=QVariantMap{{"requestId",QString::number(request)},{"result","UNKNOWN"},
        {"reference",point.value("reference")},{"mappingId",point.value("mappingId")},{"stage",m_step},{"recordedAt",now()}};
    m_stopping=true;m_timer.stop();release();m_holding=m_settling=false;
    m_message=QStringLiteral("对象关闭时请求 %1 尚未收到实际终态，结果未知（UNKNOWN）；已请求取消，未自动恢复现场值。").arg(request);
    if(!m_failed && !m_saving)complete("INTERRUPTED");
}
void StationSequence::retrySave(){if(!m_active || !m_failed || m_saving)return;m_failed=false;m_stopping=true;m_message=QStringLiteral("保存恢复；请确认现场状态后继验。");saveCheckpoint([this]{m_active=false;emit changed();emit finished();});}
