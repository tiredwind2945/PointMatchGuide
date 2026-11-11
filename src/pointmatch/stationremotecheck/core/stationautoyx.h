#pragma once

#include "pointmatch/common/core/pointmatchtransport.h"
#include "store/pointdata/pointdatarecords.h"
#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <QTimer>

struct StationAutoYxPoint {
    PointMappingRecord mapping;
    int childMemberId = 0;
    bool input = false; // Input which produces the initial output 0.
    bool expected = false;
    bool initialOutput = false;
    QString error;
};
struct StationAutoYxResult {
    int masterId = 0;
    QString status, sent, received, reason;
    QString stage;
    QDateTime startedAt, finishedAt;
};
Q_DECLARE_METATYPE(StationAutoYxResult)

struct StationAutoYxProgress {
    QString stage;
    int total = 0, initialized = 0, processed = 0;
    int currentPointId = 0;
    int currentPointNo = 0;
    QString currentPointName;
};

// Output sequence: initialize every executable point to 0, verify the baseline,
// then perform each point's 1 -> 0 cycle and verify the final all-zero state.
class StationAutoYx final : public QObject
{
    Q_OBJECT
public:
    static constexpr int DefaultInterrogationTimeoutMs = 30000;
    explicit StationAutoYx(PointMatchTransport *transport, QObject *parent = nullptr);
    // A null transport validates static routing without reading live model values.
    static QVector<StationAutoYxPoint> prepare(const QVector<PointMappingRecord> &, PointMatchTransport *,
                                              const QHash<int, int> &childMembers = {});
    bool start(const QVector<StationAutoYxPoint> &, const QVector<int> &channels, int intervalMs, int timeoutMs,
               int interrogationTimeoutMs = DefaultInterrogationTimeoutMs);
    bool active() const { return m_active; }
    bool paused() const { return m_paused; }
    bool pausing() const { return m_pauseRequested && !m_paused && !m_finishing && m_active; }
    bool finishing() const { return m_active && m_finishing && !m_stopping; }
    QString phase() const;
    StationAutoYxProgress progress() const;
    void pause();
    void resume();
    void finishSending();
    void stop(const QString &reason = {});
    void prepareForTeardown();
signals:
    void stageStarted(int masterId, const QString &stage);
    void dispatched(int masterId, bool input, bool expected, const QString &stage);
    void sampleCaptured(const PointMatchSoeSample &sample, const QString &stage);
    void resultReady(const StationAutoYxResult &result);
    void finished(bool completed, const QString &reason);
    void changed();
private:
    enum class Phase { Initializing, Baseline, Action, Reset, Final };
    QString stageName() const;
    bool channelsReady() const;
    void advance();
    void schedule(int delayMs);
    void write(int index, bool output);
    void receive(const PointMatchSoeSample &sample);
    void settleWrite(const QString &status, const QString &reason = {});
    void beginInterrogation(Phase phase);
    void settleInterrogation(bool timedOut = false);
    void releaseInterrogations();
    void checkDeadline();
    void record(int index, const QString &stage, const QString &status, const QString &reason,
                int received = 0, const QDateTime &startedAt = {});
    void skipRemaining();
    void complete(bool completed);
    void interrupt(const QString &reason);
    PointMatchTransport *m_transport;
    QVector<StationAutoYxPoint> m_points;
    QSet<int> m_channels, m_initialized, m_seen, m_giDone, m_giSuccessful;
    QHash<quint32, int> m_byIoa;
    QHash<int, QString> m_stages;
    QHash<int, QDateTime> m_stageTimes;
    QHash<int, QDateTime> m_earlierSourceTimes;
    QHash<int, quint64> m_interrogations;
    QHash<int, QHash<int, bool>> m_giValues;
    QTimer m_dispatchTimer, m_deadlineTimer;
    QElapsedTimer m_stageElapsed;
    QDateTime m_startedAt;
    QString m_error, m_stopReason;
    Phase m_phase = Phase::Initializing;
    quint64 m_request = 0;
    int m_nextInit = 0, m_nextPoint = 0, m_current = -1;
    int m_processed = 0;
    int m_interval = 200, m_timeout = 5000;
    int m_interrogationTimeout = DefaultInterrogationTimeoutMs;
    bool m_active = false, m_paused = false, m_stopping = false, m_finishing = false;
    bool m_pauseRequested = false, m_atBoundary = true, m_updateAccepted = false;
};
