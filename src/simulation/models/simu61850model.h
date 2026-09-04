#pragma once

#include <QAbstractTableModel>
#include <QVector>
#include <QMap>
#include <QHash>
#include <QSet>
#include "simulation/core/simulationpointtypes.h"

/// 61850 主站模拟点表 Model（10列）
class Simu61850Model : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        ColName = 0,    // 点名称/描述
        ColIED,         // IED 名称
        ColLN,          // LN类+实例号
        ColFC,          // 功能约束
        ColRef,         // Reference
        ColType,        // 遥信/遥测
        ColValue,       // 当前值
        ColSimValue,    // 模拟值
        ColQuality,     // 品质
        ColTime,        // 更新时间
        ColCount
    };

    explicit Simu61850Model(QObject *parent = nullptr);

    // QAbstractTableModel interface
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /// 用 Controller 查询并转换好的点表快照重建模型。
    void loadPoints(QVector<Simu61850Point> points);

    /// 点操作能力（UI 菜单/双击行为按此分派）
    PointAction pointAction(int row) const;

    /// 遥信变位（合↔分）
    void toggleYX(int row);

    /// 保护动作触发：置 1 发变位；已为 1 则先复位再触发（主站能收到新动作事件）
    void triggerYX(int row);

    /// 设置遥信值（供 MMS Write 落地使用）
    bool setYXValue(int row, bool value, quint8 quality = 0,
                    const QDateTime &timestamp = {});

    /// 设置遥测模拟值
    bool setYCSimValue(int row, double value, quint8 quality = 0,
                       const QDateTime &timestamp = {});

    /// 设置当前值（用于接收 Report 回写）
    void setCurrentValue(int row, const QVariant &value);

    /// 设置品质（bad=true 置 IV 无效位并触发 Report）
    void setPointQuality(int row, bool bad);

    /// 依服务与 Client Association 状态批量设置 IED 运行态。
    /// 一次遍历全点表，并将连续变更行合并为 dataChanged 通知，避免在多 IED
    /// 工程中按 IED 重复扫描点表、逐行刷新导致界面卡顿。
    void setIedRunningStates(bool serverRunning, const QSet<QString> &connectedIeds);
    /// 单个 Association 变化仅更新所属 IED 的连续行，不扫描其他 IED。
    void setIedRunningState(const QString &iedName, bool running);

    /// 用 P6 模型的 DO 描述覆盖点表描述（与客户端显示一致，引用经匹配）
    void applyP6Descs(const QMap<QString, QString> &p6Descs);

    /// 用 DOI 描述覆盖点表描述（键 = "完整域/LN.DO"，保留 IED 归属）
    void applyDoiDescs(const QMap<QString, QString> &doiDescs);

    /// 自动模拟：对指定行进行一步递增
    void autoStep(int row, double step, double minVal, double maxVal);

    /// 按 reference 查找行号，找不到返回 -1
    int findRowByRef(const QString &ref) const;

    /// 按 P6 内部引用（LD/LN$FC$DO$DA，不含 IED 前缀）查找行号；
    /// 遥测值节点 mag.f/cVal.mag.f 与点表 stVal 写法双向兼容。
    /// 找不到返回 -1
    int findRowByP6Ref(const QString &p6Ref) const;

    /// 按 reference 查找行号（带 IED 限定）
    int findRowByIedRef(const QString &ied, const QString &ref) const;

    /// 获取指定行数据（带越界保护）
    const Simu61850Point &pointAt(int row) const {
        static const Simu61850Point empty;
        return (row >= 0 && row < m_points.size()) ? m_points[row] : empty;
    }

    int pointCount() const { return m_points.size(); }
    int yxCount() const;
    int ycCount() const;

    /// 返回所有去重的 IED 名称
    QStringList uniqueIEDNames() const;

    /// 返回所有去重的 FC 值
    QStringList uniqueFCs() const;

    /// 获取所有点数据（用于批量操作）
    QVector<Simu61850Point> &points() { return m_points; }

    /// 全部遥信复位（分）；onlyRunning=true 时只复位已连接（有客户端）IED 的点
    void resetAllYX(bool onlyRunning = false);

    /// 全部恢复默认值；onlyRunning=true 时只复位已连接（有客户端）IED 的点
    void resetAllValues(bool onlyRunning = false);

    /// 清空所有点数据（不访问数据库，用于工程关闭时复位）
    void clear();

signals:
    /// 数据变化时发射，用于触发 Report
    void pointChanged(const QString &ied, const QString &ref,
                      const QVariant &value, quint8 quality,
                      const QDateTime &timestamp);

private:
    /// 重建各类 reference → 行号索引（loadPoints/clear 后调用）
    void rebuildRefIndex();

    QVector<Simu61850Point> m_points;
    QHash<QString, int> m_refIndex;   // reference → 行号，加速 MMS Read/Write 查找
    QHash<QString, int> m_p6RefIndex; // 完整/剥 IED 前缀的 P6 reference → 行号
    QHash<QString, int> m_iedRefIndex; // IED + reference → 行号
};
