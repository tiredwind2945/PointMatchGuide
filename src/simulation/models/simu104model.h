#pragma once

#include <QAbstractTableModel>
#include <QVector>
#include <QList>
#include <QString>
#include <QHash>
#include "projectdata/pointtypes.h"
#include "simulation/core/simulationpointtypes.h"

/// 104 主站模拟点表 Model：每个 RCD 点固定生成一行，通信地址由 RCD 点号换算。
class Simu104Model : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        ColRcdPointNo = 0,
        ColRcdName,
        ColRcdReference,
        ColType,
        ColIOA,
        ColIED,
        ColValue,
        ColQuality,
        ColTime,
        ColActionTime,   // 动作时间（遥信）
        ColResetTime,    // 复归时间（遥信）
        ColManualResult, // 人工确认（已完成/未完成）
        ColCount
    };

    explicit Simu104Model(QObject *parent = nullptr);

    // QAbstractTableModel interface
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /// 用 Controller 查询并转换好的点表快照重建模型。
    void loadPoints(QVector<Simu104Point> points);

    /// 更新遥信值（ts 为帧内时标，无效时用本地接收时间）
    void updateYXValue(int ioa, bool on, quint8 quality = 0,
                       const QDateTime &ts = {});

    /// 更新遥测值（ts 为帧内时标，无效时用本地接收时间）
    void updateYCValue(int ioa, float value, quint8 quality = 0,
                       const QDateTime &ts = {});

    /// 设置人工确认结果（""=清除 / 已完成 / 未完成），刷新"人工确认"列
    void setManualResult(int row, const QString &result);

    /// 按 IOA 查找行号，找不到返回 -1
    int findRowByIOA(int ioa, int pointType = PointType::Unknown) const;

    /// 获取指定行数据（带越界保护）
    const Simu104Point &pointAt(int row) const {
        static const Simu104Point empty;
        return (row >= 0 && row < m_points.size()) ? m_points[row] : empty;
    }

    int pointCount() const { return m_points.size(); }
    int yxCount() const;
    int ycCount() const;

    /// 返回所有去重的 IED 名称
    QStringList uniqueIEDNames() const;

signals:
    void pointChanged(int ioa, const QString &value);

private:
    QVector<Simu104Point> m_points;
    QHash<quint64, QVector<int>> m_ioaToRows; ///< (RCD类型,RCD换算IOA)→行号列表
    static const QStringList s_headers;
};
