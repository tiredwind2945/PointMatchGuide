#pragma once

#include <QObject>
#include <QDateTime>
#include <QVariant>

/// 自动对点所需的通信端口。
///
/// 业务引擎只依赖该抽象，不依赖任何界面控制器；界面层负责提供协议适配器。
class PointMatchTransport : public QObject
{
    Q_OBJECT
public:
    enum class UpdateResult { Updated, Rejected, Cancelled, TimedOut };
    Q_ENUM(UpdateResult)
    explicit PointMatchTransport(QObject *parent = nullptr) : QObject(parent) {}
    ~PointMatchTransport() override = default;

    virtual bool is104Connected() const = 0;
    virtual int commonAddress() const = 0;
    virtual bool is61850ServerRunning() const = 0;
    virtual int clientCount() const = 0;
    /// 是否至少存在一个已连接的 61850 Client（转发就绪的最小条件）。
    virtual bool hasRequiredReportReceivers() const = 0;
    /// 目标 Reference 是否存在、类型兼容且所属 IED 当前具备接收方。
    virtual bool is61850PointReady(const QString &reference, int pointType) const = 0;
    /// 当前点所属 IED 的通信链路是否就绪；默认沿用全局接收方状态。
    /// 实现方可按 Reference 精确判断，用于运行中断线暂停。
    virtual bool is61850PointChannelReady(const QString &, int) const
    { return hasRequiredReportReceivers(); }
    /// 读取 Server 当前遥信值。
    virtual bool readYXValue(const QString &reference, bool &value) const = 0;
    /// 更新模型值、品质和时标；仅在模型实际接受更新时返回 true。
    virtual bool simulateYX(const QString &reference, bool value, quint8 quality,
                            const QDateTime &timestamp) = 0;
    virtual bool simulateYC(const QString &reference, double value, quint8 quality,
                            const QDateTime &timestamp) = 0;
    /// 异步转发只检查本地就绪快照，协议引用检查由 Worker 在写入时完成。
    virtual bool isAsyncPointReady(const QString &reference, int pointType) const
    { return is61850PointReady(reference, pointType); }
    /// 返回 0 表示未提交。非零请求必须异步通知一次终态；不得回退到阻塞写入。
    virtual quint64 requestUpdate(const QString &, int, const QVariant &, const QDateTime &)
    { return 0; }
    virtual void cancelUpdate(quint64) {}
    virtual bool sendRemoteControl(int ioa, bool close) = 0;
    virtual bool sendSetpoint(int ioa, double value) = 0;

signals:
    void updateFinished(quint64 requestId, PointMatchTransport::UpdateResult result);
    void updateDelayed(quint64 requestId);
    /// 任一底层通道状态变化时通知业务引擎重新检查完整链路。
    void channelStateChanged();
    void yxReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp);
    void ycReceived(quint32 ioa, float value, quint8 quality, const QDateTime &timestamp);
    void initializationComplete();
    void mmsWriteReceived(const QString &reference, const QVariant &value);
};
