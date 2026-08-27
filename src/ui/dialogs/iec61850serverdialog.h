#pragma once

#include <QDateTime>
#include <QDialog>
#include <QTimer>
#include <QMap>
#include <QStringList>
#include <memory>

#include "include/communicationfacades.h"

QT_BEGIN_NAMESPACE
class QTreeWidgetItem;
QT_END_NAMESPACE

namespace Ui { class Iec61850ServerDialog; }

/// 61850 服务端应用界面（独立版装置模拟）
///
/// 直接加载 SCD 文件运行 MMS 服务，功能对齐主窗口"61850装置模拟"页：
/// 点表展示（IED/类型/FC/关键字过滤 + IED 树联动）、遥信变位/遥测修改值
/// （修改即触发报告上送）、批量复位/恢复默认/全部发送、周期/随机/正弦
/// 自动模拟、连接/报告状态与事件/报文日志。
class Iec61850ServerDialog : public QDialog
{
    Q_OBJECT
public:
    explicit Iec61850ServerDialog(QWidget *parent = nullptr);
    ~Iec61850ServerDialog() override;

private slots:
    void onChooseScd();
    void onStart();
    void onStop();
    void onReload();
    void onServerStateChanged(Ported61850Server::ServerState state);
    void onServerEvent(const QString &event);
    void onServerError(const PowerComm::Error &error);
    /// 主站 MMS Write/遥控落地后同步独立模拟页显示值。
    void onMmsWriteRequested(const QString &reference, const QVariant &value);
    void onRowDoubleClicked(int row, int column);
    void updateStatus();
    // 过滤与 IED 树
    void onFilterChanged();
    void onRefresh();
    void onIedSearchChanged(const QString &text);
    void onIedItemClicked(QTreeWidgetItem *item, int column);
    // 批量操作
    void onResetAllYx();
    void onResetAllValues();
    void onSendAll();
    // 自动模拟
    void onAutoStart();
    void onAutoStop();
    void onAutoTick();

private:
    struct PointRow {
        QString ref;         ///< DO 级引用（P6 形式）
        QString desc;
        QString ied;         ///< 所属 IED 名（由 P6 节点取得）
        QString fc;          ///< 功能约束 ST/MX/CO/SP
        int type = 0;        ///< PointType（由 FC 推导）
        bool yxOn = false;
        double ycValue = 0.0;
        quint8 quality = 0;  ///< 内部约定 bit5=BAD（Iec61850Server::updateData 约定）
    };

    void appendEvent(const QString &event);
    /// 服务尚未启动时，使用 SCD 解析结果立即刷新 IED 树预览。
    void populateIedPreview(const QStringList &iedNames);
    void buildPointTable();
    void refreshTable();
    /// 单点行刷新（值/品质列），避免整表重建（自动模拟高频调用）
    void updatePointRow(const QString &ref);
    QString valueText(const PointRow &pt) const;
    /// 按筛选条件（IED/类型/FC/关键字）隐藏/显示点表行
    void applyFilter();
    /// 依据 m_points 重建 IED 树与 IED/FC 过滤下拉
    void populateIedTree();
    /// 按服务状态与客户端连接刷新 IED 树"状态"列
    void updateIedTreeStatus();
    /// 批量与自动模拟按钮可用性：运行中且有客户端连接才可用
    void updateActionButtons();
    /// 停止自动模拟定时器并复位状态（不记日志，供状态切换调用）
    void stopAutoSim();

    std::unique_ptr<Ui::Iec61850ServerDialog> ui;
    Ported61850Server m_server;
    QTimer m_statusTimer;
    QDateTime m_startTime;
    QMap<QString, PointRow> m_points;   ///< ref → 行数据
    QMap<QString, int> m_rowByRef;      ///< ref → 表格行号（refreshTable 重建）

    // 客户端连接跟踪（IED 树状态列与接收方判定）
    QMap<QString, QString> m_clientIeds;    ///< 客户端IP → 绑定的IED名
    QMap<QString, int> m_clientCounts;      ///< 客户端IP → association 数

    // 自动模拟状态
    QTimer m_autoTimer;
    QString m_autoRef;                   ///< 自动模拟目标点（空 = 未启动）
    int m_autoTick = 0;
    double m_autoStep = 1.0;
    double m_autoMin = 0.0;
    double m_autoMax = 300.0;

    bool m_reloadPending = false;        ///< 重新加载：停止受理后待自动重启
};
