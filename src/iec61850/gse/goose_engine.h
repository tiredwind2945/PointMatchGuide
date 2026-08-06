#pragma once

#include <QObject>
#include <QVector>
#include "goose_types.h"

class GooseSocket;
class GoosePublisher;
class GooseSubscriber;

/// GOOSE 仿真引擎（业务层编排）
///
/// 持有传输套接字 + 发布器 + 订阅器，对外暴露一键 启动/停止/收发统计：
///   - 发布：模型点变化 → GOOSE 变位报文；心跳周期重发；
///   - 订阅：接收 GOOSE 帧，解码后按 DataSet 映射回 61850 点引用。
/// 控制器只调用 start/stop/onPointChanged，不接触协议与套接字细节。
class GooseEngine : public QObject
{
    Q_OBJECT
public:
    explicit GooseEngine(QObject *parent = nullptr);
    ~GooseEngine() override;

    /// 启动 GOOSE：打开网卡原始套接字并注册发布/订阅通道。
    /// 成功返回 true；失败返回 false 并填充 errMsg。
    bool start(const QString &ifname, const QString &srcMac,
               const QVector<GooseChannel> &channels, QString *errMsg);

    /// 停止 GOOSE（关闭套接字、停止心跳），幂等
    void stop();

    bool isRunning() const;
    QString interfaceName() const;
    int channelCount() const;
    quint32 publishedCount() const;
    quint32 receivedCount() const { return m_receivedCount; }

public slots:
    /// 模型点值变化 → 通知发布器（数据集变位发布）
    void onPointChanged(const QString &ied, const QString &ref,
                        const QVariant &value, quint8 quality);

signals:
    void errorOccurred(const QString &err);
    void published(const QString &gocbRef);
    /// 解码出一帧 GOOSE PDU（gocbRef + allData）
    void pduReceived(const GoosePdu &pdu);

private:
    GooseSocket *m_socket = nullptr;
    GoosePublisher *m_publisher = nullptr;
    GooseSubscriber *m_subscriber = nullptr;
    quint32 m_receivedCount = 0;
};
