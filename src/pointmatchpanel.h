#pragma once

#include <QWidget>
#include "ptm_types.h"

class PointMatchEngine;
class QComboBox;
class QPushButton;
class QProgressBar;
class QLabel;
class QTableWidget;

/// 自动对点执行面板（页面4 "自动对点" tab 的常驻内容）
///
/// 选择待测范围/类型，驱动 PointMatchEngine 逐点对点，实时展示进度、
/// 结果表与汇总统计。非模态：切到主站模拟/装置模拟 tab 时引擎继续执行。
class PointMatchPanel : public QWidget
{
    Q_OBJECT
public:
    explicit PointMatchPanel(PointMatchEngine *engine, QWidget *parent = nullptr);

    /// 复位界面（关闭工程时调用：清结果、停止引擎）
    void reset();

private slots:
    void onStart();
    void onStop();
    void onPointStarted(int index, int total, const QString &name);
    void onPointFinished(const PtmResult &r);
    void onFinished(int total, int pass, int fail);

private:
    void appendRow(const PtmResult &r);

    PointMatchEngine *m_engine = nullptr;
    QComboBox *m_scope = nullptr;     // 全部/AUTO/MANUAL/UNMAPPED/仅未测/仅失败
    QComboBox *m_type = nullptr;      // 全部/遥信/遥测/遥控/遥调
    QPushButton *m_btnStart = nullptr;
    QPushButton *m_btnStop = nullptr;
    QProgressBar *m_progress = nullptr;
    QLabel *m_current = nullptr;
    QLabel *m_summary = nullptr;
    QTableWidget *m_table = nullptr;
    int m_finishedCount = 0;
};
