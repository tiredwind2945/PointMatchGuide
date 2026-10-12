#pragma once
#include "pointmatch/masterstationpointmatch/store/masterstationrepository.h"
#include "pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include <QFutureWatcher>
#include <QLockFile>
#include <QSet>
#include <memory>
class ImportPageState;
class QmlPointMatchTransport;
class MasterStationPointMatchState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool executing READ executing NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(bool stopping READ stopping NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(QString startHint READ startHint NOTIFY changed)
    Q_PROPERTY(bool canStop READ canStop NOTIFY changed)
    Q_PROPERTY(bool persistenceFailed READ persistenceFailed NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString counts READ counts NOTIFY changed)
    Q_PROPERTY(int exceptionCount READ exceptionCount NOTIFY changed)
    Q_PROPERTY(bool failuresOnly READ failuresOnly NOTIFY changed)
public:
    explicit MasterStationPointMatchState(ImportPageState* imports, PointMatchTransport* transport = nullptr);
    ~MasterStationPointMatchState() override;
    QAbstractItemModel* table() { return &m_filter; }
    bool ready() const { return m_ready; }
    bool busy() const { return m_loading || m_writing || m_bindingWriting || m_runId > 0 || running(); }
    bool executing() const { return m_writing || m_runId > 0 || running(); }
    bool running() const { return m_engine.isRunning(); }
    bool paused() const { return m_engine.isPaused(); }
    bool stopping() const { return m_stopping || m_engine.isStopping(); }
    bool canStart() const;
    QString startHint() const;
    bool canStop() const { return (m_runId > 0 && m_persistenceFailed && !m_writing)
        || (!stopping() && (running() || (m_runId > 0 && !m_writing))); }
    bool persistenceFailed() const { return m_persistenceFailed; }
    QString message() const { return m_message; }
    QString counts() const;
    int exceptionCount() const;
    bool failuresOnly() const { return m_failuresOnly; }
    Q_INVOKABLE void reload();
    Q_INVOKABLE void start();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void stopServices();
    Q_INVOKABLE void filter(int type, const QString& search, bool failuresOnly);
    Q_INVOKABLE int visibleRowForPoint(int masterPointId) const;
    Q_INVOKABLE void selectChild(int row, int choice);
signals:
    void changed();
    void pointReceived(int masterPointId);
    void resultsSaved();

private:
    QString startBlockReason() const;
    void populate();
    bool apply(const MasterStationPointMatchResult& result);
    void countResult(const MasterStationPointMatchResult& result);
    void flush();
    bool supported() const;
    ImportPageState* m_imports;
    PointMatchTransport* m_transport;
    QmlPointMatchTransport* m_protocol;
    MasterStationPointMatchEngine m_engine;
    PointMatchTableModel m_model;
    PointMatchTableFilter m_filter;
    QVector<PointMatchTableRow> m_rowsBeforeStart;
    MasterStationSnapshot m_snapshot;
    QHash<QString, QStringList> m_rowsByAddress;
    QHash<int, int> m_sourceRowByMasterId;
    MasterStationWrite m_request;
    QFutureWatcher<MasterStationSnapshot> m_reader;
    QFutureWatcher<MasterStationWriteResult> m_writer;
    QFutureWatcher<QString> m_bindingWriter;
    QVector<MasterStationPointMatchResult> m_pending;
    std::unique_ptr<QLockFile> m_lock;
    QSet<int> m_receivedPointIds;
    QSet<int> m_receivedPointIdsBeforeStart;
    int m_runId = 0, m_received = 0;
    int m_receivedBeforeStart = 0;
    int m_filterType = PointType::YX;
    quint64 m_generation = 0, m_readGeneration = 0;
    bool m_ready = false, m_loading = false, m_writing = false, m_bindingWriting = false,
         m_starting = false, m_stopServices = false,
         m_stopping = false, m_persistenceFailed = false, m_failuresOnly = false;
    QString m_message, m_finishState;
};
