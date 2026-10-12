#include "backendverificationmodel.h"
namespace {
const QVector<QStringList> headers={
    {"结果","主站点表名称","104 IOA","模拟主站值","源端时标","主站接收时间","后台时间","厂站","间隔","装置","后台对象","后台动作","备注"},
    {"104 IOA","模拟主站值","品质","源端时标","主站接收时间"},
    {"时间","等级","厂站","间隔","装置","告警对象","告警动作","序号"}};
QString timeText(const QDateTime&t){return t.isValid()?t.toString("yyyy-MM-dd HH:mm:ss.zzz"):QStringLiteral("—");}
QString statusText(const QString&s){if(s=="PASS")return QStringLiteral("一致");if(s=="SUSPECT")return QStringLiteral("可疑");if(s=="NOT_FOUND")return QStringLiteral("未找到");return QStringLiteral("未映射");}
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
    if(m_view==1){const auto&r=m_snapshot.master[row];return {QString::number(r.ioa),r.value?QStringLiteral("合"):QStringLiteral("分"),r.quality==0?"GOOD":QString("0x%1").arg(r.quality,2,16,QChar('0')),timeText(r.sourceTime),timeText(r.receivedTime)};}
    if(m_view==2){const auto&r=m_snapshot.history[row];return {timeText(r.time),r.level,r.station,r.bay,r.device,r.object,r.action,QString::number(r.seq)};}
    const auto&r=m_snapshot.results[row];return {statusText(r.status),r.name,QString::number(r.ioa),r.sent,timeText(r.sourceTime),timeText(r.receivedTime),timeText(r.backendTime),r.backendStation,r.backendBay,r.backendDevice,r.backendObject,r.backendAction,r.note};
}
void BackendVerificationModel::setSnapshot(const BackendVerificationSnapshot&s){beginResetModel();m_snapshot=s;rebuild();endResetModel();}
void BackendVerificationModel::setView(int view,const QString&search,bool problems){if(view<0||view>2)return;beginResetModel();m_view=view;m_search=search.trimmed();m_problems=problems;rebuild();endResetModel();}
void BackendVerificationModel::rebuild()
{
    m_visible.clear();const int count=m_view==0?m_snapshot.results.size():m_view==1?m_snapshot.master.size():m_snapshot.history.size();
    for(int i=0;i<count;++i){
        if(m_view==0&&m_problems&&m_snapshot.results[i].status=="PASS")continue;
        if(!m_search.isEmpty()){
            auto searchable=cells(i);
            if(m_view==0)searchable.removeAt(2);
            else if(m_view==1)searchable.removeFirst();
            if(!searchable.join(' ').contains(m_search,Qt::CaseInsensitive))continue;
        }
        m_visible.append(i);
    }
}
QString BackendVerificationModel::details(int row)const
{
    if(row<0||row>=m_visible.size())return {};const auto values=cells(m_visible[row]);QStringList lines;
    for(int i=0;i<values.size();++i)lines.append(headers[m_view][i]+QStringLiteral("：")+values[i]);return lines.join('\n');
}
