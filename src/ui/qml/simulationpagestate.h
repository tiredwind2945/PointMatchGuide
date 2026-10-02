#pragma once
#include "pointmatch/stationremotecheck/models/stationremotetablemodel.h"
#include "pointmatch/stationremotecheck/store/stationremotecheckrepository.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckengine.h"
#include <QFutureWatcher>
#include <QLockFile>
class ImportPageState;
class QmlPointMatchTransport;
class BackendVerificationState;
class SimulationPageState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject* backend READ backend CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool supported READ supported NOTIFY changed)
    Q_PROPERTY(bool channel104Ready READ channel104Ready NOTIFY changed)
    Q_PROPERTY(bool serverReady READ serverReady NOTIFY changed)
    Q_PROPERTY(bool receiverReady READ receiverReady NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(bool requiresTestValue READ requiresTestValue NOTIFY changed)
    Q_PROPERTY(QString startHint READ startHint NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString counts READ counts NOTIFY changed)
    Q_PROPERTY(QVariantMap columnFilters READ columnFilters NOTIFY changed)
    Q_PROPERTY(int visibleSelectionState READ visibleSelectionState NOTIFY changed)
    Q_PROPERTY(QString progress READ progress NOTIFY changed)
    Q_PROPERTY(QString details READ details NOTIFY changed)
    Q_PROPERTY(QStringList events READ events NOTIFY changed)
public:
    explicit SimulationPageState(ImportPageState *imports, QObject *parent = nullptr, PointMatchTransport *transport = nullptr);
    ~SimulationPageState() override;
    QAbstractItemModel *table() { return &m_filter; }
    QObject *backend() const;
    bool busy() const;
    bool loading() const { return m_loading; }
    bool running() const { return m_engine && m_engine->isRunning(); }
    bool paused() const { return running() && m_engine->isPaused(); }
    bool ready() const { return m_ready; }
    bool supported() const;
    bool channel104Ready() const;
    bool serverReady() const;
    bool receiverReady() const;
    bool canStart() const;
    bool hasData() const;
    bool requiresTestValue() const;
    QString startHint() const;
    QString message() const { return m_message; }
    QString counts() const;
    int visibleSelectionState() const;
    QVariantMap columnFilters() const;
    QString progress() const;
    QString details() const { return m_details; }
    QStringList events() const { return m_events; }
    Q_INVOKABLE void filter(int type, const QString &scope, const QString &search, bool failedOnly);
    Q_INVOKABLE void setColumnFilter(int column, const QString &text);
    Q_INVOKABLE void clearColumnFilters();
    Q_INVOKABLE void selectRow(int row, bool selected);
    Q_INVOKABLE void toggleVisible();
    Q_INVOKABLE void showDetails(int row);
    Q_INVOKABLE void start(const QString &testValue, int intervalMs);
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void stopServices();
signals:
    void changed();
private:
    void event(const QString &text);
    QVector<int> selectedMappingIds() const;
    BackendVerificationState *m_backend;
    ImportPageState *m_imports;
    PointMatchTransport *m_transport;
    QmlPointMatchTransport *m_protocol = nullptr;
    StationRemoteTableModel m_model;
    StationRemoteFilter m_filter;
    StationRemoteCheckSnapshot m_snapshot;
    QFutureWatcher<StationRemoteCheckSnapshot> m_loader;
    std::unique_ptr<StationRemoteCheckEngine> m_engine;
    std::unique_ptr<QLockFile> m_lock;
    QString m_message, m_progress, m_details;
    QStringList m_events;
    bool m_loading = false, m_ready = false;
    quint64 m_generation = 0, m_readGeneration = 0;
    int m_pass = 0, m_fail = 0;
    int m_roundTotal = 0;
};
