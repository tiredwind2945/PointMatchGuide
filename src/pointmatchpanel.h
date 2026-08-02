#pragma once

#include <QWidget>
#include <QDateTime>
#include "ptm_types.h"

class PointMatchEngine;
class QComboBox;
class QDoubleSpinBox;
class QPushButton;
class QProgressBar;
class QLabel;
class QTableWidget;
class QTimer;

/// 自动对点执行面板（页面4 "自动对点" tab 的常驻内容）
///
/// 提供：链路状态显示、待测范围/类型/测试值选择、开始/暂停/停止、
/// 实时进度与结果表、单点重测（双击失败行）、结果导出、耗时统计。
class PointMatchPanel : public QWidget
{
    Q_OBJECT
public:
    explicit PointMatchPanel(PointMatchEngine *engine, QWidget *parent = nullptr);

    /// 复位界面（关闭/切换工程时调用：清结果、停止引擎）
    void reset();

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
    void appendRow(const PtmResult &r);

    PointMatchEngine *m_engine = nullptr;
    QComboBox *m_scope = nullptr;
    QComboBox *m_type = nullptr;
    QDoubleSpinBox *m_testValue = nullptr;
    QPushButton *m_btnStart = nullptr;
    QPushButton *m_btnStop = nullptr;
    QPushButton *m_btnPause = nullptr;
    QPushButton *m_btnConfig = nullptr;
    QPushButton *m_btnExport = nullptr;
    QProgressBar *m_progress = nullptr;
    QLabel *m_current = nullptr;
    QLabel *m_summary = nullptr;
    QLabel *m_lblLink104 = nullptr;
    QLabel *m_lblLink61850 = nullptr;
    QLabel *m_lblLinkClient = nullptr;
    QLabel *m_lblLinkReport = nullptr;
    QTableWidget *m_table = nullptr;
    QTimer *m_statusTimer = nullptr;
    QDateTime m_startTime;
    int m_finishedCount = 0;
};
