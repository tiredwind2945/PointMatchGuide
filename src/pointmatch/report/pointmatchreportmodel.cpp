#include "pointmatchreportmodel.h"
namespace {const QStringList headers={"IOA","点名","类型","测试值","实收值","结果","异常原因","执行时间"};}
PointMatchReportModel::PointMatchReportModel(QObject*p):QAbstractTableModel(p){}
int PointMatchReportModel::rowCount(const QModelIndex&p)const{return p.isValid()?0:m_visible.size();}
int PointMatchReportModel::columnCount(const QModelIndex&p)const{return p.isValid()?0:headers.size();}
QHash<int,QByteArray> PointMatchReportModel::roleNames()const{return {{Qt::DisplayRole,"display"}};}
QVariant PointMatchReportModel::headerData(int s,Qt::Orientation o,int r)const{return o==Qt::Horizontal&&r==Qt::DisplayRole?headers.value(s):QVariant();}
QStringList PointMatchReportModel::cells(const ReportRow&r)const{return {QString::number(r.ioa),r.name,r.type,r.sent,r.recv,r.status=="PASS"?QStringLiteral("通过"):r.status=="TIMEOUT"?QStringLiteral("超时"):QStringLiteral("异常"),r.reason,r.testTime};}
QVariant PointMatchReportModel::data(const QModelIndex&i,int role)const{if(!i.isValid()||i.row()>=m_visible.size()||role!=Qt::DisplayRole)return {};return cells(m_data.rows[m_visible[i.row()]]).value(i.column());}
void PointMatchReportModel::setReport(const ReportData&d){beginResetModel();m_data=d;rebuild();endResetModel();}
void PointMatchReportModel::filter(int status,const QString&type,const QString&search){if(status<0||status>2)return;beginResetModel();m_status=status;m_type=type;m_search=search.trimmed();rebuild();endResetModel();}
void PointMatchReportModel::rebuild(){m_visible.clear();for(int i=0;i<m_data.rows.size();++i){const auto&r=m_data.rows[i];if(m_status==1&&r.status=="PASS")continue;if(m_status==2&&r.status!="PASS")continue;if(!m_type.isEmpty()&&r.type!=m_type)continue;if(!m_search.isEmpty()&&!cells(r).join(' ').contains(m_search,Qt::CaseInsensitive))continue;m_visible.append(i);}}
QString PointMatchReportModel::details(int index)const{
    if(index<0||index>=m_visible.size())return {};const auto&r=m_data.rows[m_visible[index]];const auto values=cells(r);QStringList out;
    for(int i=0;i<values.size();++i)out.append(headers[i]+QStringLiteral("：")+values[i]);
    out<<QStringLiteral("引用：")+r.ref<<QStringLiteral("动作时间：")+r.actionTime<<QStringLiteral("复归时间：")+r.resetTime<<QStringLiteral("验收时间：")+r.acceptanceTime<<QStringLiteral("验收人：")+r.acceptorName<<QStringLiteral("通道结果：")+r.channelResults;
    return out.join('\n');
}
