#include "stationautomodel.h"
#include <algorithm>
namespace {
void clearResult(StationAutoRow &row){
    row.localStatus=row.status="UNTESTED";row.sent.clear();row.received.clear();row.backendStatus.clear();
    row.backendSummary.clear();row.automaticSummary.clear();row.time.clear();row.reason=row.mappingReason;
    row.frozenBlockReason.clear();row.displayFailureSummary.clear();row.interruptedBeforeDispatch=false;
    row.detail=QStringLiteral("主站点号：%1\n主站点名：%2\n104 IOA：%3\n61850 Reference：%4\n本点结果显示已清空，已保存记录和报告保留。")
        .arg(row.mapping.masterPointNo).arg(row.mapping.masterPointName).arg(row.mapping.masterIoa).arg(row.mapping.scdReference);
}
QString statusText(const QString &status){
    if(status=="PASS")return QStringLiteral("通过");if(status=="FAIL")return QStringLiteral("失败");
    if(status=="TIMEOUT")return QStringLiteral("超时");if(status=="SKIP")return QStringLiteral("未完成");
    if(status=="UNKNOWN")return QStringLiteral("结果未知");if(status=="PENDING")return QStringLiteral("待后台核对");
    if(status=="SENDING")return QStringLiteral("执行中");return QStringLiteral("待执行");
}
QString automaticStatus(const StationAutoRow &row){
    if((row.localStatus=="UNTESTED" || row.localStatus=="SKIP") && !row.frozenBlockReason.isEmpty())return QStringLiteral("BLOCKED");
    if(row.localStatus=="UNTESTED" && row.interruptedBeforeDispatch)return QStringLiteral("AUTO_INCOMPLETE");
    if(row.localStatus=="UNTESTED")return row.mappingReason.isEmpty() && row.readinessReason.isEmpty()
        ?QStringLiteral("UNTESTED"):QStringLiteral("BLOCKED");
    if(row.localStatus=="PASS" || row.localStatus=="SENDING")return row.localStatus;
    if(row.localStatus=="SKIP")return QStringLiteral("AUTO_INCOMPLETE");
    if(row.localStatus=="UNKNOWN")return row.displayFailureSummary.isEmpty()?QStringLiteral("AUTO_UNKNOWN"):QStringLiteral("FAIL");
    return QStringLiteral("FAIL");
}
QString automaticText(const StationAutoRow &row){
    const auto status=automaticStatus(row);
    if(status=="BLOCKED")return QStringLiteral("不可校核");
    if(status=="UNTESTED")return QStringLiteral("待校核");
    if(status=="PASS")return QStringLiteral("通过");
    if(status=="SENDING")return row.automaticSummary.isEmpty()?QStringLiteral("校核中"):row.automaticSummary;
    if(status=="AUTO_INCOMPLETE")return QStringLiteral("未完成");
    if(status=="AUTO_UNKNOWN")return QStringLiteral("结果未知");
    return QStringLiteral("校核异常");
}
QString problemText(const StationAutoRow &row){
    auto reason=row.reason;
    if(automaticStatus(row)=="BLOCKED"){
        const auto condition=!row.frozenBlockReason.isEmpty()?row.frozenBlockReason
            :row.mappingReason.isEmpty()?row.readinessReason:row.mappingReason;
        if(!condition.isEmpty() && !reason.contains(condition))
            reason=condition+(reason.isEmpty()?QString():QStringLiteral("；")+reason);
    }else if(automaticStatus(row)=="FAIL" || automaticStatus(row)=="AUTO_INCOMPLETE" || automaticStatus(row)=="AUTO_UNKNOWN"){
        const auto summary=!row.displayFailureSummary.isEmpty()?row.displayFailureSummary
            :row.automaticSummary.isEmpty() && row.interruptedBeforeDispatch?QStringLiteral("未完成")
            :row.automaticSummary.isEmpty()?statusText(row.localStatus):row.automaticSummary;
        if(!reason.contains(summary))reason=summary+(reason.isEmpty()?QString():QStringLiteral("：")+reason);
    }
    return reason;
}
}
QVariant StationAutoModel::headerData(int column,Qt::Orientation orientation,int role)const
{
    static const QStringList headers={"主站点号","主站点名","104 本地值","61850 本地值","RCD 点号","RCD 点名","合成点子信号","映射状态",
        "自动校核","后台日志核对","本轮结论","问题说明",
        "极性","模拟输入序列","RCD Reference","SCD 61850 Reference","最近执行时间"};
    return orientation==Qt::Horizontal && role==Qt::DisplayRole?headers.value(column):QVariant();
}
QHash<int,QByteArray> StationAutoModel::roleNames()const
{
    return {{Qt::DisplayRole,"display"},{Qt::UserRole,"resultStatus"},
        {Qt::UserRole+1,"pointKey"},{Qt::UserRole+2,"pointStatus"},
        {Qt::UserRole+3,"choices"},{Qt::UserRole+4,"choice"},{Qt::UserRole+5,"choiceEnabled"},
        {Qt::UserRole+6,"pointAvailability"},{Qt::UserRole+7,"availabilityReason"},
        {Qt::UserRole+8,"pointStatusDetail"}};
}
const StationAutoRow &StationAutoModel::row(int index)const{static const StationAutoRow empty;return index>=0 && index<m_rows.size()?m_rows[index]:empty;}
QVariant StationAutoModel::data(const QModelIndex &index,int role)const
{
    if(!index.isValid() || index.row()>=m_rows.size())return {};
    const auto &r=m_rows[index.row()];const auto &m=r.mapping;
    if(role==Qt::UserRole)return r.status;
    if(role==Qt::UserRole+1)return QString::number(m.masterPointId);
    if(role==Qt::UserRole+2)return index.column()==Automatic?automaticStatus(r):r.status;
    if(role==Qt::UserRole+3)return r.choices;
    if(role==Qt::UserRole+4)return r.choice;
    if(role==Qt::UserRole+5)return r.choiceEnabled;
    if(role==Qt::UserRole+6)return !r.mappingReason.isEmpty()?QStringLiteral("BLOCKED")
        :r.readinessReason.isEmpty()?QStringLiteral("READY"):QStringLiteral("WAITING");
    if(role==Qt::UserRole+7)return r.mappingReason.isEmpty()?r.readinessReason:r.mappingReason;
    if(role==Qt::UserRole+8)return problemText(r);
    if(role!=Qt::DisplayRole)return {};
    switch(index.column()){
    case MasterNo:return m.masterPointNo;case MasterName:return m.masterPointName;
    case Local104Value:{
        if(!m_liveValuesReady)return QStringLiteral("—");
        if(m_liveChannels.size()==1)return m_live104Values.value(m.masterPointId).value(m_liveChannels.first(),false)?QStringLiteral("1"):QStringLiteral("0");
        QStringList values;for(int channel:m_liveChannels)values.append(QStringLiteral("%1:%2").arg(channel+1).arg(m_live104Values.value(m.masterPointId).value(channel,false)?1:0));
        return values.join(QStringLiteral("  "));
    }
    case Local61850Value:return m_liveValuesReady?(m_live61850Values.value(m.masterPointId,false)?QStringLiteral("1"):QStringLiteral("0")):QStringLiteral("—");
    case RcdNo:return m.rcdPointId>0?QVariant(m.rcdPointNo):QVariant(QStringLiteral("—"));
    case RcdName:return m.rcdPointId>0?m.rcdPointName:QStringLiteral("未关联");
    case Child:return !r.childName.isEmpty()?r.childName
        :r.choices.isEmpty()?QStringLiteral("无子信号"):QStringLiteral("未选择");
    case Mapping:return r.mappingStatus;
    case Automatic:return automaticText(r);
    case Backend:return r.backendSummary;
    case Result:return r.status=="UNTESTED"?QStringLiteral("—"):statusText(r.status);
    case Reason:return problemText(r);
    case Polarity:return r.childMemberId?QStringLiteral("子信号直写")
        :m.rcdNegative==0?QStringLiteral("正极性"):m.rcdNegative==1?QStringLiteral("取反"):QStringLiteral("无效");
    case InputSequence:return r.childMemberId || m.rcdNegative==0?QStringLiteral("0→1→0")
        :m.rcdNegative==1?QStringLiteral("1→0→1"):QStringLiteral("—");
    case RcdReference:return m.rcdReference;case ScdReference:return m.scdReference;case Time:return r.time;
    }return {};
}
void StationAutoModel::load(QVector<StationAutoRow> rows,bool clearResults)
{
    if(clearResults)for(auto &row:rows)clearResult(row);
    for(const auto &row:rows){
        const int old=m_indexes.value(row.mapping.masterPointId,-1);
        if(old>=0 && m_rows[old].mapping.scdReference!=row.mapping.scdReference)
            m_live61850Values.remove(row.mapping.masterPointId);
    }
    beginResetModel();m_rows=std::move(rows);m_indexes.clear();m_idsByIoa.clear();m_passed=m_failed=m_received=0;
    for(int i=0;i<m_rows.size();++i){m_indexes.insert(m_rows[i].mapping.masterPointId,i);if(m_rows[i].mapping.masterIoa>0)m_idsByIoa[quint32(m_rows[i].mapping.masterIoa)].append(m_rows[i].mapping.masterPointId);count(m_rows[i],1);}
    endResetModel();
}
void StationAutoModel::resetLiveValues(const QVector<int> &channels)
{
    m_liveChannels=channels;std::sort(m_liveChannels.begin(),m_liveChannels.end());
    m_live104Values.clear();m_live61850Values.clear();m_liveValuesReady=true;
    if(!m_rows.isEmpty())emit dataChanged(index(0,Local104Value),index(m_rows.size()-1,Local61850Value));
}
void StationAutoModel::clearLiveValues()
{
    if(!m_liveValuesReady)return;
    m_liveValuesReady=false;m_liveChannels.clear();m_live104Values.clear();m_live61850Values.clear();
    if(!m_rows.isEmpty())emit dataChanged(index(0,Local104Value),index(m_rows.size()-1,Local61850Value));
}
void StationAutoModel::receiveLiveValue(int channel,quint32 ioa,bool value)
{
    if(!m_liveValuesReady || !m_liveChannels.contains(channel))return;
    for(int id:m_idsByIoa.value(ioa)){
        if(m_live104Values[id].value(channel,false)==value)continue;
        m_live104Values[id][channel]=value;const int row=m_indexes.value(id,-1);
        if(row>=0)emit dataChanged(index(row,Local104Value),index(row,Local104Value));
    }
}
void StationAutoModel::updateSimulatedValue(int masterId,bool value)
{
    if(!m_liveValuesReady || !m_indexes.contains(masterId) || m_live61850Values.value(masterId,false)==value)return;
    m_live61850Values[masterId]=value;const int row=m_indexes.value(masterId);
    emit dataChanged(index(row,Local61850Value),index(row,Local61850Value));
}
void StationAutoModel::count(const StationAutoRow &row,int delta)
{
    m_passed+=delta*(row.status=="PASS");m_received+=delta*(row.localStatus=="PASS");
    m_failed+=delta*(row.status=="FAIL" || row.status=="SKIP" || row.status=="TIMEOUT" || row.status=="UNKNOWN");
}
void StationAutoModel::updateRows(QVector<StationAutoRow> rows,bool clearResults)
{
    QVector<int> changed;
    for(auto &row:rows){
        const int i=m_indexes.value(row.mapping.masterPointId,-1);if(i<0)continue;
        if(m_rows[i].mapping.scdReference!=row.mapping.scdReference)m_live61850Values.remove(row.mapping.masterPointId);
        if(clearResults)clearResult(row);
        count(m_rows[i],-1);m_rows[i]=std::move(row);count(m_rows[i],1);changed.append(i);
    }
    std::sort(changed.begin(),changed.end());
    for(int n=0;n<changed.size();){
        const int first=changed[n];int last=first;
        while(++n<changed.size() && changed[n]<=last+1)last=changed[n];
        emit dataChanged(index(first,0),index(last,columnCount()-1));
    }
}
void StationAutoModel::checking(int id,const QString &stage)
{
    const int i=m_indexes.value(id,-1);if(i>=0){
        auto &row=m_rows[i];
        if(row.localStatus=="FAIL" || row.localStatus=="TIMEOUT" || row.localStatus=="SKIP" || row.localStatus=="UNKNOWN")return;
        count(row,-1);
        row.localStatus=row.status="SENDING";
        count(row,1);
        row.automaticSummary=stage=="INIT"?QStringLiteral("初始分位置分中")
            :stage=="BASELINE"?QStringLiteral("初始分位总召中"):stage=="ACTION"?QStringLiteral("合位校核中")
            :stage=="RESET"?QStringLiteral("分位校核中"):stage=="FINAL"?QStringLiteral("终态分位校核中"):QStringLiteral("执行中");
        emit dataChanged(index(i,0),index(i,columnCount()-1));return;
    }
}
QVariantMap StationAutoModel::statistics()const
{
    return {{"total",m_rows.size()},{"passed",m_passed},{"exceptions",m_failed},
        {"pending",m_rows.size()-m_passed-m_failed},{"received",m_received}};
}
bool StationAutoFilter::filterAcceptsRow(int row,const QModelIndex &)const
{
    const auto *model=qobject_cast<const StationAutoModel*>(sourceModel());if(!model)return false;
    const auto &r=model->row(row);
    if(m_problems && r.mappingReason.isEmpty() && r.frozenBlockReason.isEmpty() && !r.interruptedBeforeDispatch
        && !(r.localStatus=="UNTESTED" && !r.readinessReason.isEmpty())
        && (r.status=="PASS" || r.status=="UNTESTED" || r.status=="PENDING" || r.status=="SENDING"))return false;
    return m_search.isEmpty() || (r.mapping.masterPointName+' '+r.mapping.rcdPointName+' '
        +r.mapping.rcdReference+' '+r.mapping.scdReference+' '+r.childName).contains(m_search,Qt::CaseInsensitive);
}
