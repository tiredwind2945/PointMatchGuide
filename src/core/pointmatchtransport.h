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
    virtual bool is61850ServerRunning() const = 0;
    virtual int clientCount() const = 0;
    virtual bool simulateYX(const QString &reference, bool value) = 0;
    virtual bool simulateYC(const QString &reference, double value) = 0;
    virtual bool sendRemoteControl(int ioa, bool close) = 0;
    virtual bool sendSetpoint(int ioa, double value) = 0;

signals:
    /// 任一底层通道状态变化时通知业务引擎重新检查完整链路。
    void channelStateChanged();
    void yxReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp);
    void ycReceived(quint32 ioa, float value, quint8 quality, const QDateTime &timestamp);
    void mmsWriteReceived(const QString &reference, const QVariant &value);
};
