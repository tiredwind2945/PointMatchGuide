#pragma once
#include "pointmatch/masterstationsimulation/store/preacceptancerepository.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include <QFutureWatcher>
#include <QLockFile>
#include <memory>
class ImportPageState;
class PreAcceptanceState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(bool canConfirm READ canConfirm NOTIFY changed)
    Q_PROPERTY(bool persistenceFailed READ persistenceFailed NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString counts READ counts NOTIFY changed)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY changed)
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
public:
    explicit PreAcceptanceState(ImportPageState* imports, PointMatchTransport* transport = nullptr);
    ~PreAcceptanceState() override;
    bool ready() const { return m_ready; }
    bool active() const { return m_run.id > 0; }
    bool busy() const { return m_loading || executing(); }
    bool executing() const { return active() || m_writing; }
    bool canStart() const;
    bool hasData() const { return m_ready && !m_basis.points.isEmpty(); }
    bool canConfirm() const;
    bool persistenceFailed() const { return m_persistenceFailed; }
    QString message() const { return m_message; }
    QString counts() const;
    QVariantMap selection() const;
    QAbstractItemModel* table() { return &m_filter; }
    Q_INVOKABLE void reload();
    Q_INVOKABLE void start();
    Q_INVOKABLE void finish();
    Q_INVOKABLE void retrySave();
    Q_INVOKABLE void stopServices();
    Q_INVOKABLE void filter(int type, const QString& search, bool issues);
    Q_INVOKABLE void select(int row);
    Q_INVOKABLE void confirm(const QString& status, const QString& note);
    void commandObserved(
        int type, quint32 ioa, const QString& value, bool success, const QString& description);
signals:
    void changed();

private:
    void receive(PreAcceptanceEvent event);
    void populate(const QVector<MasterPointRecord>& points);
    void update(quint64 key);
    void flush();
    void requestFinish(const QString& state);
    ImportPageState* m_imports;
    PointMatchTransport* m_transport;
    PointMatchTableModel m_model;
    PointMatchTableFilter m_filter;
    PreAcceptanceSnapshot m_basis;
    PreAcceptanceRun m_run;
    QVector<PreAcceptanceEvent> m_pendingEvents;
    QVector<PreAcceptanceConfirmation> m_pendingConfirmations;
    QHash<quint64, PreAcceptanceEvent> m_latest;
    QHash<quint64, PreAcceptanceConfirmation> m_confirmed;
    QHash<quint64, MasterPointRecord> m_points;
    QHash<quint64, int> m_updates;
    QFutureWatcher<PreAcceptanceSnapshot> m_reader;
    QFutureWatcher<PreAcceptanceCompletion> m_writer;
    PreAcceptanceWrite m_request;
    std::unique_ptr<QLockFile> m_lock;
    quint64 m_generation = 0, m_readGeneration = 0, m_selected = 0;
    int m_sequence = 0;
    bool m_loading = false, m_ready = false, m_writing = false, m_starting = false, m_stopping = false,
         m_persistenceFailed = false, m_stopServices = false;
    QString m_message, m_finishState;
};
