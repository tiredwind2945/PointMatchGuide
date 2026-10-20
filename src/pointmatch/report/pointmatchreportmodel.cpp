#include "pointmatchreportmodel.h"
namespace {
bool masterUnexecuted(const QString &mode,const QString &status){
    return mode=="master_station_point_match" && (status=="PAUSED" || status=="CANCELLED" || status=="NOT_RECEIVED" || status=="PENDING");
}
}
QStringList PointMatchReportModel::headers()const{
    if(m_data.backendLog.sourceKind=="STATION_AUTO_YX")return {"104 IOA","主站点名","类型","预期状态","104 接收检查","本轮核对结论","问题说明","判定时间"};
    if(m_data.mode=="master_station_point_match")return {"104 IOA","主站点名","类型","转换值","104接收值","本地模型状态","说明","执行时间"};
    if(m_data.mode=="master_station_simulation")return {"104 IOA","主站点名","类型","变比转换值","接收/命令值","人工结论","现场说明","协议时标"};
    if(m_data.mode=="sequence_forwarding")return {"RCD点号","RCD点名","类型","发送值","接收值","本地模型状态","说明","执行时间"};
    return {"IOA","点名","类型","测试值","实收值","本地执行结果","异常原因","执行时间"};
}
PointMatchReportModel::PointMatchReportModel(QObject*p):QAbstractTableModel(p){}
int PointMatchReportModel::rowCount(const QModelIndex&p)const{return p.isValid()?0:m_visible.size();}
int PointMatchReportModel::columnCount(const QModelIndex&p)const{return p.isValid()?0:headers().size();}
QHash<int,QByteArray> PointMatchReportModel::roleNames()const{return {{Qt::DisplayRole,"display"}};}
QVariant PointMatchReportModel::headerData(int s,Qt::Orientation o,int r)const{return o==Qt::Horizontal&&r==Qt::DisplayRole?headers().value(s):QVariant();}
QStringList PointMatchReportModel::cells(const ReportRow&r)const{
    QString status;
    if(masterUnexecuted(m_data.mode,r.status))status=r.status=="PAUSED"?QStringLiteral("暂停未转发"):r.status=="CANCELLED"?QStringLiteral("取消未转发"):r.status=="PENDING"?QStringLiteral("待处理"):QStringLiteral("未收到");
    else status=(r.status=="PASS" || r.status=="UPDATED" || r.status=="COMPLETED")?(r.status=="PASS"?QStringLiteral("通过"):QStringLiteral("模型已更新")):r.status=="TIMEOUT"?QStringLiteral("超时"):r.status=="UNTESTED"?QStringLiteral("未测"):QStringLiteral("异常");
    return {QString::number(r.ioa),r.name,r.type,(m_data.mode=="master_station_point_match" || m_data.mode=="master_station_simulation")?r.converted:r.sent,r.recv,status,r.reason,r.testTime};
}
QVariant PointMatchReportModel::data(const QModelIndex&i,int role)const{if(!i.isValid()||i.row()>=m_visible.size()||role!=Qt::DisplayRole)return {};return cells(m_data.rows[m_visible[i.row()]]).value(i.column());}
void PointMatchReportModel::setReport(const ReportData&d){beginResetModel();m_data=d;rebuild();endResetModel();}
void PointMatchReportModel::filter(int status,const QString&type,const QString&search){if(status<0||status>2)return;beginResetModel();m_status=status;m_type=type;m_search=search.trimmed();rebuild();endResetModel();}
void PointMatchReportModel::rebuild(){m_visible.clear();for(int i=0;i<m_data.rows.size();++i){const auto&r=m_data.rows[i];if(m_status==1&&(masterUnexecuted(m_data.mode,r.status) || r.status=="PASS" || r.status=="UPDATED" || r.status=="COMPLETED"))continue;if(m_status==2&&!(r.status=="PASS" || r.status=="UPDATED" || r.status=="COMPLETED"))continue;if(!m_type.isEmpty()&&r.type!=m_type)continue;if(!m_search.isEmpty()&&!cells(r).join(' ').contains(m_search,Qt::CaseInsensitive))continue;m_visible.append(i);}}
QString PointMatchReportModel::details(int index)const{
    if(index<0||index>=m_visible.size())return {};const auto&r=m_data.rows[m_visible[index]];const auto values=cells(r);QStringList out;
    if(m_data.backendLog.sourceKind=="STATION_AUTO_YX"){
        out<<QStringLiteral("【本点结论】")
            <<QStringLiteral("本轮核对结论：")+values.value(5)
            <<QStringLiteral("问题说明：")+(r.reason.isEmpty()?QStringLiteral("无"):r.reason)
            <<QStringLiteral("104 接收检查：")+r.recv
            <<QStringLiteral("后台日志核对：")+r.backendStatus
            <<QString()<<QStringLiteral("【点位与任务】")
            <<QStringLiteral("主站点名：")+r.name<<QStringLiteral("104 IOA：")+QString::number(r.ioa)
            <<QStringLiteral("引用：")+r.ref<<QStringLiteral("预期状态：")+r.sent
            <<QStringLiteral("本轮任务：")+m_data.backendLog.sourceRunId
            <<QStringLiteral("判定时间：")+r.testTime
            <<QStringLiteral("操作员：")+r.acceptorName
            <<QString()<<QStringLiteral("【阶段与通道证据】")+QStringLiteral("\n")+r.channelResults;
        return out.join('\n');
    }
    for(int i=0;i<values.size();++i)out.append(headers()[i]+QStringLiteral("：")+values[i]);
    if(m_data.mode=="master_station_simulation")out<<QStringLiteral("104品质：")+r.quality<<QStringLiteral("变比转换值：")+r.converted;
    if(m_data.mode=="master_station_point_match")out<<QStringLiteral("IED：")+r.ied<<QStringLiteral("104 品质：")+r.quality;
    out<<QStringLiteral("引用：")+r.ref<<QStringLiteral("动作时间：")+r.actionTime<<QStringLiteral("复归时间：")+r.resetTime<<QStringLiteral("验收时间：")+r.acceptanceTime<<QStringLiteral("验收人：")+r.acceptorName<<QStringLiteral("通道结果：")+r.channelResults;
    if(m_data.mode=="station_remote_check" || m_data.mode=="master_station_point_match"){
        out<<QStringLiteral("SOE 专项结论：")+m_data.soe.status<<QStringLiteral("SOE 来源：")+m_data.soe.sourceKind+" / "+m_data.soe.sourceRunId;
        if(r.backendStatus.isEmpty())out<<QStringLiteral("本点未绑定专项结果；专项事件请按独立来源批次查看。");
        else out<<QStringLiteral("本点 SOE 汇总：")+r.backendStatus<<QStringLiteral("后台对象：")+r.backendObject<<QStringLiteral("后台动作：")+r.backendAction<<QStringLiteral("后台时间：")+r.backendTime;
    }
    return out.join('\n');
}
