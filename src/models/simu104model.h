#pragma once

#include <QAbstractTableModel>
#include <QDateTime>
#include <QVector>
#include <QList>
#include <QString>
#include <QHash>
#include "dbtypes.h"

/// 104 主站模拟点表行数据
struct Simu104Point {
    int mappingId = 0;          // RCD 聚合映射 ID，人工确认按此精确回写
    int rcdPointId = 0;
    int rcdPointNo = 0;
    QString rcdName;
    QString rcdReference;
    int ioa = 0;
    int asdu = 0;               // 主站点表公共地址（用于与通道 ASDU 一致性校验）
    int masterPointId = 0;
    int masterPointNo = 0;
    QString masterName;
    QString iedName;
    int pointType = 0;          // 以 RCD 类型为准：1遥信 2遥测 3遥控 4遥调
    bool masterMapped = false;  // 关联主站点且具有有效 IOA
    QString mappingState;       // 已映射 / 未映射 / 类型不一致
    QString currentValue;       // 遥信: "合"/"分", 遥测: "126.35"
    QString quality;            // "GOOD" / "BAD"
    QDateTime updateTime;

    // ---- 人工确认工作流（模拟主站接收侧）----
    QDateTime actionTime;       // 遥信动作时间（最近一次"合"）
    QDateTime resetTime;        // 遥信复归时间（最近一次"分"）
    QString manualResult;       // 人工确认结果：""（未确认）/ 已完成 / 未完成
};

/// 104 主站模拟点表 Model：每个 RCD 聚合映射固定生成一行。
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
        ColPointNo,
        ColName,
        ColMappingState,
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

    /// 从数据库加载所有点
    void loadFromDB(int projectId);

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

    /// 返回点表中出现的全部公共地址（去重排序；未配置 asdu=0 的点不计入）
    QList<int> distinctAsdu() const;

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
    QHash<quint64, QVector<int>> m_ioaToRows; ///< (RCD类型,主站IOA)→行号列表，保留歧义映射
    static const QStringList s_headers;
};
