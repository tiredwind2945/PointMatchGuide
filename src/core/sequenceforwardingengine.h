#pragma once

#include <QObject>
#include <QTimer>
#include <QVariant>
#include <QVector>

#include "sequenceforwardingtypes.h"

class PointMatchTransport;

/// 单点本地模型更新结果。成功只表示本工具完成模型更新，不代表外部系统已验收。
struct SequenceForwardingResult
{
    SequenceForwardingItem item;
    int queueIndex = 0;
    QString status;       // COMPLETED / FAILED
    QString sentValue;
    QString reason;
    QDateTime finishedAt;
};

enum class SequenceForwardingFinishReason
{
    Completed,
    UserStopped
};

/// 按单一类型的 RCD 顺序逐点更新 IEC 61850 模型。
///
/// 该 Engine 不判断网关机或主站是否收到数据；simulateYX/simulateYC 成功仅代表
/// 本地模型已接受更新并由协议门面完成一次通知提交尝试。
class SequenceForwardingEngine final : public QObject
{
    Q_OBJECT
public:
    explicit SequenceForwardingEngine(PointMatchTransport *transport,
                                      QObject *parent = nullptr);

    bool isRunning() const { return m_running; }
    bool isPaused() const { return m_paused; }
    bool isLinkReady() const;
    /// 仅校验启动前置条件，不修改当前任务状态，供 Controller 先持久化队列快照。
    bool canStart(const QVector<SequenceForwardingItem> &items,
                  const SequenceForwardingConfig &config) const;

public slots:
    /// 启动同一类型任务。混入遥信/遥测或包含非法类型的快照会被拒绝。
    bool start(QVector<SequenceForwardingItem> items, const SequenceForwardingConfig &config);
    /// 保留便捷重载，供既有调用和最小化测试场景使用。
    bool start(QVector<SequenceForwardingItem> items, int intervalMs = 200,
               double ycValueOffset = 0.0);
    void pause();
    void resume();
    void stop();

signals:
    void stateChanged(const QString &state);
    void readinessChanged(bool ready);
    void pointStarted(int queueIndex, int total, const SequenceForwardingItem &item);
    void pointFinished(const SequenceForwardingResult &result);
    /// 每次单点更新尝试（含失败重试）都触发，用于持久化 attempt 记录。
    void attemptRecorded(const SequenceForwardingAttemptRecord &attempt);
    void finished(int total, int completed, int succeeded, int failed,
                  SequenceForwardingFinishReason reason);

private slots:
    void startNext();
    void executeCurrentAttempt();
    void onChannelStateChanged();

private:
    bool isValidSingleTypeTask(const QVector<SequenceForwardingItem> &items) const;
    void processCurrent();
    void scheduleCurrentAttempt();
    void finishCurrent(const QString &status, const QString &sentValue,
                       const QString &reason);
    void emitAttempt(int attemptNo, const QString &action, const QString &value,
                     bool success, const QString &reason, const QDateTime &startedAt);
    void finishRun(SequenceForwardingFinishReason reason);
    /// 排队回调绑定运行代次，旧任务停止后不能启动新任务的下一点。
    void queueStartNext();

    PointMatchTransport *m_transport = nullptr;
    QVector<SequenceForwardingItem> m_items;
    int m_index = 0;
    SequenceForwardingConfig m_config;
    bool m_running = false;
    bool m_paused = false;
    bool m_stopping = false;   ///< 停止流程中，拒绝新更新并安全结束在途操作
    bool m_finishing = false;  ///< 终态信号发布期间禁止重入启动
    quint64 m_runGeneration = 0;
    int m_succeeded = 0;
    int m_failed = 0;
    QTimer m_intervalTimer;
    QTimer m_attemptTimer;
    enum class WritePhase { None, YxOff, YxOn, YxManual, YcTarget };
    WritePhase m_writePhase = WritePhase::None;
    int m_phaseAttemptCount = 0;
    int m_attemptNo = 0;
    bool m_yxManualValue = false;
    double m_ycTargetValue = 0.0;
    QString m_currentSentValue;
};
