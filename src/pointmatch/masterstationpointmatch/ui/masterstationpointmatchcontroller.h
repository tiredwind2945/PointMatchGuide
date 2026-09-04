#pragma once

#include "pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h"
#include "pointmatch/common/ui/pointmatchstatus.h"

#include <QHash>
#include <QObject>

class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;
class QWidget;
class QTimer;
class Simu104Controller;
class Simu61850Controller;

/// 主厂站自动对点控制器所需的最小页面控件集合。
struct MasterStationPointMatchView
{
    QPushButton *btn_master_station_clear = nullptr;
    QPushButton *btn_master_station_pause = nullptr;
    QPushButton *btn_master_station_start = nullptr;
    QPushButton *btn_master_station_stop = nullptr;
    QComboBox *cmb_master_station_status = nullptr;
    QComboBox *cmb_master_station_type = nullptr;
    QLabel *lbl_master_station_104status = nullptr;
    QLabel *lbl_master_station_61850status = nullptr;
    QLabel *lbl_master_station_runstatus = nullptr;
    QLabel *lbl_master_station_summary = nullptr;
    PointMatchStatusView operationStatus;
    QTableWidget *tbw_master_station_result = nullptr;
};

/// 自动对点控制器（对点工作页 "主厂站自动对点" tab）
///
/// 控件全部声明在 mainwindow.ui，本类只做数据加载与信号接线，
/// 主厂站自动对点页面控制器，只负责编排界面和业务引擎。
class MasterStationPointMatchController final : public QObject
{
    Q_OBJECT
public:
    MasterStationPointMatchController(const MasterStationPointMatchView &view,
                                      QWidget *window,
                                      MasterStationPointMatchEngine *engine,
                                      Simu104Controller *simu104Controller,
                                      Simu61850Controller *simu61850Controller);

    void init();
    void reset();
    void reloadMappings();
    void handleAllChannelsDisconnected();

private:
    void onStart();
    void onPause();
    void onStop();
    void onClear();
    void onPointProcessed(const MasterStationPointMatchResult &result);
    void refreshStatus();
    void refilterTable();
    void updateSummary();
    /// 以 RCD 点表为唯一行基准预置页面；主站与 SCD 信息仅作为映射属性展示。
    void populatePointTable(const QVector<RcdPointRecord> &rcdPoints,
                            const QVector<PointMappingRecord> &mappings);
    void updateResultRow(int row, const MasterStationPointMatchResult &result);
    bool matchesRowFilter(const QString &typeText, const QString &statusText) const;
    /// 行定位键：(点类型, 归一化 104 IOA)，与引擎 mappingKey 同一套地址约定
    static quint64 rowKey(int pointType, int ioa);
    static QString pointTypeText(int pointType);
    static QString statusText(const QString &status);
    void showOperationStatus(PointMatchStatusLevel level, const QString &summary,
                             const QString &detail = {}) const;

    MasterStationPointMatchView m_view;
    QWidget *m_window = nullptr;
    MasterStationPointMatchEngine *m_engine = nullptr;
    Simu104Controller *m_simu104Controller = nullptr;
    Simu61850Controller *m_simu61850Controller = nullptr;
    QTimer *m_statusTimer = nullptr;
    /// 列宽自适应节流定时器：合并突发（总召）期间的逐点 resize，避免冻结 UI
    QTimer *m_resizeTimer = nullptr;
    int m_receivedCount = 0;
    int m_updatedCount = 0;
    int m_failedCount = 0;
    int m_pausedCount = 0; ///< 暂停期间收到的点数，与“异常”分开统计
    int m_pointCount = 0;
    int m_runId = 0; ///< 当前持久化运行标识；每次成功开始创建一条运行记录
    QHash<int, int> m_rowByMappingId;
    /// FilterHeaderView 的逐列包含匹配条件；与类型/状态下拉筛选叠加生效。
    QHash<int, QString> m_columnFilters;
    /// 没有 mappingId 的未知 104 点按（类型+归一化IOA）仅追加一行，
    /// 后续同点更新该异常行；RCD 基准的预置行均通过 mappingId 精确定位。
    QHash<quint64, int> m_rowByTypeIoa;
};
