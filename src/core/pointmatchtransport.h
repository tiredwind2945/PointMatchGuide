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
    /// 读取 Server 当前遥信值。顺序转发据此只在目标值相同时补一次反向变位。
    virtual bool readYXValue(const QString &reference, bool &value) const = 0;
    /// 更新模型值、品质和时标；仅在模型实际接受更新时返回 true。
    virtual bool simulateYX(const QString &reference, bool value, quint8 quality,
                            const QDateTime &timestamp) = 0;
    virtual bool simulateYC(const QString &reference, double value, quint8 quality,
                            const QDateTime &timestamp) = 0;
    virtual bool sendRemoteControl(int ioa, bool close) = 0;
    virtual bool sendSetpoint(int ioa, double value) = 0;

signals:
    /// 任一底层通道状态变化时通知业务引擎重新检查完整链路。
    void channelStateChanged();
    void yxReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp);
    void ycReceived(quint32 ioa, float value, quint8 quality, const QDateTime &timestamp);
    void initializationComplete();
    void mmsWriteReceived(const QString &reference, const QVariant &value);
};
