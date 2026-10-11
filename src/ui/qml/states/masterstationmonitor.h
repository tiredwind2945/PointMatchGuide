#pragma once
#include "ui/qml/models/masterstationvalues.h"
#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QDateTime>
#include <QHash>
#include <QFutureWatcher>
#include "pointmatch/masterstationsimulation/ui/masterstationpointimport.h"
class ImportPageState;
class NetworkPageState;
class MasterStationCommandState;
class MasterStationDiagnostics;

// Session-only latest values. This state does not produce acceptance verdicts.
class MasterStationMonitor final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject* diagnostics READ diagnostics CONSTANT)
    Q_PROPERTY(QObject* commands READ commands CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QString source READ source NOTIFY changed)
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
public:
    explicit MasterStationMonitor(ImportPageState *imports);
    ~MasterStationMonitor() override;
    QObject *commands() const;
    QObject *diagnostics() const;
    Q_INVOKABLE void operate(const QString &operation);
    bool loading() const { return m_loading; }
    QString source() const { return m_source; }
    QAbstractItemModel *table() { return &m_filter; }
    QString message() const { return m_message; }
    bool connected() const;
    int count() const { return m_model.rowCount(); }
    Q_INVOKABLE void clear();
    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE void filter(int type, const QString &text);
    Q_INVOKABLE void interrogate();
signals:
    void changed();
private:
    void receive(int type, quint32 ioa, const QString &value, quint8 quality, const QDateTime &timestamp);
    void synchronize();
    void tryLoadProject();
    MasterStationCommandState *m_commands;
    MasterStationDiagnostics *m_diagnostics;
    ImportPageState *m_imports;
    NetworkPageState *m_network;
    MasterStationValues m_model;
    QSortFilterProxyModel m_typeFilter;
    QSortFilterProxyModel m_filter;
    QString m_directory, m_endpoint, m_message, m_mode;
    int m_channel = -1;
    QFutureWatcher<MasterStationPointImportResult> m_loader;
    quint64 m_generation = 0, m_loadGeneration = 0;
    QString m_source;
    bool m_loading = false;
    bool m_reloadProject = false;
};
