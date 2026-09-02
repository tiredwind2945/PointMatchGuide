#pragma once

#include <QObject>
#include <QDateTime>
#include <QHash>
#include <QSet>
#include "pointmatch/common/core/ptmtypes.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class StationRemoteCheckEngine;
class QTableWidgetItem;
class QWidget;

/// 自动对点控制器（对点工作页 "站内远动校核" tab）
///
/// 控件全部声明在 mainwindow.ui，本类只做数据加载与信号接线，
/// 与 Simu104Controller 等页面控制器保持同一模式。
class StationRemoteCheckController : public QObject
{
    Q_OBJECT
public:
    explicit StationRemoteCheckController(Ui::MainWindow *ui, QWidget *window,
                                  StationRemoteCheckEngine *engine);

    /// 初始化下拉项/表格列并绑定信号（initPointCheckPage 调用）
    void init();

    /// 复位界面（切换/关闭工程时调用：清结果、停止引擎）
    void reset();

    /// 工程加载完成后刷新以 RCD 为基准的校核点表。
    void reloadPointTable();

    /// “断开全部通道”入口调用：停止任务并统一刷新结果页状态。
    void handleAllChannelsDisconnected();

signals:
    /// 请求 App 层切换站内校核高级调试区，避免 Controller 反向调用主窗口。
    void advancedDebugVisibilityRequested(bool visible);

private slots:
    void onStart();
    void onStop();
    void onPause();
    void onConfig();
    void onExport();
    void onTableDoubleClicked(int row, int column);
    void onPointStarted(int index, int total, const QString &name);
    void onPointFinished(const PtmResult &r);
    void onFinished(int total, int pass, int fail, PtmFinishReason reason);
    void refreshLinkStatus();

private:
    /// 进入批量或单点执行态，统一重置进度并锁定筛选控件。
    void prepareRunUi();
    /// 启动失败时恢复空闲态。
    void restoreIdleUi();
    void updateResultRow(const PtmResult &r);
    /// 应用 FilterHeaderView 的逐列包含条件，并刷新空闲态可见行统计。
    void refilterTable();
    QVector<int> checkedMappingIds() const;
    static QString pointTypeText(int pointType);
    static QString checkStatusText(const QString &status);
    static void applyStatusStyle(QTableWidgetItem *item, const QString &status);

    Ui::MainWindow *ui;
    QWidget *m_window;
    StationRemoteCheckEngine *m_engine = nullptr;
    QDateTime m_startTime;
    int m_finishedCount = 0;
    QHash<int, int> m_mappingRows;
    QHash<int, QString> m_columnFilters;
    QSet<int> m_selectedMappingIds;
    QSet<int> m_knownMappingIds;
    bool m_selectionInitialized = false;
    bool m_loadingTable = false;
};
