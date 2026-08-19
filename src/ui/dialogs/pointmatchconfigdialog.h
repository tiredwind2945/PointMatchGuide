#pragma once

#include <QDialog>

class QDoubleSpinBox;
class QSpinBox;
class QCheckBox;

/// 自动对点参数设置对话框
///
/// 编辑当前工程的自动对点执行参数（误差阈值/时标允差/品质要求/超时/重试），
/// 保存到 point_match_config 表，供对点引擎运行时读取。
class PointMatchConfigDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PointMatchConfigDialog(QWidget *parent = nullptr);

private slots:
    void onSave();

private:
    QDoubleSpinBox *m_ycThreshold = nullptr;   // 遥测误差阈值（%）
    QSpinBox       *m_timeTol = nullptr;       // 时标允差（秒）
    QCheckBox      *m_quality = nullptr;       // 品质必须 GOOD
    QSpinBox       *m_timeout = nullptr;       // 单点超时（毫秒）
    QSpinBox       *m_retry = nullptr;         // 失败重试次数
    QSpinBox       *m_sendInterval = nullptr;  // 相邻点发送间隔（毫秒）
};
