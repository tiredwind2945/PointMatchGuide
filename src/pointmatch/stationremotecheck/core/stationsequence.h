#pragma once
#include "pointmatch/common/core/pointmatchtransport.h"
#include <QTimer>
#include <QMap>
#include <QSet>
#include <QHash>
#include <functional>

// 全点初始化、按 IOA 逐点变化、全点终态校核。只消费当前总召证据。
class StationSequence final : public QObject
{
    Q_OBJECT
public:
    using Save = std::function<QString(const QVariantMap&)>;
    using SaveFinished = std::function<void(const QString&)>;
    using AsyncSave = std::function<void(const QVariantMap&, SaveFinished)>;
    StationSequence(PointMatchTransport*, Save, QObject* parent=nullptr);
    StationSequence(PointMatchTransport*, AsyncSave, QObject* parent=nullptr);
    ~StationSequence() override;
    static QString validate(const QVariantList&, const QVariantList&, const QVariantMap&);
    bool start(QVariantList points, QVariantList channels, const QVariantMap& settings,
               const QString& operatorName, const QVariantMap& previous={});
    bool active() const {return m_active;}
    bool failedSave() const {return m_failed;}
    QString message() const {return m_message;}
    QVariantMap snapshot() const {return m_snapshot;}
    void stop();
    // Forced owner teardown cannot receive queued protocol callbacks. Record the unresolved
    // request as unknown; ordinary stop continues to wait for its actual terminal receipt.
    void prepareForTeardown();
    void retrySave();
signals:
    void changed();
    void finished();
private:
    bool ready(bool checkPoints=true) const;
    void persist(const QString&, const QString&, std::function<void()> next={});
    void saveCheckpoint(std::function<void()> next);
    void dispatch();
    void interrogate();
    void receive(int, quint64, quint32, double, quint8, const QDateTime&);
    void complete(const QString&);
    void release();
    void interrupt(const QString&);
    double expected(int index) const;
    bool communication() const;
    bool ordinary() const;
    int finalStep() const;
    PointMatchTransport* m_transport;
    Save m_save;
    AsyncSave m_asyncSave;
    QTimer m_timer;
    QVariantMap m_snapshot;
    QVariantList m_points, m_channels, m_samples;
    QHash<quint32,int> m_pointIndex;
    QSet<int> m_channelIds;
    QMap<int, quint64> m_gi;
    QMap<int, QSet<int>> m_seen;
    QSet<int> m_done;
    quint64 m_request=0;
    int m_step=0, m_write=0; // 0=initial, 1..N=single point, N+1=final
    int m_sampleLimit=16384;
    bool m_saving=false;
    bool m_active=false, m_failed=false, m_stopping=false, m_holding=false, m_restoring=false, m_settling=false;
    QString m_message;
};
