#pragma once
#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QDateTime>
#include <QHash>
#include <QFutureWatcher>
#include <QUrl>
#include "pointmatch/masterstationsimulation/ui/masterstationpointimport.h"
class ImportPageState;
class NetworkPageState;
class MasterStationCommandState;
class MasterStationDiagnostics;

// Value-only model; protocol subscriptions belong to the page state below.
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
    Q_INVOKABLE void loadProjectPointTable(int fileType = 0);
    Q_INVOKABLE void loadPointTable(const QUrl &file);
    QAbstractItemModel *table() { return &m_filter; }
    QString message() const { return m_message; }
    bool connected() const;
    int count() const { return m_model.rowCount(); }
    Q_INVOKABLE void clear();
    Q_INVOKABLE void search(const QString &text);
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
    QSortFilterProxyModel m_filter;
    QString m_directory, m_endpoint, m_message, m_mode;
    int m_channel = -1;
    QFutureWatcher<MasterStationPointImportResult> m_loader;
    quint64 m_generation = 0, m_loadGeneration = 0;
    QString m_source, m_pendingSource;
    bool m_loading = false;
    bool m_projectLoad = false, m_reloadProject = false;
    int m_projectType = 0;
};
