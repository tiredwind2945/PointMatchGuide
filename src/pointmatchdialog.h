#pragma once

#include <QDialog>
#include "ptm_types.h"

class PointMatchEngine;
class QComboBox;
class QPushButton;
class QProgressBar;
class QLabel;
class QTableWidget;

/// 自动对点执行对话框
///
/// 选择待测范围/类型，驱动 PointMatchEngine 逐点对点，
/// 实时展示进度、结果表与汇总统计。
class PointMatchDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PointMatchDialog(PointMatchEngine *engine, QWidget *parent = nullptr);

private slots:
    void onStart();
    void onStop();
    void onPointStarted(int index, int total, const QString &name);
    void onPointFinished(const PtmResult &r);
    void onFinished(int total, int pass, int fail);
    void closeEvent(QCloseEvent *event) override;

private:
    void appendRow(const PtmResult &r);

    PointMatchEngine *m_engine = nullptr;
    QComboBox *m_scope = nullptr;     // 全部/AUTO/MANUAL/UNMAPPED
    QComboBox *m_type = nullptr;      // 全部/遥信/遥测
    QPushButton *m_btnStart = nullptr;
    QPushButton *m_btnStop = nullptr;
    QProgressBar *m_progress = nullptr;
    QLabel *m_current = nullptr;
    QLabel *m_summary = nullptr;
    QTableWidget *m_table = nullptr;
    int m_finishedCount = 0;
};
