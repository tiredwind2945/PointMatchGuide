#pragma once

#include <QObject>
#include <QDateTime>
#include <QVariant>

/// IEC 61850 单点发送前的结构化就绪结果；协议层只返回状态，不包含界面文案。
enum class PointMatchReadiness
{
    Ready,
    ServerStopped,
    ClientDisconnected,
    IedDisconnected,
    ReferenceUnavailable,
    PointStopped,
    TypeMismatch
};

/// 协议原始遥信证据。完整源时标与本机接收时间分别保存，供 SOE 专项核对。
struct PointMatchSoeSample
{
    int channel = 0;
    quint32 ioa = 0;
    bool value = false;
    quint8 quality = 0;
    QDateTime sourceTime;
    QDateTime receivedTime;
    int typeId = 0;
    int cause = 0;
    bool hasFullTimestamp = false;
};
Q_DECLARE_METATYPE(PointMatchSoeSample)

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
    /// 独立带来源的接收流；旧的单通道适配器仍可使用 yxReceived/ycReceived。
    virtual bool hasChannelSamples() const { return false; }
    virtual QVariantList acceptanceChannels() const
    { return {QVariantMap{{"channel", 0}, {"endpoint", QStringLiteral("当前通道")}, {"connected", is104Connected()}}}; }
    virtual int commonAddress() const = 0;
    virtual bool is61850ServerRunning() const = 0;
    virtual int clientCount() const = 0;
    /// 是否至少存在一个已连接的 61850 Client（转发就绪的最小条件）。
    virtual bool hasRequiredReportReceivers() const = 0;
    /// 主厂站启动被接收方条件拦截后展示的原因，不参与就绪判断。
    virtual QString masterReceiverIssue() const { return QStringLiteral("61850 接收方未接入"); }
    /// 当前 MMS 会话身份；支持多会话的适配器提供 id、ied 和 leg。
    virtual QVariantList mmsSessionSnapshot() const { return {}; }
    /// 站内任务冻结启用的接收设备及其当前会话，其他模式继续使用通用就绪条件。
    virtual QVariantList stationReceiverSnapshot() const { return {}; }
    virtual QString stationReceiverIssue(const QVariantList &) const
    { return hasRequiredReportReceivers() ? QString() : QStringLiteral("61850 接收方未接入"); }
    /// 目标 Reference 是否存在、类型兼容且所属 IED 当前具备接收方。
    virtual bool is61850PointReady(const QString &reference, int pointType) const = 0;
    /// 当前点所属 IED 的通信链路是否就绪；默认沿用全局接收方状态。
    /// 实现方可按 Reference 精确判断，供各模式决定点级跳过或中断策略。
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
    /// 返回异步转发的具体未就绪原因；未提供精细实现的适配器仍可沿用布尔接口。
    virtual PointMatchReadiness asyncPointReadiness(const QString &reference,
                                                    int pointType) const
    {
        if (!is61850ServerRunning())
            return PointMatchReadiness::ServerStopped;
        if (!hasRequiredReportReceivers())
            return PointMatchReadiness::ClientDisconnected;
        return isAsyncPointReady(reference, pointType)
            ? PointMatchReadiness::Ready : PointMatchReadiness::ReferenceUnavailable;
    }
    /// 返回 0 表示未提交。非零请求必须异步通知一次终态；不得回退到阻塞写入。
    virtual quint64 requestUpdate(const QString &, int, const QVariant &, const QDateTime &,
                                  quint8 = 0)
    { return 0; }
    virtual void cancelUpdate(quint64) {}
    /// 通道内单一总召；0 表示未提交。样本和终态必须异步携带请求编号。
    virtual quint64 requestInterrogation(int) { return 0; }
    /// 放弃结果订阅，不取消线上总召；底层忙时后续请求仍须拒绝。
    virtual void releaseInterrogation(int, quint64) {}

    virtual bool sendRemoteControl(int ioa, bool close) = 0;
    virtual bool sendSetpoint(int ioa, double value) = 0;

signals:
    void soeSampleReceived(const PointMatchSoeSample &sample);
    void updateFinished(quint64 requestId, PointMatchTransport::UpdateResult result);
    void updateDelayed(quint64 requestId);
    void interrogationYxReceived(int channel, quint64 requestId, quint32 ioa, bool value,
                                 quint8 quality, const QDateTime &timestamp);
    void interrogationYcReceived(int channel, quint64 requestId, quint32 ioa, double value,
                                 quint8 quality, const QDateTime &timestamp);
    void interrogationFinished(int channel, quint64 requestId, bool success, const QString &reason);
    /// 任一底层通道状态变化时通知业务引擎重新检查完整链路。
    void channelStateChanged();
    void yxReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp);
    void ycReceived(quint32 ioa, float value, quint8 quality, const QDateTime &timestamp);
    /// A complete source timestamp is separate from local sample receipt time.
    void masterStationYxReceived(quint32 ioa, bool value, quint8 quality,
                                const QDateTime &sourceTimestamp, const QDateTime &receivedAt);
    void masterStationYcReceived(quint32 ioa, float value, quint8 quality,
                                const QDateTime &sourceTimestamp, const QDateTime &receivedAt);
    void channelYxReceived(int channel, quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp);
    void channelYcReceived(int channel, quint32 ioa, float value, quint8 quality, const QDateTime &timestamp);
    void initializationComplete();
    void mmsWriteReceived(const QString &reference, const QVariant &value);
};
