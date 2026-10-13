#pragma once
#include "pointmatch/stationremotecheck/core/backendverificationtypes.h"
#include <QAbstractTableModel>
class BackendVerificationModel final : public QAbstractTableModel
{
    Q_OBJECT
public:
    explicit BackendVerificationModel(QObject *parent=nullptr);
    int rowCount(const QModelIndex &parent={})const override;
    int columnCount(const QModelIndex &parent={})const override;
    QVariant data(const QModelIndex &,int role=Qt::DisplayRole)const override;
    QVariant headerData(int,Qt::Orientation,int role=Qt::DisplayRole)const override;
    QHash<int,QByteArray> roleNames()const override;
    void setSnapshot(const BackendVerificationSnapshot &snapshot);
    void appendCapture(const BackendVerificationSnapshot &metadata, const QVector<MasterStationYxEvent> &events);
    void setView(int view,const QString &search,bool problemsOnly);
    QString details(int row)const;
private:
    void rebuild();
    QStringList cells(int row)const;
    bool acceptsRow(int row)const;
    BackendVerificationSnapshot m_snapshot;
    QVector<int> m_visible;
    int m_view=0;
    QString m_search;
    bool m_problems=false;
};
