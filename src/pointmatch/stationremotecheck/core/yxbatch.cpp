#include "yxbatch.h"
#include <QSet>
#include <QUuid>
#include <algorithm>

YxBatch::YxBatch(PointMatchTransport* transport, Save save, QObject* parent)
    : QObject(parent), m_transport(transport), m_save(std::move(save)) {}
bool YxBatch::failedSave() const { return m_failed || (m_point && m_point->failedSave()); }
int YxBatch::nextIndex() const
{
    const auto results=m_snapshot.value("results").toList();
    int i=0;while(i<results.size() && results[i].toMap().value("state")=="PASS")++i;
    return i;
}
bool YxBatch::start(QVariantList points,QVariantList channels,int hold,int timeout,
                    const QString& operatorName,const QVariantMap& previous,const QVariantMap& settings)
{
    if(m_active)return false;
    m_message.clear();
    std::sort(points.begin(),points.end(),[](const QVariant& a,const QVariant& b){return a.toMap().value("ioa").toInt()<b.toMap().value("ioa").toInt();});
    QSet<int> ids,ioas;QSet<QString> references;
    for(const auto& v:points) {
        const auto p=v.toMap();m_message=YxStrategy::validate(p,channels,hold,timeout);
        if(!m_message.isEmpty())break;
        if(ids.contains(p.value("mappingId").toInt()) || ioas.contains(p.value("ioa").toInt()) || references.contains(p.value("reference").toString())) {
            m_message=QStringLiteral("批次存在重复点号、映射或模拟引用，不能执行。");break;
        }
        ids.insert(p.value("mappingId").toInt());ioas.insert(p.value("ioa").toInt());references.insert(p.value("reference").toString());
    }
    if(points.isEmpty() || operatorName.trimmed().isEmpty())m_message=QStringLiteral("批次点集和操作员不能为空。");
    if(m_message.isEmpty() && !settings.isEmpty())m_message=YxAutoResetPolicy::validate(settings.value("delayMs").toInt(),settings.value("toleranceMs").toInt(),settings.value("skewMs").toInt(),hold,timeout);
    for(auto& v:channels){auto c=v.toMap();c.remove("connected");v=c;}
    if(!previous.isEmpty() && (previous.value("state")=="COMPLETED" || previous.value("points").toList()!=points
        || previous.value("channels").toList()!=channels || previous.value("holdMs").toInt()!=hold
        || previous.value("timeoutMs").toInt()!=timeout || previous.value("autoReset").toMap()!=settings))
        m_message=QStringLiteral("批次已完成或点集/文件/映射/通道/参数变化，不能继验。");
    if(!m_message.isEmpty()){emit changed();return false;}
    m_snapshot=previous;
    if(previous.isEmpty()) {
        QVariantList results;for(const auto& v:points)results.append(QVariantMap{{"mappingId",v.toMap().value("mappingId")},{"state","PENDING"}});
        m_snapshot={{"runId",QUuid::createUuid().toString(QUuid::WithoutBraces)},{"revision",0},{"points",points},
            {"channels",channels},{"holdMs",hold},{"timeoutMs",timeout},{"autoReset",settings},{"results",results},{"history",QVariantList{}}};
    }
    if(m_snapshot.value("results").toList().size()!=points.size()) {m_message=QStringLiteral("批次检查点不完整。");emit changed();return false;}
    const auto results=m_snapshot.value("results").toList();
    for(int i=0;i<points.size();++i) {
        if(results[i].toMap().value("mappingId").toInt()!=points[i].toMap().value("mappingId").toInt()) {
            m_message=QStringLiteral("批次结果与冻结点集不一致。");emit changed();return false;
        }
    }
    if(!previous.isEmpty()) {
        const auto current=previous.value("current").toMap();
        if(!current.isEmpty()) {
            const auto basis=current.value("basis").toMap();int index=-1;
            for(int i=0;i<points.size();++i)if(points[i].toMap()==basis)index=i;
            if(index<0 || results[index].toMap().value("runId")!=current.value("runId")
                || results[index].toMap().value("state")!=current.value("state")) {
                m_message=QStringLiteral("批次与单点检查点不一致，不能继验。");emit changed();return false;
            }
        }
    }
    m_snapshot["operator"]=operatorName;++m_generation;m_active=true;m_failed=false;m_stopping=false;m_point.reset();m_pendingPoint.clear();
    if(checkpoint("RUNNING",previous.isEmpty()?QStringLiteral("开始批量遥信策略，按点号顺序执行。")
        :QStringLiteral("确认现场状态后继验；保留已通过点，未通过点从初始 0 重做。")))advance();
    return true;
}
QString YxBatch::flush()
{
    const auto error=m_save(m_snapshot,m_pendingPoint);m_failed=!error.isEmpty();
    if(m_failed)m_message=error+QStringLiteral("；批次已冻结，请重试保存。");
    emit changed();return error;
}
bool YxBatch::checkpoint(const QString& state,const QString& note)
{
    m_snapshot["state"]=state;m_snapshot["revision"]=m_snapshot.value("revision").toInt()+1;
    m_snapshot["updatedAt"]=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    auto history=m_snapshot.value("history").toList();history.append(QVariantMap{{"time",m_snapshot.value("updatedAt")},{"state",state},{"note",note},{"operator",m_snapshot.value("operator")}});
    m_snapshot["history"]=history;m_message=note;m_pendingPoint.clear();
    return flush().isEmpty();
}
QString YxBatch::savePoint(const QVariantMap& snapshot)
{
    auto point=snapshot;point["batchId"]=m_snapshot.value("runId");
    // 重试使用同一批次修订，不能造成单点与批次之间的半提交。
    if(!m_failed) {
        m_snapshot["current"]=point;
        auto results=m_snapshot.value("results").toList();
        results[m_index]=QVariantMap{{"mappingId",point.value("basis").toMap().value("mappingId")},{"state",point.value("state")},{"runId",point.value("runId")}};
        m_snapshot["results"]=results;m_snapshot["revision"]=m_snapshot.value("revision").toInt()+1;
        m_snapshot["updatedAt"]=point.value("updatedAt");m_pendingPoint=point;
    }
    return flush();
}
void YxBatch::advance()
{
    if(!m_active || failedSave() || m_stopping)return;
    m_index=nextIndex();const auto points=m_snapshot.value("points").toList();
    if(m_index==points.size()) {
        if(!checkpoint("COMPLETED",QStringLiteral("批次全部 %1 点通过。").arg(points.size())))return;
        m_active=false;emit changed();emit finished();return;
    }
    auto channels=m_transport->acceptanceChannels();
    for(auto& v:channels){auto c=v.toMap();c.remove("connected");v=c;}
    if(channels!=m_snapshot.value("channels").toList()){end(QStringLiteral("参与通道配置变化，批次停止。"));return;}
    const auto basis=points[m_index].toMap();
    auto previous=m_snapshot.value("current").toMap();
    if(previous.value("basis").toMap()!=basis)previous.clear();
    m_point=std::make_unique<YxStrategy>(m_transport,[this](const QVariantMap& p){return savePoint(p);});
    connect(m_point.get(),&YxStrategy::changed,this,[this]{
        if(!m_failed)m_message=QStringLiteral("批次 %1/%2：%3").arg(m_index+1).arg(m_snapshot.value("points").toList().size()).arg(m_point->message());
        emit changed();
    });
    connect(m_point.get(),&YxStrategy::finished,this,[this]{
        const auto point=m_point->snapshot();emit pointFinished(point);
        if(m_stopping || point.value("state")!="PASS") {end(QStringLiteral("批次已中断，保留已通过点；%1").arg(m_point->message()));return;}
        // 下一点必须在当前 finished 回调退出后构造，避免销毁正在发信号的引擎。
        const auto generation=m_generation;
        QTimer::singleShot(0,this,[this,generation]{if(generation==m_generation)advance();});
    });
    emit pointStarted(basis.value("mappingId").toInt());
    if(!m_active || m_stopping || failedSave())return;
    if(!m_point->start(basis,m_transport->acceptanceChannels(),m_snapshot.value("holdMs").toInt(),m_snapshot.value("timeoutMs").toInt(),
        m_snapshot.value("operator").toString(),previous,m_snapshot.value("autoReset").toMap()))end(m_point->message());
}
void YxBatch::end(const QString& note)
{
    if(!checkpoint("INTERRUPTED",note))return;
    m_active=false;emit changed();emit finished();
}
void YxBatch::stop()
{
    if(!m_active || failedSave())return;
    m_stopping=true;++m_generation;
    if(m_point && m_point->active())m_point->stop();
    else end(QStringLiteral("操作员停止批次；已完成点保留，未自动复归。"));
}
void YxBatch::retrySave()
{
    if(!m_active || !failedSave())return;
    m_stopping=true;
    if(m_point && m_point->failedSave())m_point->retrySave();
    else if(flush().isEmpty())end(QStringLiteral("批次保存已恢复；请确认现场状态后继验。"));
}
