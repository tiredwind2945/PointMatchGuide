#pragma once

#include <QObject>
#include <QMap>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QPoint>
#include <QPointer>
#include <QTimer>
#include "projectdata/validate/validationstate.h"
#include "projectdata/validate/validatetypes.h"
#include "integration/powercomm/dataparsers.h"
#include "projectdata/validate/filevalidationworker.h"
#include "projectdata/validate/coherencecheckworker.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressDialog;
class QPushButton;
class QRadioButton;
class QTableWidget;
class QThread;
class QWidget;
class ProjectUiContext;

/// 静态校验控制器所需的最小页面控件集合。
struct ValidationView
{
    QPushButton *btn_dataverify = nullptr;
    QPushButton *btn_export_coherence = nullptr;
    QPushButton *btn_export_file = nullptr;
    QPushButton *btn_file_diff = nullptr;
    QPushButton *btn_mapping_manage = nullptr;
    QPushButton *btn_verify_coherence = nullptr;
    QPushButton *btn_vertify_file = nullptr;
    QCheckBox *chk_fv_cime = nullptr;
    QCheckBox *chk_fv_pointtable = nullptr;
    QCheckBox *chk_fv_rcd = nullptr;
    QCheckBox *chk_fv_scd = nullptr;
    QComboBox *cmb_filter_type = nullptr;
    QLabel *lbl_ci_breakdown = nullptr;
    QLabel *lbl_ci_fail = nullptr;
    QLabel *lbl_ci_manual = nullptr;
    QLabel *lbl_ci_pass = nullptr;
    QLabel *lbl_ci_rate = nullptr;
    QLabel *lbl_ci_rate_types = nullptr;
    QLabel *lbl_ci_synthetic = nullptr;
    QLabel *lbl_ci_total = nullptr;
    QLabel *lbl_ci_yc = nullptr;
    QLabel *lbl_ci_yx = nullptr;
    QLabel *lbl_fv_cime_path = nullptr;
    QLabel *lbl_fv_err = nullptr;
    QLabel *lbl_fv_info = nullptr;
    QLabel *lbl_fv_point_path = nullptr;
    QLabel *lbl_fv_rcd_path = nullptr;
    QLabel *lbl_fv_scd_path = nullptr;
    QLabel *lbl_fv_warn = nullptr;
    QLabel *lbl_ov_check_time = nullptr;
    QLabel *lbl_ov_cime_result = nullptr;
    QLabel *lbl_ov_cime_status = nullptr;
    QLabel *lbl_ov_create_time = nullptr;
    QLabel *lbl_ov_file_err = nullptr;
    QLabel *lbl_ov_file_warn = nullptr;
    QLabel *lbl_ov_gate_result = nullptr;
    QLabel *lbl_ov_import_time = nullptr;
    QLabel *lbl_ov_manual = nullptr;
    QLabel *lbl_ov_manufacturer = nullptr;
    QLabel *lbl_ov_matched = nullptr;
    QLabel *lbl_ov_name_diff = nullptr;
    QLabel *lbl_ov_name_similar = nullptr;
    QLabel *lbl_ov_name_suspect = nullptr;
    QLabel *lbl_ov_point_result = nullptr;
    QLabel *lbl_ov_point_status = nullptr;
    QLabel *lbl_ov_project_name = nullptr;
    QLabel *lbl_ov_rcd_result = nullptr;
    QLabel *lbl_ov_rcd_status = nullptr;
    QLabel *lbl_ov_rcd_ver = nullptr;
    QLabel *lbl_ov_scd_result = nullptr;
    QLabel *lbl_ov_scd_status = nullptr;
    QLabel *lbl_ov_scd_ver = nullptr;
    QLabel *lbl_ov_station_name = nullptr;
    QLabel *lbl_ov_synthetic = nullptr;
    QLabel *lbl_ov_total_points = nullptr;
    QLabel *lbl_ov_unmatched = nullptr;
    QLabel *lbl_ov_voltage = nullptr;
    QLineEdit *le_filter_coherence = nullptr;
    QLineEdit *le_filter_file = nullptr;
    QRadioButton *rdo_all_page2 = nullptr;
    QRadioButton *rdo_yc_page2 = nullptr;
    QRadioButton *rdo_yx_page2 = nullptr;
    QTableWidget *tbw_dataverify = nullptr;
    QTableWidget *tbw_fv_problems = nullptr;
};

/// 静态校验控制器（数据校验页）
///
/// 职责：文件校验（SCD/RCD/主站点表）、SCD↔RCD 一致性校核、校验总览展示。
///       校验结果缓存与统计保存在本类内部，页面与数据导入页互不感知。
class ValidationController : public QObject
{
public:
    explicit ValidationController(const ValidationView &view,
                                  QWidget *window,
                                  ProjectUiContext *projectContext);
    ~ValidationController() override;

    /// 绑定数据校验页 的按钮、表格与筛选信号（initValidationPage 调用）
    void init();

    /// 更新文件路径/勾选状态（切换到校验页时调用）
    void onFileTypeChanged();

    /// 从数据库刷新一致性校验表格
    void refreshDataVerifyTable();

    /// 刷新一致性校验统计（总数/遥信/遥测/通过/失败/通过率）
    void updateCoherenceStats();

    /// 刷新校验总览上半部分（工程信息 + 文件状态）
    void updateOverviewTop();

    /// 刷新校验总览（文件校验 + 一致性校验结果）
    void updateOverviewUI();

    /// 重置文件校验/一致性校验的缓存状态
    void resetValidationState();

    /// 打开已有工程时重建两个校验明细页，不弹出一键校验汇总结果。
    void restoreExistingProjectValidation();

    /// 进入校验步骤时的页面刷新：保留已完成的本轮校验结果，
    /// 仅在无结果时重建一致性表格，最后统一刷新统计与总览。
    void refreshValidationPage();

private:
    /// 一键校验（原 slot_dataverify）：文件校验 + 一致性校验 + 统计弹窗
    void runAllChecks();

    /// 一键校验的统一编排；工程恢复时仅关闭最终汇总弹窗。
    void startAllChecks(bool showSummary);

    /// 文件校验（原 slot_vertifyfile）
    void runFileValidation();

    /// 一致性校验（原 slot_verifyCoherence）
    void runCoherenceCheck();

    /// 文件校验工作线程结束（合并结果 + 刷新统计 + 更新最近校验时间）
    void onFileValidationFinished(const ValidateResult &result,
                                  const QStringList &categories,
                                  QProgressDialog *progress, QThread *thread);

    /// 一致性校验工作线程结束（写回表格 + 刷新统计 + 更新最近校验时间）
    void onCoherenceFinished(const QVector<CoherenceRowResult> &results,
                             QProgressDialog *progress, QThread *thread);

    /// 最近校验时间写入工程 project_info.ini（校验结果不再入库，仅留时间戳追溯）
    void touchLastCheckTime();

    /// 一键校验等待队列：任一校验完成时调用，全部完成后弹出统计
    void onCheckCompleted();

    /// 一键校验统计弹窗（两项校验均完成后触发）
    void showAllChecksSummary();

    /// 按类型/关键字筛选校验结果表格
    void applyFilter();

    /// 叠加类型 Radio、关键字和 FilterHeaderView 逐列条件筛选一致性校验表格
    void applyCoherenceFilter();

    /// 一致性校验表格右键菜单：手动标记该点位已匹配（人工确认）
    void onDataVerifyContextMenu(const QPoint &pos);
    /// 将该行映射标记为 MANUAL（人工确认已匹配），并重跑校验按通过处理
    void markRowManuallyMatched(int row);
    /// 取消人工确认，恢复 AUTO 状态并重跑校验
    void clearRowManualMatch(int row);

    /// 从数据库组装 IED 列表（含 AccessPoint 与点位）
    QVector<IEDInfo> loadIedList();
    ValidationDataSnapshot buildValidationSnapshot(const QStringList &categories);
    void invalidateCoherenceResults();

    /// 当前工程是否已提供主站点表；决定一致性校验范围及主站列可见性。
    bool hasMasterStationTable() const;
    QString gateText(int errors, int warnings, bool allRowsChecked) const;

    ValidationView m_view;
    QWidget *m_window;
    ProjectUiContext *m_projectContext;
    ValidationSession m_session;
    QVector<QPointer<QThread>> m_threads; // 析构前等待工作线程，避免窗口关闭时销毁运行中线程。
    QTimer m_fileFilterTimer;
    QTimer m_coherenceFilterTimer;

    // ---- 校验缓存 ----
    ValidateResult m_lastValidateResult;
    ValidationDataSnapshot m_batchSnapshot;
    bool m_hasBatchSnapshot = false;
    QHash<int, CoherenceRowResult> m_coherenceResults;
    QVector<int> m_coherenceMappingIds;
    QMap<QString, QVector<ValidateItem>> m_categorizedResults;
    QMap<int, QString> m_coherenceColumnFilters; // 一致性表格逐列包含条件
    QSet<QString> m_validatedCategories;
    int m_coherencePassCount = 0;
    int m_coherenceFailCount = 0;
    int m_coherenceSuspectCount = 0;
    int m_coherenceDiffCount = 0;
    bool m_coherenceValidated = false;     // 是否已完成过一致性校验（含全人工/合成点场景）

    // ---- 工作线程状态 ----
    bool m_fileValidationRunning = false;  // 文件校验线程是否在运行
    bool m_coherenceRunning = false;       // 一致性校验线程是否在运行
    int m_pendingChecks = 0;               // 一键校验等待完成数
    bool m_showStatsAfter = false;         // 一键校验完成后是否弹统计
    bool m_suppressAllChecksSummary = false; // 打开已有工程时静默执行同一编排
    bool m_silentValidationBatch = false;    // 恢复批次不创建进度对话框
};
