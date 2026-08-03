#pragma once

#include <QObject>
#include <QVector>
#include <QMap>
#include <QVariant>
#include "goose_types.h"

class GooseSocket;

/// GOOSE 订阅器（GSE RX）
///
/// 从传输层接收以太网帧，过滤 GOOSE、解码 PDU，并按 DataSet 引用
/// 将数据集值映射回 61850 点引用（供模型回写/比对）。
class GooseSubscriber : public QObject
{
    Q_OBJECT
public:
    explicit GooseSubscriber(GooseSocket *socket, QObject *parent = nullptr);

    /// 注册一个已知通道（含 DataSet 引用），用于将收到的 allData 映射回点引用
    void addSubscription(const GooseChannel &ch);

    /// 清空订阅
    void clear();

    int subscriptionCount() const { return m_channels.size(); }

public slots:
    /// 处理一帧原始以太网帧
    void onFrameReceived(const QByteArray &frame);

signals:
    /// 解码出一帧 GOOSE PDU
    void pduReceived(const GoosePdu &pdu);

    /// 数据集值已映射到 61850 点引用（ied, ref, value）
    void refReceived(const QString &ied, const QString &ref, const QVariant &value);

private:
    GooseSocket *m_socket;
    QVector<GooseChannel> m_channels;        // 已知通道（含 refs）
    QMap<QString, int> m_datSetChannel;      // datSet → 通道索引
};
