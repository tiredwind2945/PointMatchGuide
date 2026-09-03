#pragma once

#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QVector>

class PointMatchTransport;

/// 主厂站自动对点单点处理结果。
struct MasterStationPointMatchResult
{
    quint64 sequence = 0;
    int mappingId = 0;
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
    explicit MasterStationPointMatchEngine(PointMatchTransport *transport,
                                    QObject *parent = nullptr);

    void setMappings(const QVector<PointMappingRecord> &mappings);
    bool start(QString *error = nullptr);
    void pause();
    void resume();
    void stop();

    bool isRunning() const { return m_running; }
    bool isPaused() const { return m_paused; }
    bool isWaitingInitialization() const { return m_waitingInitialization; }
    int validMappingCount() const { return m_validMappingCount; }

signals:
    void stateChanged(const QString &state);
    void pointProcessed(const MasterStationPointMatchResult &result);

private:
    void processYX(quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp);
    void processYC(quint32 ioa, float value, quint8 quality, const QDateTime &timestamp);
    QVector<PointMappingRecord> findMappings(quint32 ioa, int pointType) const;
    void emitRejected(quint32 ioa, int pointType, const QString &value, quint8 quality,
                      const QDateTime &timestamp, const QString &status,
                      const QString &reason);
    void emitMappedRejected(const PointMappingRecord &mapping, quint32 ioa, int pointType,
                            const QString &value, quint8 quality,
                            const QDateTime &timestamp, const QString &status,
                            const QString &reason);
    static quint64 mappingKey(quint32 ioa, int pointType);
    bool isExecutable(const PointMappingRecord &mapping) const;

    PointMatchTransport *m_transport = nullptr;
    QHash<quint64, QVector<PointMappingRecord>> m_mappingIndex;
    bool m_running = false;
    bool m_paused = false;
    bool m_waitingInitialization = false;
    int m_validMappingCount = 0;
    quint64 m_sequence = 0;
};
