#pragma once
#include "pointmatch/masterstationsimulation/store/preacceptancerepository.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include "projectdata/pointtypes.h"
#include <QFutureWatcher>
#include <QLockFile>
#include <QTimer>
#include <QMap>
#include <memory>
class ImportPageState;
class PreAcceptanceState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList resumableRuns READ resumableRuns NOTIFY changed)
    Q_PROPERTY(QVariantList soeRuns READ soeRuns NOTIFY changed)
    Q_PROPERTY(QString channelSummary READ channelSummary NOTIFY changed)
    Q_PROPERTY(QString alert READ alert NOTIFY changed)
    Q_PROPERTY(int comparisonWindowMs READ comparisonWindowMs NOTIFY changed)
    Q_PROPERTY(double ycTolerancePct READ ycTolerancePct NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool executing READ executing NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(QString startHint READ startHint NOTIFY changed)
    Q_PROPERTY(bool canConfirm READ canConfirm NOTIFY changed)
    Q_PROPERTY(bool canClearDisplay READ canClearDisplay NOTIFY changed)
    Q_PROPERTY(bool persistenceFailed READ persistenceFailed NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString counts READ counts NOTIFY changed)
    Q_PROPERTY(int exceptionCount READ exceptionCount NOTIFY changed)
    Q_PROPERTY(bool failuresOnly READ failuresOnly NOTIFY changed)
    Q_PROPERTY(QVariantList bayOptions READ bayOptions NOTIFY bayOptionsChanged)
    Q_PROPERTY(int selectedBay READ selectedBay NOTIFY changed)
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
    QString startHint() const;
    bool hasData() const { return m_ready && !m_basis.points.isEmpty(); }
    bool canConfirm() const;
    bool canClearDisplay() const;
    bool persistenceFailed() const { return m_persistenceFailed; }
    QString message() const { return m_message; }
    QString counts() const;
    int exceptionCount() const;
    bool failuresOnly() const { return m_failuresOnly; }
    QVariantList bayOptions() const { return m_filter.bayOptions(); }
    int selectedBay() const { return m_filter.bay(); }
    Q_INVOKABLE void setBayFilter(int bayId);
    QString channelSummary() const;
    QString alert() const { return m_alert; }
    int comparisonWindowMs() const { return m_windowMs; }
    double ycTolerancePct() const { return m_ycTolerance; }
    Q_INVOKABLE void configureComparison(int windowMs, double tolerancePct);
    QVariantMap selection() const;
    QAbstractItemModel* table() { return &m_filter; }
    Q_INVOKABLE void reload();
    Q_INVOKABLE void clearDisplay();
    Q_INVOKABLE void start();
    Q_INVOKABLE void resume(int runId);
    QVariantList resumableRuns() const;
    QVariantList soeRuns() const;
    Q_INVOKABLE void finish();
    Q_INVOKABLE void retrySave();
    Q_INVOKABLE void stopServices();
    Q_INVOKABLE void filter(int type, const QString& search, bool issues);
    Q_INVOKABLE void select(int row);
    Q_INVOKABLE void confirm(const QString& status, const QString& note);
    void commandObserved(
        int type, quint32 ioa, const QString& value, bool success, const QString& description);
signals:
    void bayOptionsChanged();
    void changed();

private:
    void startRun(int runId);
    void receive(PreAcceptanceEvent event);
    bool channelsReady() const;
    QVector<PreAcceptanceEvent> samples(quint64 key) const;
    void checkComparisons();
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
    QVector<MasterStationYxEvent> m_pendingSoeEvents;
    QVector<PreAcceptanceConfirmation> m_pendingConfirmations;
    QHash<quint64, PreAcceptanceEvent> m_latest;
    QHash<quint64, QMap<int, PreAcceptanceEvent>> m_channelLatest;
    QHash<quint64, QDateTime> m_deadlines;
    QTimer m_comparisonTimer;
    QString m_alert;
    quint64 m_alertPoint = 0;
    int m_windowMs = 1000;
    double m_ycTolerance = 0.1;
    QHash<quint64, PreAcceptanceConfirmation> m_confirmed;
    QHash<quint64, MasterPointRecord> m_points;
    QHash<quint64, int> m_updates;
    QFutureWatcher<PreAcceptanceSnapshot> m_reader;
    QFutureWatcher<PreAcceptanceCompletion> m_writer;
    PreAcceptanceWrite m_request;
    std::unique_ptr<QLockFile> m_lock;
    quint64 m_generation = 0, m_readGeneration = 0, m_selected = 0;
    int m_sequence = 0;
    QDateTime m_soeCaptureStartedAt;
    int m_filterType = PointType::YX;
    bool m_loading = false, m_ready = false, m_writing = false, m_starting = false, m_stopping = false,
         m_persistenceFailed = false, m_stopServices = false, m_failuresOnly = false;
    bool m_soeCapturing = false;
    QString m_message, m_finishState, m_operatorName, m_search;
};
