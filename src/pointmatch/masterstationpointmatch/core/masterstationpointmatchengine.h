#pragma once

#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include "masterstationmappingpolicy.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QTimer>
#include <QVariant>
#include <QVector>

/// 主厂站自动对点单点处理结果。
struct MasterStationPointMatchResult
{
    quint64 sequence = 0;
    quint64 retryOfSequence = 0;
    int mappingId = 0;
    int masterPointId = 0;
    int childMemberId = 0;
    quint32 ioa = 0;
    int pointType = 0;
    QString pointName;
    QString iedName;
    QString reference;
    QString receivedValue;
    QString convertedValue;
    quint8 quality = 0;
    QDateTime timestamp;
    QString status;
    QString reason;
};

/// 主厂站自动对点业务引擎。
///
/// 职责仅为 104 接收事件到 61850 模拟值的映射与转发，不依赖任何界面控件。
class MasterStationPointMatchEngine final : public QObject
{
    Q_OBJECT
public:
    enum class FinishReason { UserStopped, ChannelInterrupted, UpdateTimedOut, QueueOverflow };
    Q_ENUM(FinishReason)

    explicit MasterStationPointMatchEngine(PointMatchTransport *transport,
                                    QObject *parent = nullptr,
                                    int communicationRecoveryTimeoutMs = 30000);

    void setMappings(const QVector<PointMappingRecord> &mappings);
    /// Add this offset to incoming wire IOAs before matching the master table.
    void setIoaOffset(int offset);
    void setRoutes(const QVector<MasterStationRoute> &routes,
                   const QVector<MasterPointRecord> &masterPoints = {});
    void setTaskScope(const QSet<int> &masterPointIds);
    void clearTaskScope();
    bool start(QString *error = nullptr, quint64 lastSequence = 0);
    /// A confirmed disabled Gate in the frozen scope permits receiving its recovery value.
    bool canStartWithoutReceivers() const;
    bool canStartWithoutReceivers(const QSet<int> &masterPointIds) const;
    bool retryResult(const MasterStationPointMatchResult &result, QString *error = nullptr);
    void pause();
    void resume();
    /// Stop accepting samples; an unsettled atomic update is recorded as unknown after the grace period.
    void stop(FinishReason reason = FinishReason::UserStopped);

    bool isRunning() const { return m_running; }
    bool isPaused() const { return m_paused; }
    bool isStopping() const { return m_stopping; }
    bool hasUnsettledUpdate() const { return m_unsettledRequest != 0; }
    int validMappingCount() const { return m_validMappingCount; }

signals:
    void stateChanged(const QString &state);
    /// A uniquely identified table point was accepted; forwarding may still be pending.
    void pointReceived(int masterPointId);
    void pointProcessed(const MasterStationPointMatchResult &result);
    /// All accepted samples have results; an outstanding update may remain unknown until its receipt.
    void finished(MasterStationPointMatchEngine::FinishReason reason);
    void unsettledUpdateFinished(quint64 requestId, PointMatchTransport::UpdateResult outcome);

private:
    struct PendingPoint
    {
        MasterStationPointMatchResult result;
        QVariant value;
        quint8 targetQuality = 0;
        bool dispatchable = false;
        bool communicationControl = false;
    };
    void processYX(quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp,
                   const QDateTime &receivedAt);
    void processYC(quint32 ioa, float value, quint8 quality, const QDateTime &timestamp,
                   const QDateTime &receivedAt);
    PendingPoint prepare(quint32 ioa, int pointType, const QString &value, quint8 quality,
                         const QDateTime &timestamp, const QDateTime &receivedAt);
    void enqueue(PendingPoint point);
    void queueDispatch();
    void dispatchNext();
    void onUpdateFinished(quint64 requestId, PointMatchTransport::UpdateResult outcome);
    void settleStoppedPoints();
    void publish(const MasterStationPointMatchResult &result);
    void finishRun();
    bool inTaskScope(int masterPointId) const;
    bool hasConfirmedDisabledCommunication(const QSet<int> *masterPointIds) const;
    bool communicationInterruptionExpected(const QString &iedName) const;
    bool sessionInterruptionExpected(const QString &iedName, const QString &leg) const;
    void checkChannels();
    void expectCommunicationRecovery(const QString &iedName);
    QVector<MasterStationRoute> findRoutes(quint32 ioa, int pointType) const;
    static quint64 mappingKey(quint32 ioa, int pointType);

    PointMatchTransport *m_transport = nullptr;
    QHash<quint64, QVector<MasterStationRoute>> m_mappingIndex;
    QHash<quint64, QVector<MasterStationRoute>> m_routeCandidates;
    QHash<quint64, QVector<MasterPointRecord>> m_masterIndex;
    QSet<quint64> m_conflictingSources;
    bool m_running = false;
    bool m_paused = false;
    bool m_stopping = false;
    bool m_dispatching = false;
    bool m_completing = false;
    bool m_finishing = false;
    bool m_dispatchQueued = false;
    FinishReason m_finishReason = FinishReason::UserStopped;
    QQueue<PendingPoint> m_pendingPoints;
    PendingPoint m_currentPoint;
    quint64 m_pendingRequest = 0;
    quint64 m_unsettledRequest = 0;
    QTimer m_interruptTimer;
    quint64 m_runGeneration = 0;
    int m_validMappingCount = 0;
    int m_ioaOffset = 0;
    quint64 m_sequence = 0;
    bool m_hasTaskScope = false;
    QSet<int> m_taskScope;
    QHash<int, quint64> m_latestAcceptedSequence;
    QSet<QString> m_disabledCommunication;
    QHash<QString, QPair<QString, int>> m_observedIedReferences;
    QHash<QString, QPair<QString, QString>> m_observedSessions;
    QHash<QString, quint64> m_recoveringIeds;
    quint64 m_recoverySequence = 0;
    int m_communicationRecoveryTimeoutMs = 30000;
};
