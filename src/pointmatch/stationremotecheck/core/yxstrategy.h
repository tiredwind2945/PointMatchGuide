#pragma once
#include "pointmatch/common/core/pointmatchtransport.h"
#include <QTimer>
#include <QElapsedTimer>
#include "yxautoresetpolicy.h"
#include <QVariantMap>
#include <QSet>
#include <functional>

// 每次状态推进都先保存快照；协议请求未结算或保存失败时保持任务占用。
class YxStrategy final : public QObject
{
    Q_OBJECT
public:
    using Save = std::function<QString(const QVariantMap&)>;
    explicit YxStrategy(PointMatchTransport* transport, Save save, QObject* parent = nullptr);
    ~YxStrategy() override;
    static QString validate(const QVariantMap& basis, const QVariantList& channels, int holdMs, int timeoutMs);
    bool start(const QVariantMap& basis, const QVariantList& channels, int holdMs, int timeoutMs,
               const QString& operatorName, const QVariantMap& previous = {}, const QVariantMap& autoReset = {});
    bool active() const { return m_active; }
    bool failedSave() const { return m_failedSave; }
    QString message() const { return m_message; }
    QVariantMap snapshot() const { return m_snapshot; }
    void stop();
    void retrySave();
signals:
    void changed();
    void finished();
private:
    bool persist(const QString& state, const QString& note);
    bool ready() const;
    void dispatch();
    void dispatchCompositeInput();
    void interrogateComposite();
    void releaseInterrogations();
    bool composite() const { return !m_compositeStages.isEmpty(); }
    bool expectedValue() const;
    bool inverted() const { return m_snapshot.value("basis").toMap().value("inverted").toBool(); }
    int stageCount() const { return composite() ? m_compositeStages.size() : 3; }
    void receive(int channel, quint32 ioa, bool value, quint8 quality, const QDateTime& time, bool interrogated = false);
    void evaluate();
    void evaluateAutoReset();
    bool autoReset() const { return !m_snapshot.value("autoReset").toMap().isEmpty(); }
    void interrupt(const QString& reason);
    void complete(const QString& state, const QString& note);
    PointMatchTransport* m_transport;
    Save m_save;
    QTimer m_timer;
    QElapsedTimer m_phaseClock;
    YxAutoResetPolicy m_autoResetPolicy;
    QVariantList m_compositeStages;
    int m_inputIndex = 0;
    QMap<int,quint64> m_interrogations;
    QSet<int> m_interrogationDone;
    QVariantMap m_snapshot;
    QMap<int, QVariantMap> m_samples;
    quint64 m_request = 0;
    int m_stage = 0, m_sampleCount = 0;
    bool m_active = false, m_failedSave = false, m_stopping = false, m_waiting = false, m_holding = false;
    QString m_message, m_stopReason;
};
