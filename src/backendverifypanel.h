#pragma once

#include <QWidget>
#include <QVector>
#include "backendverifier.h"
#include "parser/historyeventparser.h"

class QPushButton;
class QLabel;
class QDoubleSpinBox;
class QSpinBox;
class QTableWidget;

/// 后台验证面板（页面4 "后台验证" tab）
///
/// 导入监控后台导出的告警记录文件 → 与自动对点结果按 名称+时间窗 比对，
/// 展示"装置发送 vs 后台显示"，支持导出比对结果。
class BackendVerifyPanel : public QWidget
{
    Q_OBJECT
public:
    explicit BackendVerifyPanel(QWidget *parent = nullptr);

    /// 复位（切换/关闭工程时清空）
    void reset();

private slots:
    void onImport();
    void onVerify();
    void onExport();

private:
    void refreshEventTable();
    void refreshResultTable(const QVector<BackendVerifyResult> &results);

    QPushButton *m_btnImport = nullptr;
    QPushButton *m_btnVerify = nullptr;
    QPushButton *m_btnExport = nullptr;
    QDoubleSpinBox *m_nameThreshold = nullptr;
    QSpinBox *m_timeWindow = nullptr;
    QLabel *m_fileStatus = nullptr;
    QLabel *m_summary = nullptr;
    QTableWidget *m_eventTable = nullptr;
    QTableWidget *m_resultTable = nullptr;

    QVector<HistoryEvent> m_events;
    QString m_filePath;
};
