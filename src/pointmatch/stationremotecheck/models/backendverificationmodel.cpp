#include "backendverificationmodel.h"
#include <QJsonDocument>
namespace {
const QVector<QStringList> headers={
    {"结果","主站点表名称","104 IOA","模拟主站值","源端时标","主站接收时间","后台时间","厂站","间隔","装置","后台对象","后台动作","备注","通道","时差(ms)","时标质量","阶段","映射ID","实收索引","后台索引"},
    {"104 IOA","模拟主站值","品质","源端时标","主站接收时间","通道","ASDU类型","传送原因","完整协议时标","阶段","本次采集开始时间"},
    {"时间","等级","厂站","间隔","装置","告警对象","告警动作","序号","源行号","原始证据"}};
QString timeText(const QDateTime&t){return t.isValid()?t.toString("yyyy-MM-dd HH:mm:ss.zzz"):QStringLiteral("—");}
QString statusText(const QString&s){if(s=="PASS")return QStringLiteral("一致");if(s=="SUSPECT")return QStringLiteral("可疑");if(s=="NOT_FOUND")return QStringLiteral("未找到");if(s=="UNMAPPED")return QStringLiteral("未映射");return s;}
}
BackendVerificationModel::BackendVerificationModel(QObject *p):QAbstractTableModel(p){}
int BackendVerificationModel::rowCount(const QModelIndex&p)const{return p.isValid()?0:m_visible.size();}
int BackendVerificationModel::columnCount(const QModelIndex&p)const{return p.isValid()?0:headers[m_view].size();}
QVariant BackendVerificationModel::headerData(int c,Qt::Orientation o,int role)const{return role==Qt::DisplayRole&&o==Qt::Horizontal?headers[m_view].value(c):QVariant();}
QHash<int,QByteArray> BackendVerificationModel::roleNames()const{return {{Qt::DisplayRole,"display"}};}
QVariant BackendVerificationModel::data(const QModelIndex&i,int role)const
{if(!i.isValid()||i.row()>=m_visible.size()||role!=Qt::DisplayRole)return {};return cells(m_visible[i.row()]).value(i.column());}
QStringList BackendVerificationModel::cells(int row)const
{
    if(m_view==1){const auto&r=m_snapshot.master[row];return {QString::number(r.ioa),r.value?QStringLiteral("合"):QStringLiteral("分"),r.quality==0?"GOOD":QString("0x%1").arg(r.quality,2,16,QChar('0')),timeText(r.sourceTime),timeText(r.receivedTime),QString::number(r.channel+1),QString::number(r.typeId),QString::number(r.cause),r.hasFullTimestamp?QStringLiteral("是"):QStringLiteral("否"),r.stage,timeText(r.captureStartedAt)};}
    if(m_view==2){const auto&r=m_snapshot.history[row];return {timeText(r.time),r.level,r.station,r.bay,r.device,r.object,r.action,QString::number(r.seq),QString::number(r.sourceLine),QString::fromUtf8(QJsonDocument(r.evidence).toJson(QJsonDocument::Indented))};}
    const auto&r=m_snapshot.results[row];return {statusText(r.status),r.name,QString::number(r.ioa),r.sent,timeText(r.sourceTime),timeText(r.receivedTime),timeText(r.backendTime),r.backendStation,r.backendBay,r.backendDevice,r.backendObject,r.backendAction,r.note,QString::number(r.channel+1),r.hasDelta?QString::number(r.deltaMs):QStringLiteral("—"),r.timeQuality,r.stage,QString::number(r.mappingId),QString::number(r.masterEventIndex),QString::number(r.backendEventIndex)};
}
void BackendVerificationModel::setSnapshot(const BackendVerificationSnapshot&s)
{
    beginResetModel();m_snapshot=s;
    // Lifecycle is consumed by the automatic summary, not this evidence table.
    // Retaining it would copy the producer's full vector at the next append.
    m_snapshot.lifecycle.clear();rebuild();endResetModel();
}
void BackendVerificationModel::appendCapture(const BackendVerificationSnapshot &metadata,const QVector<MasterStationYxEvent> &events)
{
    // Keep our event storage independent from the producer so append never detaches its entire history.
    auto master=std::move(m_snapshot.master);
    m_snapshot=metadata;
    m_snapshot.lifecycle.clear();
    m_snapshot.master=std::move(master);
    const int first=m_snapshot.master.size();
    m_snapshot.master+=events;
    if(m_view!=1 || events.isEmpty())return;
    QVector<int> added;
    for(int row=first;row<m_snapshot.master.size();++row)if(acceptsRow(row))added.append(row);
    if(added.isEmpty())return;
    const int begin=m_visible.size();
    beginInsertRows({},begin,begin+added.size()-1);
    m_visible+=added;
    endInsertRows();
}
void BackendVerificationModel::setView(int view,const QString&search,bool problems){if(view<0||view>2)return;beginResetModel();m_view=view;m_search=search.trimmed();m_problems=problems;rebuild();endResetModel();}
void BackendVerificationModel::rebuild()
{
    m_visible.clear();const int count=m_view==0?m_snapshot.results.size():m_view==1?m_snapshot.master.size():m_snapshot.history.size();
    for(int i=0;i<count;++i){
        if(acceptsRow(i))m_visible.append(i);
    }
}
bool BackendVerificationModel::acceptsRow(int row)const
{
    if(m_view==0&&m_problems&&m_snapshot.results[row].status=="PASS")return false;
    if(m_search.isEmpty())return true;
    auto searchable=cells(row);
    if(m_view==0)searchable.removeAt(2);
    else if(m_view==1)searchable.removeFirst();
    return searchable.join(' ').contains(m_search,Qt::CaseInsensitive);
}
QString BackendVerificationModel::details(int row)const
{
    if(row<0||row>=m_visible.size())return {};const auto values=cells(m_visible[row]);QStringList lines;
    for(int i=0;i<values.size();++i)lines.append(headers[m_view][i]+QStringLiteral("：")+values[i]);
    lines<<QStringLiteral("来源批次：")+m_snapshot.context.sourceKind+" / "+m_snapshot.context.sourceRunId
        <<QStringLiteral("核对轮次：")+QString::number(m_snapshot.runId)+" / "+m_snapshot.state
        <<QStringLiteral("核对规则：")+m_snapshot.checkKind+QStringLiteral("，源时标容差 ±%1 ms，名称阈值 %2，候选窗 %3 s").arg(m_snapshot.toleranceMs).arg(m_snapshot.nameThreshold).arg(m_snapshot.windowSeconds)
        <<QStringLiteral("日志修订ID：")+QString::number(m_snapshot.historyRevisionId)<<QStringLiteral("核对修订ID：")+QString::number(m_snapshot.checkRevisionId)
        <<QStringLiteral("后台文件SHA-256：")+m_snapshot.sourceSha256;
    for(const auto &revision:m_snapshot.checkRevisions)if(revision.id==m_snapshot.checkRevisionId)
        lines<<QStringLiteral("核对操作员：")+revision.operatorName<<QStringLiteral("核对时间：")+timeText(revision.createdAt)
            <<QStringLiteral("当时源事件数：")+QString::number(revision.sourceEventCount);
    return lines.join('\n');
}
