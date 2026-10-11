#pragma once
#include "pointmatch/masterstationsimulation/ui/masterstationpointimport.h"
#include <QAbstractListModel>
#include <QDateTime>
#include <QHash>

class MasterStationValues final : public QAbstractListModel
{
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    bool receive(int type, quint32 ioa, const QString &value, quint8 quality, const QDateTime &timestamp);
    void clear();
    void replace(const QVector<MasterStationPointDefinition> &points);
private:
    struct Row { int type; quint32 ioa; QString value; quint8 quality; QDateTime timestamp; quint64 updates; QString name; };
    QVector<MasterStationPointDefinition> m_definitions;
    QVector<Row> m_rows;
    QHash<quint64, int> m_indexes;
};
