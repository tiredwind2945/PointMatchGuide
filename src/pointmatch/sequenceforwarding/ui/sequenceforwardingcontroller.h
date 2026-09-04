#pragma once

#include "projectdata/pointtypes.h"
#include <QObject>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <QVector>

#include <functional>

#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"
#include "pointmatch/common/ui/pointmatchstatus.h"

class QCheckBox;
class QTableWidget;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPoint;
class QPushButton;
class QRadioButton;
class QSpinBox;
class SequenceForwardingEngine;
enum class SequenceForwardingFinishReason;
struct SequenceForwardingItem;
struct SequenceForwardingResult;
enum class PointMatchReadiness;

/// 顺序转发控制器所需的最小页面控件集合。
struct SequenceForwardingView
{
    QPushButton *btn_sequence_forwarding_manual_session = nullptr;
    QPushButton *btn_sequence_forwarding_yc_pause = nullptr;
    QPushButton *btn_sequence_forwarding_yc_start = nullptr;
    QPushButton *btn_sequence_forwarding_yc_stop = nullptr;
    QPushButton *btn_sequence_forwarding_yx_pause = nullptr;
    QPushButton *btn_sequence_forwarding_yx_start = nullptr;
    QPushButton *btn_sequence_forwarding_yx_stop = nullptr;
    QCheckBox *chk_sequence_forwarding_yc_failures_only = nullptr;
    QCheckBox *chk_sequence_forwarding_yx_failures_only = nullptr;
    QDoubleSpinBox *dsb_sequence_forwarding_yc_offset = nullptr;
    QLabel *lbl_sequence_forwarding_interval = nullptr;
    QLabel *lbl_sequence_forwarding_retry = nullptr;
    PointMatchStatusView operationStatus;
    QLabel *lbl_sequence_forwarding_yc_executable = nullptr;
    QLabel *lbl_sequence_forwarding_yc_failed = nullptr;
    QLabel *lbl_sequence_forwarding_yc_interval = nullptr;
    QLabel *lbl_sequence_forwarding_yc_offset = nullptr;
    QLabel *lbl_sequence_forwarding_yc_retry = nullptr;
    QLabel *lbl_sequence_forwarding_yc_succeeded = nullptr;
    QLabel *lbl_sequence_forwarding_yc_total = nullptr;
    QLabel *lbl_sequence_forwarding_yc_unmapped = nullptr;
    QLabel *lbl_sequence_forwarding_yx_executable = nullptr;
    QLabel *lbl_sequence_forwarding_yx_failed = nullptr;
    QLabel *lbl_sequence_forwarding_yx_rule = nullptr;
    QLabel *lbl_sequence_forwarding_yx_succeeded = nullptr;
    QLabel *lbl_sequence_forwarding_yx_total = nullptr;
    QLabel *lbl_sequence_forwarding_yx_unmapped = nullptr;
    QRadioButton *rdo_sequence_forwarding_automatic = nullptr;
    QRadioButton *rdo_sequence_forwarding_manual = nullptr;
    QSpinBox *spb_sequence_forwarding_interval = nullptr;
    QSpinBox *spb_sequence_forwarding_retry = nullptr;
    QSpinBox *spb_sequence_forwarding_yc_interval = nullptr;
    QSpinBox *spb_sequence_forwarding_yc_retry = nullptr;
    QTableWidget *tbw_sequence_forwarding_yc = nullptr;
    QTableWidget *tbw_sequence_forwarding_yx = nullptr;
};

/// 顺序转发页面控制器。
///
/// 负责顺序任务预览、参数快照、运行记录和执行报告的页面编排。
class SequenceForwardingController : public QObject
{
    Q_OBJECT
public:
    using ManualSessionConfirmation = std::function<bool(const QString &detail)>;

    explicit SequenceForwardingController(const SequenceForwardingView &view,
                                          SequenceForwardingEngine *engine,
                                          ManualSessionConfirmation confirmation = {});

    /// 初始化两张任务表及其不可执行的开始按钮。
    void init();
    /// 工程打开、RCD/SCD/映射重新导入后刷新两种点类型的预览。
    void reloadTaskTables();
    /// 页面切换时仅在尚未加载当前工程时补充加载，避免重复同步重建大点表。
    void ensureTaskTablesLoaded();
    /// 工程关闭时清空预览，避免显示上一工程数据。
    void reset();
    /// 停止通信或关闭窗口时无交互收口当前手动批次，保留已写入的现场记录。
    void interruptManualSession();

signals:
    /// 运行结束后通知主报告页刷新并选中本轮顺序转发记录。
    void reportDataChanged(int runId);
    /// 自动任务自然完成且报告记录可靠落库后，交由 App 层提示并提供报告页入口。
    void automaticRunCompleted(int runId, int pointType, int total, int completed,
                               int succeeded, int failed);

private:
    void setupTable(QTableWidget *table);
    void setupFilterHeader(QTableWidget *table);
    void clearTaskFilters(QTableWidget *table, QCheckBox *failuresOnly);
    void reloadTaskTable(QTableWidget *table, int pointType);
    QVector<int> rowsForRcdPointId(QTableWidget *table, int rcdPointId) const;
    void refilterTable(QTableWidget *table);
    void refilterRow(QTableWidget *table, int row);
    /// 只保存用户确认的子信号并更新对应行，不重建整个任务表。
    void selectMergedChild(QTableWidget *table, int pointType, int projectId,
                           int rcdPointId, QComboBox *combo, int index);
    void showTaskContextMenu(QTableWidget *table, const QPoint &position);
    void setAllExecutableSelected(QTableWidget *table, bool selected);
    /// 运行快照创建后冻结两张任务表，避免运行中修改选择或合成子信号。
    void setTaskTableInteractionLocked(QTableWidget *table, bool locked);
    QVector<SequenceForwardingItem> buildSnapshot(int pointType, QString *errorMessage,
                                                   int onlyRcdPointId = 0,
                                                   bool forceManual = false) const;
    QVector<SequenceForwardingItem> buildItems(
        int pointType, const QSet<int> &rcdPointIds,
        const QHash<int, QVariant> &manualValues = {}) const;
    /// 冻结开始时两张表的全部可执行点；筛选和自动任务勾选不改变手动批次范围。
    QVector<SequenceForwardingItem> buildManualSessionSnapshot() const;
    bool isManualTransferMode() const;
    bool isManualSessionActive() const { return m_manualSessionRunId > 0; }
    void startManualSession();
    void requestFinishManualSession();
    bool finishManualSession(const QString &state);
    void clearManualSessionState();
    int persistedQueueIndex(int engineQueueIndex, int rcdPointId) const;
    QString manualSessionWarningText(
        const SequenceForwardingManualSessionProgress &progress) const;
    /// 生产环境显示确认框；测试可注入无窗口回调验证同一分支。
    bool confirmIncompleteManualSession(const QString &detail) const;
    void applyTransferMode(int pointType);
    QVariant manualValueForRow(QTableWidget *table, int row, int pointType) const;
    void createNextValueCell(QTableWidget *table, int row, int pointType,
                             int rcdPointId, int pointNo);
    /// 偏移量变化后统一重置手动遥测值，保证表格展示与共享参数立即一致。
    void resetManualYcValues(double ycValueOffset);
    SequenceForwardingConfig currentConfig() const;
    void loadConfig();
    void saveConfig();
    /// 按当前全局转发方式刷新共享底栏，配置恢复与用户切换使用同一套指引。
    void publishTransferModeGuidance();
    void startCurrentType(int pointType);
    /// 单点转发返回结构化实时就绪状态，避免把 IED 离线与点位错误混为一类。
    PointMatchReadiness singlePointReadiness(QTableWidget *table, int row) const;
    /// 标记一次运行时不可执行原因，并仅跟踪该行用于通信恢复后的局部复查。
    void setRuntimeUnavailableReason(QTableWidget *table, int row,
                                     PointMatchReadiness readiness);
    /// 只复查曾因通信状态失败的行，不扫描完整任务表。
    void refreshRuntimeUnavailableReasons();
    /// 把双击单点的下一次发送值同步写入缓存和只读展示单元格。
    bool setManualValueForRow(QTableWidget *table, int pointType, int row,
                              const QVariant &value, bool updateActions = true);
    /// 单点手动遥测完成后推进该行下一次发送值；失败结果保留原值重试。
    void advanceSingleManualYcValue(const SequenceForwardingResult &result);
    /// 双击遥信失败后重新读取模型值，保证表格与下一次反向变位方向一致。
    void syncFailedSingleYxValue(const SequenceForwardingResult &result);
    /// 单点遥测值缺失时按共享偏移量恢复；遥信只允许实时反向变位。
    bool ensureSinglePointManualValue(QTableWidget *table, int pointType, int row);
    void startSinglePoint(QTableWidget *table, int pointType, int row,
                          bool useInvertedYxValue = false);
    bool startType(int pointType, int onlyRcdPointId = 0, bool forceManual = false,
                   bool advanceManualYcAfterSuccess = false,
                   const QVariant &singleInitialYxValue = {});
    void updateActionButtons();
    void updateRowState(const SequenceForwardingResult &result);
    /// 将指定点在本轮成功后达到的累计验收状态投影到任务表。
    void applyAcceptanceStatus(QTableWidget *table, int pointType, int rcdPointId);
    /// 工程重载或取消空批次时恢复跨多轮累计的“已验收”状态。
    void applyAcceptanceStatuses(QTableWidget *table, int pointType,
                                 const QSet<int> &excludedRcdIds = {});
    void persistResult(const SequenceForwardingResult &result);
    void persistAttempt(const SequenceForwardingAttemptRecord &attempt);
    void finishActiveRun(int total, int completed, int succeeded, int failed,
                         SequenceForwardingFinishReason reason);
    void setStatusText(int pointType, const QString &text);
    void setTaskStatistics(int pointType, int total, int executable, int unmapped);
    /// 更新本轮已完成的成功/失败统计，不把未执行点计入失败。
    void setRunStatistics(int pointType, int succeeded, int failed);

    SequenceForwardingView m_view;
    SequenceForwardingEngine *m_engine = nullptr;
    ManualSessionConfirmation m_manualSessionConfirmation;
    int m_activeRunId = 0;
    int m_activeProjectId = 0;
    int m_activePointType = PointType::Unknown;
    /// 手动模式从“开始”到“结束”共用一个混合类型运行记录；单点 Engine 运行只是其子操作。
    int m_manualSessionRunId = 0;
    QHash<int, int> m_manualSessionQueueByRcdPoint;
    QHash<int, SequenceForwardingItem> m_manualSessionItems;
    QHash<int, int> m_manualSessionAttemptCountByQueue;
    int m_activeManualAttemptOffset = 0;
    bool m_manualSessionInterruptionPending = false;
    /// 手动单点因目标链路丢失进入暂停时，自动取消本次发送并保留手动批次。
    bool m_manualDispatchLinkLost = false;
    bool m_persistenceFailed = false;
    bool m_resetPending = false;
    QHash<QTableWidget *, QHash<int, QString>> m_columnFilters;
    /// 运行期按稳定 RCD 主键直达展示行，避免每次双击和回执都遍历千行任务表。
    QHash<QTableWidget *, QHash<int, QVector<int>>> m_taskRowsByRcdPointId;
    /// 两个 Tab 独立记录本轮已落地的逐点结果，供失败筛选和统计展示。
    QHash<int, int> m_runSucceededCounts;
    QHash<int, int> m_runFailedCounts;
    /// 手动批次按 RCD 点保存最新终态，统计与报告的“每点最终结果”口径一致。
    QHash<int, QString> m_manualSessionResultStatuses;
    /// 双击单点的下一次发送值；以稳定的 RCD 主键保存，页面重载不丢失。
    QHash<int, QVariant> m_manualValues;
    int m_manualValuesProjectId = 0;
    /// 从成功 attempt 恢复并在本次运行中持续累计的逐点验收进度。
    QHash<int, SequenceForwardingAcceptanceProgress> m_acceptanceProgress;
    /// 手动批次只按本轮成功值判定即时“已验收”，不能复用历史半状态。
    QHash<int, SequenceForwardingAcceptanceProgress> m_manualSessionAcceptanceProgress;
    /// 每张表仅保存曾被实时通信门禁拦截的行；通信风暴下不触发全表刷新。
    QHash<QTableWidget *, QSet<int>> m_runtimeUnavailableRows;
    /// 合并密集的 Client 上下线通知，避免 170 个 IED 接入时重复刷新原因。
    QTimer m_runtimeReasonRefreshTimer;
    /// 仅标记由双击发起的单点手动遥测，成功后推进下一次发送值。
    int m_advancingManualYcPointId = 0;
    /// 仅用于页面切换的轻量判断；导入完成时仍通过 reloadTaskTables 强制刷新。
    int m_loadedProjectId = 0;
    bool m_taskTablesLoaded = false;
    /// 页面模式控件状态只依赖模式和运行态，与每个 IED 的接入通知无关。
    QHash<int, QPair<bool, bool>> m_appliedTransferModes;
    /// 当前任务表对应的数据快照；导入/工程刷新时替换，单行编辑不再全库重读。
    QHash<int, RcdPointRecord> m_taskRcdPoints;
    QVector<RcdPointRecord> m_taskRcdPointList;
    QVector<MasterPointRecord> m_taskMasterPoints;
    QVector<PointMappingRecord> m_taskPointMappings;
    QHash<int, QVector<PointMappingRecord>> m_taskMappings;
    QHash<QString, ScdPointRecord> m_taskScdByReference;
    QHash<int, QVector<RcdMergedMemberRecord>> m_taskMergedMembers;
    int m_taskMasterYxOffset = 0;
    int m_taskMasterYcOffset = 0;
};
