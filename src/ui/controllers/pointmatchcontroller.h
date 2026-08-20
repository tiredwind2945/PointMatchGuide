#pragma once

#include <QObject>
#include <QDateTime>
#include <QHash>
#include "ptmtypes.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow;
class PointMatchEngine;
class QTableWidgetItem;

/// 自动对点控制器（页面4 "自动对点" tab）
///
/// 控件全部声明在 mainwindow.ui，本类只做数据加载与信号接线，
/// 与 Simu104Controller 等页面控制器保持同一模式。
class PointMatchController : public QObject
{
    Q_OBJECT
public:
    explicit PointMatchController(Ui::MainWindow *ui, MainWindow *window,
                                  PointMatchEngine *engine);

    /// 初始化下拉项/表格列并绑定信号（initPage4 调用）
    void init();

    /// 复位界面（切换/关闭工程时调用：清结果、停止引擎）
    void reset();

    /// 工程加载完成后刷新主站点表。
    void reloadPointTable();

private slots:
    void onStart();
    void onStop();
    void onPause();
    void onConfig();
    void onExport();
    void onTableDoubleClicked(int row, int column);
    void onPointStarted(int index, int total, const QString &name);
    void onPointFinished(const PtmResult &r);
    void onFinished(int total, int pass, int fail);
    void refreshLinkStatus();

private:
    void updateResultRow(const PtmResult &r);
    QVector<int> checkedMappingIds() const;
    static QString pointTypeText(int pointType);
    static QString checkStatusText(const QString &status);
    static void applyStatusStyle(QTableWidgetItem *item, const QString &status);

    Ui::MainWindow *ui;
    MainWindow *m_window;
    PointMatchEngine *m_engine = nullptr;
    QDateTime m_startTime;
    int m_finishedCount = 0;
    QHash<int, int> m_mappingRows;
    bool m_loadingTable = false;
};
