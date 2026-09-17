#pragma once

#include <QObject>
#include "report/reporttypes.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"

class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QWidget;
class ProjectUiContext;
class BackendVerifyController;

/// 验收报告控制器所需的最小页面控件集合。
struct ReportPageView
{
    QPushButton *btn_rpt_export_excel = nullptr;
    QPushButton *btn_rpt_export_pdf = nullptr;
    QPushButton *btn_rpt_refresh = nullptr;
    QComboBox *cmb_rpt_sequence_run = nullptr;
    QComboBox *cmb_rpt_status = nullptr;
    QComboBox *cmb_rpt_type = nullptr;
    QGroupBox *grp_rpt_backend = nullptr;
    QGroupBox *grp_rpt_fail = nullptr;
    QGroupBox *grp_rpt_pass = nullptr;
    QGroupBox *grp_rpt_rate = nullptr;
    QGroupBox *grp_rpt_total = nullptr;
    QLabel *lbl_rpt_backend = nullptr;
    QLabel *lbl_rpt_backend_title = nullptr;
    QLabel *lbl_rpt_detail_title = nullptr;
    QLabel *lbl_rpt_fail = nullptr;
    QLabel *lbl_rpt_info = nullptr;
    QLabel *lbl_rpt_pass = nullptr;
    QLabel *lbl_rpt_rate = nullptr;
    QLabel *lbl_rpt_sequence_run = nullptr;
    QLabel *lbl_rpt_summary = nullptr;
    QLabel *lbl_rpt_title = nullptr;
    QLabel *lbl_rpt_total = nullptr;
    QLabel *lbl_rpt_typestat_title = nullptr;
    QLineEdit *le_rpt_filter = nullptr;
    QDoubleSpinBox *spb_bv_threshold = nullptr;
    QSpinBox *spb_bv_window = nullptr;
    QTableWidget *tbw_rpt_backend = nullptr;
    QTableWidget *tbw_rpt_detail = nullptr;
    QTableWidget *tbw_rpt_typestat = nullptr;
    QWidget *w_rpt_right = nullptr;
};

/// 验收报告页控制器（验收报告页）
///
/// 控件全部声明在 mainwindow.ui，本类只做报告数据加载、表格展示与
/// Excel/PDF 导出接线，与 StationRemoteCheckController 等页面控制器保持同一模式。
class ReportPageController : public QObject
{
    Q_OBJECT
public:
    explicit ReportPageController(const ReportPageView &view,
                                  QWidget *window,
                                  ProjectUiContext *projectContext,
                                  BackendVerifyController *backendController);

    /// 初始化表格列/下拉项并绑定信号（initAcceptanceReportPage 调用）
    void init();

    /// 复位界面（切换/关闭工程时调用）
    void reset();

    /// 重新构建报告数据并刷新界面（进入验收报告页/切工程时调用）
    void refresh();
    /// 刷新顺序转发报告并优先选中刚结束的运行记录。
    void refreshSequenceForwardingRun(int runId);

private slots:
    void onExportExcel();
    void onExportPdf();

private:
    void fillStatCards();
    void fillTypeTable();
    void fillBackendTable();
    /// 根据工程模式统一配置页面标题、筛选条件、统计卡片与明细列。
    void configureForMode();
    /// 以顺序转发运行记录构建主报告页数据，而非复用验收点映射结果。
    void buildSequenceForwardingReport();
    void rebuildDetailTable();
    bool filterRow(const ReportRow &row) const;
    void appendRow(QTableWidget *table, const ReportRow &row, bool colored);
    bool authorizeReportSignature(ReportData *signedData);
    bool sealExportedReport(const QString &filePath, const ReportData &signedData);

    ReportPageView m_view;
    QWidget *m_window;
    ProjectUiContext *m_projectContext;
    BackendVerifyController *m_backendController;
    ReportData m_data;   // 最近一次构建的报告数据（供导出使用）
    SequenceForwardingRunRecord m_sequenceRun;
    QVector<SequenceForwardingRunRecord> m_sequenceRuns;
    QVector<SequenceForwardingResultRecord> m_sequenceResults;
    QVector<SequenceForwardingAttemptRecord> m_sequenceAttempts;
    int m_requestedSequenceRunId = 0;
};
