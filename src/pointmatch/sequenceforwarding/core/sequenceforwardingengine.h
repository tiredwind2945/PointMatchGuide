#pragma once

#include <QObject>
#include <QTimer>
#include <QVariant>
#include <QVector>

#include "sequenceforwarding.h"
#include "pointmatch/common/core/pointmatchtransport.h"

class PointMatchTransport;

/// 单点本地模型更新结果。成功只表示本工具完成模型更新，不代表外部系统已验收。
struct SequenceForwardingResult
{
    SequenceForwardingItem item;
    int queueIndex = 0;
    QString status;       // COMPLETED / FAILED / PARTIAL / PENDING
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
/// 该 Engine 不判断网关机或主站是否收到数据；异步 Updated 回执仅代表
/// 本地模型已接受更新并由协议门面完成一次通知提交尝试。
class SequenceForwardingEngine final : public QObject
{
    Q_OBJECT
public:
    explicit SequenceForwardingEngine(PointMatchTransport *transport,
                                      QObject *parent = nullptr);

    bool isRunning() const { return m_running; }
    bool isPaused() const { return m_paused; }
    bool hasUnsettledUpdate() const { return m_unsettledRequest != 0; }
    bool isUpdateInFlight() const { return m_pendingRequest || m_dispatching; }
    bool isServerRunning() const;
    bool isLinkReady() const;
    /// 返回目标点的结构化实时就绪原因，供 UI 显示准确的不可执行说明。
    PointMatchReadiness pointReadiness(const QString &reference, int pointType) const;
    /// 返回任务项的实时就绪结果，供自动任务按点记录失败并跳过。
    PointMatchReadiness itemChannelReadiness(const SequenceForwardingItem &item) const;
    /// 读取 Server 当前遥信值；双击反向变位必须以模型实时值为准。
    bool readCurrentYxValue(const QString &reference, bool &value) const;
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
    /// 任一 Client/Server 状态变化时触发；页面应自行节流并只复查必要的点。
    void pointReadinessChanged();
    void pointStarted(int queueIndex, int total, const SequenceForwardingItem &item);
    /// 当前任务项因全局 Server 停止而暂停；手动单点的运行时断链也沿用该信号收口。
    void pointBlocked(int queueIndex, int total, const SequenceForwardingItem &item,
                      PointMatchReadiness readiness);
    /// 自动任务遇到点级未就绪时记录失败并继续后续点，不暂停整轮。
    void pointSkipped(int queueIndex, int total, const SequenceForwardingItem &item,
                      PointMatchReadiness readiness);
    /// 在首次提交写入前同步发布。持久化失败的接收方可 stop() 阻止本次派发。
    void pointDispatching(int queueIndex, const SequenceForwardingItem &item);
    void pointFinished(const SequenceForwardingResult &result);
    /// 每次单点更新尝试（含失败重试）都触发，用于持久化 attempt 记录。
    void attemptRecorded(const SequenceForwardingAttemptRecord &attempt);
    void finished(int total, int completed, int succeeded, int failed,
                  SequenceForwardingFinishReason reason);
    void unsettledUpdateFinished(quint64 requestId, PointMatchTransport::UpdateResult result);

private slots:
    void startNext();
    void executeCurrentAttempt();
    void onUpdateFinished(quint64 requestId, PointMatchTransport::UpdateResult result);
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
    void settleStoppedPoint();
    void completeAttempt(PointMatchTransport::UpdateResult outcome);

    PointMatchTransport *m_transport = nullptr;
    QVector<SequenceForwardingItem> m_items;
    int m_index = 0;
    SequenceForwardingConfig m_config;
    bool m_running = false;
    bool m_lastNotifiedReady = false; ///< 多 IED 接入只通知实际就绪变化，避免空闲页重复整表刷新
    bool m_lastNotifiedServerRunning = false;
    bool m_paused = false;
    bool m_stopping = false;   ///< 停止流程中，拒绝新更新并安全结束在途操作
    bool m_finishing = false;  ///< 终态信号发布期间禁止重入启动
    quint64 m_runGeneration = 0;
    int m_succeeded = 0;
    int m_failed = 0;
    QTimer m_intervalTimer;
    QTimer m_attemptTimer;
    QTimer m_interruptTimer;
    enum class WritePhase { None, YxOff, YxOn, YxManual, YcTarget };
    WritePhase m_writePhase = WritePhase::None;
    int m_phaseAttemptCount = 0;
    int m_attemptNo = 0;
    bool m_yxManualValue = false;
    double m_ycTargetValue = 0.0;
    QString m_currentSentValue;
    quint64 m_pendingRequest = 0;
    quint64 m_unsettledRequest = 0;
    bool m_dispatching = false;
    bool m_completing = false;
    bool m_pointDispatched = false;
    bool m_hadActualAttempt = false;
    QStringList m_successfulValues;
    QString m_attemptAction;
    QString m_attemptValue;
    QDateTime m_attemptStartedAt;
};
