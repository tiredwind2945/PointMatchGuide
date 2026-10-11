#pragma once
#include "ui/qml/models/masterstationlogmodel.h"
#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QDateTime>
#include <deque>

class ImportPageState;
class NetworkPageState;


class MasterStationDiagnostics final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int dropped READ dropped NOTIFY changed)
public:
    explicit MasterStationDiagnostics(ImportPageState *imports, QObject *parent);
    QAbstractItemModel *table() { return &m_filter; }
    int count() const { return m_model.rowCount(); }
    int dropped() const { return m_model.dropped(); }
    Q_INVOKABLE void filter(const QString &kind, const QString &search);
    Q_INVOKABLE void clear();
signals:
    void changed();
private:
    bool supported() const;
    void synchronize();
    ImportPageState *m_imports;
    NetworkPageState *m_network;
    MasterStationLogModel m_model;
    MasterStationLogFilter m_filter;
    QString m_session;
};
