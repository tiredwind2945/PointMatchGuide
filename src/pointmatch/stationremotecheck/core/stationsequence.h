#pragma once
#include "pointmatch/common/core/pointmatchtransport.h"
#include <QTimer>
#include <QMap>
#include <QSet>
#include <functional>

// 全点初始化、按 IOA 逐点变化、全点终态校核。只消费当前总召证据。
class StationSequence final : public QObject
{
    Q_OBJECT
public:
    using Save = std::function<QString(const QVariantMap&)>;
    StationSequence(PointMatchTransport*, Save, QObject* parent=nullptr);
    ~StationSequence() override;
    static QString validate(const QVariantList&, const QVariantList&, const QVariantMap&);
    bool start(QVariantList points, QVariantList channels, const QVariantMap& settings,
               const QString& operatorName, const QVariantMap& previous={});
    bool active() const {return m_active;}
    bool failedSave() const {return m_failed;}
    QString message() const {return m_message;}
    QVariantMap snapshot() const {return m_snapshot;}
    void stop();
    void retrySave();
signals:
    void changed();
    void finished();
private:
    bool ready() const;
    bool persist(const QString&, const QString&);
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
    QTimer m_timer;
    QVariantMap m_snapshot;
    QVariantList m_points, m_channels, m_samples;
    QMap<int, quint64> m_gi;
    QMap<int, QSet<int>> m_seen;
    QSet<int> m_done;
    quint64 m_request=0;
    int m_step=0, m_write=0; // 0=initial, 1..N=single point, N+1=final
    bool m_active=false, m_failed=false, m_stopping=false, m_holding=false, m_restoring=false, m_settling=false;
    QString m_message;
};
