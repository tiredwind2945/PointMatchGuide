#pragma once

#include "pointmatch/common/core/pointmatchtransport.h"
#include "store/pointdata/pointdatarecords.h"
#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <QTimer>

struct StationAutoYxPoint {
    PointMappingRecord mapping;
    bool input = false;
    bool expected = false;
    QString error;
};
struct StationAutoYxResult {
    int masterId = 0;
    QString status, sent, received, reason;
};
Q_DECLARE_METATYPE(StationAutoYxResult)

// One transition per point. Dispatch cadence and feedback deadlines are independent:
// a missing 104 response must not hold up the remaining points.
class StationAutoYx final : public QObject
{
    Q_OBJECT
public:
    explicit StationAutoYx(PointMatchTransport *transport, QObject *parent = nullptr);
    static QVector<StationAutoYxPoint> prepare(const QVector<PointMappingRecord> &, PointMatchTransport *);
    bool start(const QVector<StationAutoYxPoint> &, const QVector<int> &channels, int intervalMs, int timeoutMs);
    bool active() const { return m_active; }
    bool paused() const { return m_paused; }
    void pause();
    void resume();
    void stop();
    void prepareForTeardown();
signals:
    void dispatched(int masterId, bool input, bool expected);
    void resultReady(const StationAutoYxResult &result);
    void finished(bool completed, const QString &reason);
    void changed();
private:
    struct Pending {
        StationAutoYxPoint point;
        QSet<int> received;
        qint64 deadline = 0;
        QDateTime sentAt;
        bool updateAccepted = false;
        QString error;
    };
    void dispatch();
    void receive(const PointMatchSoeSample &sample);
    void checkDeadlines();
    void settle(int masterId, const QString &status, const QString &reason);
    void finishIfReady();
    void interrupt(const QString &reason);
    PointMatchTransport *m_transport;
    QVector<StationAutoYxPoint> m_points;
    QSet<int> m_channels;
    QHash<int, Pending> m_pending;
    QHash<quint32, int> m_byIoa;
    QHash<quint64, int> m_requests;
    QTimer m_dispatchTimer, m_deadlineTimer;
    QElapsedTimer m_elapsed;
    int m_next = 0, m_interval = 200, m_timeout = 5000;
    bool m_active = false, m_paused = false, m_stopping = false;
};
