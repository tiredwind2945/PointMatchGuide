#pragma once
#include <QAbstractTableModel>
#include "report/reporttypes.h"
class PointMatchReportModel final : public QAbstractTableModel {
    Q_OBJECT
public:
    explicit PointMatchReportModel(QObject *parent=nullptr);
    int rowCount(const QModelIndex &parent={})const override;
    int columnCount(const QModelIndex &parent={})const override;
    QVariant data(const QModelIndex &index,int role=Qt::DisplayRole)const override;
    QVariant headerData(int section,Qt::Orientation orientation,int role)const override;
    QHash<int,QByteArray> roleNames()const override;
    void setReport(const ReportData &data);
    void filter(int status,const QString &type,const QString &search);
    QString details(int row)const;
private:
    void rebuild();
    QStringList headers()const;
    QStringList cells(const ReportRow &row)const;
    ReportData m_data;
    QVector<int> m_visible;
    int m_status=0;
    QString m_type,m_search;
};
