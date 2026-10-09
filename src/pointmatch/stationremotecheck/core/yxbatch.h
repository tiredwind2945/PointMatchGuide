#pragma once
#include "yxstrategy.h"
#include <memory>

// 顺序编排单点策略；保存回调须原子提交批次与可选单点检查点。
class YxBatch final : public QObject
{
    Q_OBJECT
public:
    using Save = std::function<QString(const QVariantMap&, const QVariantMap&)>;
    YxBatch(PointMatchTransport* transport, Save save, QObject* parent = nullptr);
    bool start(QVariantList points, QVariantList channels, int holdMs, int timeoutMs,
               const QString& operatorName, const QVariantMap& previous = {}, const QVariantMap& autoReset = {});
    bool active() const { return m_active; }
    bool failedSave() const;
    QString message() const { return m_message; }
    QVariantMap snapshot() const { return m_snapshot; }
    void stop();
    void retrySave();
signals:
    void changed();
    void pointStarted(int mappingId);
    void pointFinished(const QVariantMap& point);
    void finished();
private:
    int nextIndex() const;
    void advance();
    QString savePoint(const QVariantMap& point);
    QString flush();
    bool checkpoint(const QString& state, const QString& note);
    void end(const QString& note);
    PointMatchTransport* m_transport;
    Save m_save;
    std::unique_ptr<YxStrategy> m_point;
    QVariantMap m_snapshot, m_pendingPoint;
    QString m_message;
    bool m_active = false, m_failed = false, m_stopping = false;
    int m_index = 0;
    quint64 m_generation = 0;
};
