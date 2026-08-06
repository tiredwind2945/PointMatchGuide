#pragma once

#include <QObject>
#include <QVector>
#include <QMap>
#include <QVariant>
#include "goose_types.h"

class GooseSocket;
class QTimer;

/// GOOSE 发布器（GSE TX）
///
/// 按 IEC 61850-8-1 行为仿真：
///   - 数据集点值变化 → stNum +1、sqNum 清零、立即发布；
///   - 心跳定时器（maxTime，默认 1000ms）→ 每拍 sqNum +1 并重发当前值。
/// 每个发布通道维护独立的 stNum/sqNum/数据集当前值与心跳定时器。
class GoosePublisher : public QObject
{
    Q_OBJECT
public:
    explicit GoosePublisher(GooseSocket *socket, QObject *parent = nullptr);

    /// 设置源 MAC（帧头源地址）
    void setSourceMac(const QString &mac) { m_srcMac = mac; }

    /// 注册一个发布通道（含 DataSet 引用）
    void addChannel(const GooseChannel &ch);

    /// 清空所有通道与心跳
    void clear();

    int channelCount() const { return m_channels.size(); }
    quint32 publishedCount() const { return m_publishedCount; }

public slots:
    /// 模型点值变化 → 更新对应通道数据集值并触发变位发布
    void onPointChanged(const QString &ied, const QString &ref,
                        const QVariant &value, quint8 quality);

signals:
    /// 发布了一帧（gocbRef）
    void published(const QString &gocbRef);

private:
    // 发布第 idx 个通道；dataChanged=true 表示数据变化（stNum 递增）
    void publishChannel(int idx, bool dataChanged);

    GooseSocket *m_socket;
    QString m_srcMac;
    QVector<GooseChannel> m_channels;
    QVector<quint32> m_stNum;
    QVector<quint32> m_sqNum;
    QVector<QVector<QVariant>> m_values;   // 各通道数据集当前值
    QVector<QTimer *> m_timers;            // 各通道心跳定时器
    QMap<QString, int> m_refChannel;       // 点引用 → 通道索引
    QMap<QString, int> m_refIndex;         // 点引用 → 通道内数据集索引
    quint32 m_publishedCount = 0;
};
