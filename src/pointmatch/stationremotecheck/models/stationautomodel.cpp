#include "stationautomodel.h"
namespace {
QString statusText(const QString &status){
    if(status=="PASS")return QStringLiteral("通过");if(status=="FAIL")return QStringLiteral("失败");
    if(status=="TIMEOUT")return QStringLiteral("超时");if(status=="SKIP")return QStringLiteral("未完成");
    if(status=="UNKNOWN")return QStringLiteral("结果未知");if(status=="PENDING")return QStringLiteral("待后台核对");
    if(status=="SENDING")return QStringLiteral("已派发，等待回执");return QStringLiteral("未执行");
}
}
QVariant StationAutoModel::headerData(int column,Qt::Orientation orientation,int role)const
{
    static const QStringList headers={"主站点号","主站点表名称","104 IOA","信号关联","预期状态","104 接收检查","后台日志核对","本轮结论","问题说明","61850 Reference"};
    return orientation==Qt::Horizontal && role==Qt::DisplayRole?headers.value(column):QVariant();
}
QHash<int,QByteArray> StationAutoModel::roleNames()const
{
    return {{Qt::DisplayRole,"display"},{Qt::UserRole,"resultStatus"},
        {Qt::UserRole+1,"pointKey"},{Qt::UserRole+2,"pointStatus"},
        {Qt::UserRole+3,"choices"},{Qt::UserRole+4,"choice"},{Qt::UserRole+5,"choiceEnabled"}};
}
const StationAutoRow &StationAutoModel::row(int index)const{static const StationAutoRow empty;return index>=0 && index<m_rows.size()?m_rows[index]:empty;}
QVariant StationAutoModel::data(const QModelIndex &index,int role)const
{
    if(!index.isValid() || index.row()>=m_rows.size())return {};
    const auto &r=m_rows[index.row()];const auto &m=r.mapping;
    if(role==Qt::UserRole)return r.status;
    if(role==Qt::UserRole+1)return QString::number(m.masterPointId);
    if(role==Qt::UserRole+2)return r.status;
    if(role==Qt::UserRole+3)return QVariantList{};
    if(role==Qt::UserRole+4)return -1;
    if(role==Qt::UserRole+5)return false;
    if(role!=Qt::DisplayRole)return {};
    switch(index.column()){
    case 0:return m.masterPointNo;case 1:return m.masterPointName;case 2:return m.masterIoa;
    case 3:return m.id>0 && m.scdPointId>0?QStringLiteral("已关联"):QStringLiteral("未关联/歧义");
    case 4:return r.sent;case 5:return statusText(r.localStatus)+(r.received.isEmpty()?QString():" · "+r.received);
    case 6:return r.backendStatus;case 7:return statusText(r.status);case 8:return r.reason;case 9:return m.scdReference;
    }return {};
}
void StationAutoModel::load(QVector<StationAutoRow> rows,bool clearResults)
{
    if(clearResults)for(auto &row:rows){
        row=StationAutoRow{row.mapping};
        row.detail=QStringLiteral("主站点号：%1\n主站点名：%2\n104 IOA：%3\n61850 Reference：%4\n本点结果显示已清空，已保存记录和报告保留。")
            .arg(row.mapping.masterPointNo).arg(row.mapping.masterPointName).arg(row.mapping.masterIoa).arg(row.mapping.scdReference);
    }
    beginResetModel();m_rows=std::move(rows);endResetModel();
}
void StationAutoModel::sending(int id,bool expected)
{
    for(int i=0;i<m_rows.size();++i)if(m_rows[i].mapping.masterPointId==id){
        m_rows[i].localStatus="SENDING";m_rows[i].status="SENDING";m_rows[i].sent=expected?QStringLiteral("合"):QStringLiteral("分");
        emit dataChanged(index(i,0),index(i,columnCount()-1));return;
    }
}
QVariantMap StationAutoModel::statistics()const
{
    int pass=0,fail=0,pending=0,received=0;
    for(const auto &row:m_rows){pass+=row.status=="PASS";received+=row.localStatus=="PASS";
        if(row.status=="PASS")continue;
        if(row.status=="FAIL" || row.status=="SKIP" || row.status=="TIMEOUT" || row.status=="UNKNOWN")++fail;else ++pending;}
    return {{"total",m_rows.size()},{"passed",pass},{"exceptions",fail},{"pending",pending},{"received",received}};
}
bool StationAutoFilter::filterAcceptsRow(int row,const QModelIndex &)const
{
    const auto *model=qobject_cast<const StationAutoModel*>(sourceModel());if(!model)return false;
    const auto &r=model->row(row);
    if(m_problems && (r.status=="PASS" || r.status=="UNTESTED" || r.status=="PENDING" || r.status=="SENDING"))return false;
    return m_search.isEmpty() || (r.mapping.masterPointName+' '+r.mapping.rcdPointName+' '
        +r.mapping.rcdReference+' '+r.mapping.scdReference).contains(m_search,Qt::CaseInsensitive);
}
