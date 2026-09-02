#pragma once

#include <QObject>
#include "reportbuilder.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class QTableWidget;
class QWidget;
class ProjectUiContext;
class BackendVerifyController;

/// 验收报告页控制器（验收报告页）
///
/// 控件全部声明在 mainwindow.ui，本类只做报告数据加载、表格展示与
/// Excel/PDF 导出接线，与 StationRemoteCheckController 等页面控制器保持同一模式。
class ReportPageController : public QObject
{
    Q_OBJECT
public:
    explicit ReportPageController(Ui::MainWindow *ui,
                                  QWidget *window,
                                  ProjectUiContext *projectContext,
                                  BackendVerifyController *backendController);

    /// 初始化表格列/下拉项并绑定信号（initAcceptanceReportPage 调用）
    void init();

    /// 复位界面（切换/关闭工程时调用）
    void reset();

    /// 重新构建报告数据并刷新界面（进入验收报告页/切工程时调用）
    void refresh();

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

    Ui::MainWindow *ui;
    QWidget *m_window;
    ProjectUiContext *m_projectContext;
    BackendVerifyController *m_backendController;
    ReportData m_data;   // 最近一次构建的报告数据（供导出使用）
    SequenceForwardingRunRecord m_sequenceRun;
    QVector<SequenceForwardingRunRecord> m_sequenceRuns;
    QVector<SequenceForwardingResultRecord> m_sequenceResults;
    QVector<SequenceForwardingAttemptRecord> m_sequenceAttempts;
};
