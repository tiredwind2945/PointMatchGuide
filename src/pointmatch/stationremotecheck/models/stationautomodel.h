#pragma once
#include "pointmatch/stationremotecheck/core/stationautosummary.h"
#include <QAbstractTableModel>
#include <QSortFilterProxyModel>

class StationAutoModel final : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column { MasterNo, MasterName, Local104Value, Local61850Value, RcdNo, RcdName, Child, Mapping, Automatic,
                  Backend, Result, Reason, Polarity, InputSequence, RcdReference,
                  ScdReference, Time, ColumnCount };
    explicit StationAutoModel(QObject *parent=nullptr):QAbstractTableModel(parent){}
    int rowCount(const QModelIndex &parent={})const override{return parent.isValid()?0:m_rows.size();}
    int columnCount(const QModelIndex &parent={})const override{return parent.isValid()?0:ColumnCount;}
    QVariant data(const QModelIndex &,int role=Qt::DisplayRole)const override;
    QVariant headerData(int,Qt::Orientation,int role=Qt::DisplayRole)const override;
    QHash<int,QByteArray> roleNames()const override;
    void load(QVector<StationAutoRow> rows,bool clearResults=false);
    void updateRows(QVector<StationAutoRow> rows,bool clearResults=false);
    void checking(int masterId,const QString &stage);
    void resetLiveValues(const QVector<int> &channels);
    void clearLiveValues();
    void receiveLiveValue(int channel, quint32 ioa, bool value);
    void updateSimulatedValue(int masterId, bool value);
    const StationAutoRow &row(int index)const;
    int rowForPoint(int masterId)const{return m_indexes.value(masterId,-1);}
    QVariantMap statistics()const;
private:
    void count(const StationAutoRow &row,int delta);
    QVector<StationAutoRow> m_rows;
    QHash<int,int> m_indexes;
    QHash<quint32,QVector<int>> m_idsByIoa;
    QHash<int,QHash<int,bool>> m_live104Values;
    QHash<int,bool> m_live61850Values;
    QVector<int> m_liveChannels;
    bool m_liveValuesReady=false;
    int m_passed=0,m_failed=0,m_received=0;
};
class StationAutoFilter final : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    explicit StationAutoFilter(QObject *parent=nullptr):QSortFilterProxyModel(parent){}
    void filter(const QString &search,bool problems){m_search=search.trimmed();m_problems=problems;invalidateFilter();}
    bool problemsOnly()const{return m_problems;}
protected:
    bool filterAcceptsRow(int,const QModelIndex &)const override;
private:
    QString m_search;
    bool m_problems=false;
};
