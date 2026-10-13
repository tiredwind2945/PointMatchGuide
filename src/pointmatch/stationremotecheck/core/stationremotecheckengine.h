#pragma once

#include <QObject>
#include <memory>
#include "stationremotecheckdata.h"
#include <QVector>
#include <QTimer>
#include <QDateTime>
#include <QFutureWatcher>
#include "pointmatch/common/core/ptmtypes.h"
#include "projectdata/pointtypes.h"
#include "store/configuration/configurationtypes.h"
#include "store/pointdata/pointdatarecords.h"

class PointMatchTransport;

/// 自动对点执行引擎（业务层，不依赖 UI）
///
/// 上行闭环：61850 装置模拟发送遥信/遥测 → 远动转发 → 104 主站模拟接收
/// → 判定 → 写回 point_mapping。事件驱动：发送后订阅 104 接收信号，
/// 单点超时由 QTimer 控制，失败按配置重试。
class StationRemoteCheckEngine : public QObject
{
    Q_OBJECT
public:
    StationRemoteCheckEngine(PointMatchTransport *transport,
                             std::shared_ptr<StationRemoteCheckData> data, QObject *parent);
    ~StationRemoteCheckEngine() override;

    bool isRunning() const { return m_running; }
    // Used only during teardown; normal stopping settles through the future completion event.
    void waitForPendingSave();

    /// 对点链路是否就绪（104 已连接且 61850 服务运行）
    bool isLinkReady() const;

public slots:
    /// 开始执行：按范围/类型筛选映射，逐个对点
    void start(int projectId, const QString &scope, int typeFilter, double testValue = 50.0);

    /// 执行界面勾选的映射；无效或不可测试的 mappingId 会被安全忽略。
    void startSelected(int projectId, const QVector<int> &mappingIds,
                       double testValue = 50.0);

    /// 单点重测：只跑指定 mappingId 的点（结果写回并 emit finished）
    bool retest(int projectId, int mappingId, double testValue = 50.0);

    /// 停止执行；默认表示操作员主动停止。
    void stop(PtmFinishReason reason = PtmFinishReason::UserStopped);

    /// 暂停/继续当前点（暂停时忽略接收、停表；继续后重新计时等待）
    void pause();
    void resume();

    bool isPaused() const { return m_paused; }

    // ---- 链路状态查询（面板状态栏用）----
    bool serverRunning() const;
    int  serverClientCount() const;

signals:
    void pointStarted(int index, int total, const QString &name);
    void pointFinished(const PtmResult &result);
    void finished(int total, int pass, int fail, PtmFinishReason reason);
    /// 当前正式遥信任务按类型和 RCD 地址接受到的 104 事件；后台验证只订阅此信号。
    void acceptedMasterYx(quint32 ioa, bool value, quint8 quality,
                          const QDateTime &sourceTime, const QDateTime &receivedTime);

private slots:
    void on104YxReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &ts);
    void on104YcReceived(quint32 ioa, float value, quint8 quality, const QDateTime &ts);
    void onMmsWriteReceived(const QString &ref, const QVariant &value);
    void onTimeout();
    void onChannelStateChanged();

private:
    void buildTasks(int projectId, const QString &scope, int typeFilter);
    bool buildTaskFromMapping(const PointMappingRecord &m, PtmTask &t) const;
    void startNext();
    void sendCurrent();
    void finishCurrent(const QString &status, const QString &sent,
                       const QString &recv, double error, const QString &reason);
    QFuture<bool> saveResult(const PtmResult &r);
    void completeSave(bool saved);
    /// 时标允差判定：无时标（ts 无效）时不校验；有则 |发送时刻-接收时标| ≤ 配置
    bool timeOk(const QDateTime &ts) const;
    /// 当前点是否为下行命令（遥控/遥调）：失败/超时一律不自动重试，
    /// 避免对现场设备重复下发控制命令
    bool isDownlink() const
    {
        return m_current.pointType == PointType::YK
            || m_current.pointType == PointType::YT;
    }

    std::shared_ptr<StationRemoteCheckData> m_data;
    PointMatchTransport *m_transport = nullptr;

    QVector<PtmTask> m_tasks;
    int m_index = 0;
    bool m_running = false;

    // 当前点状态
    PtmTask m_current;
    int m_attempt = 0;
    bool m_received = false;
    QString m_sentText;
    double m_sentValue = 0.0;
    QDateTime m_sentAt;
    bool m_paused = false;
    bool m_waitingNext = false;     // 已完成当前点，正在等待发送间隔
    double m_testValue = 50.0;
    QTimer m_timeoutTimer;
    QTimer m_intervalTimer;
    QFutureWatcher<bool> m_saver;
    PtmResult m_pendingResult;
    bool m_saving = false;
    bool m_stopRequested = false;
    PtmFinishReason m_stopReason = PtmFinishReason::UserStopped;

    // 对点参数
    PointMatchConfig m_cfg;
    int m_total = 0;
    int m_pass = 0;
    int m_fail = 0;
};
