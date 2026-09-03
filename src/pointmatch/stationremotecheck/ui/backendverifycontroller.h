#pragma once

#include <QObject>
#include <QVector>
#include "pointmatch/stationremotecheck/core/backendverifier.h"
#include "integration/powercomm/dataparsers.h"

class StationRemoteCheckEngine;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QWidget;

/// 后台验证控制器所需的最小页面控件集合。
struct BackendVerifyView
{
    QPushButton *btn_bv_export = nullptr;
    QPushButton *btn_bv_import = nullptr;
    QPushButton *btn_bv_verify = nullptr;
    QLabel *lbl_bv_filestatus = nullptr;
    QLabel *lbl_bv_summary = nullptr;
    QDoubleSpinBox *spb_bv_threshold = nullptr;
    QSpinBox *spb_bv_window = nullptr;
    QTableWidget *tbw_bv_events = nullptr;
    QTableWidget *tbw_bv_master_events = nullptr;
    QTableWidget *tbw_bv_results = nullptr;
};

/// 后台验证控制器（站内远动校核模式下的 "后台验证" tab）
///
/// 控件全部声明在 mainwindow.ui，本类只做告警导入、比对与展示接线。
class BackendVerifyController : public QObject
{
    Q_OBJECT
public:
    explicit BackendVerifyController(const BackendVerifyView &view, QWidget *window,
                                     StationRemoteCheckEngine *engine);

    /// 初始化表格列并绑定信号（initPointCheckPage 调用）
    void init();

    /// 复位（切换/关闭工程时清空）
    void reset();
    /// 工程打开后恢复最近一轮已持久化的两侧事件和比对结果。
    void reloadPersisted();

    /// 当前导入的告警记录（供报告页后台验证统计使用）
    QVector<HistoryEvent> events() const { return m_events; }
    /// 最近一次后台比对结果，供验收报告复用，避免报告绕过页面重新解释规则。
    QVector<BackendVerifyResult> results() const { return m_results; }

private slots:
    void onImport();
    void onVerify();
    void onExport();
    void onMasterYxReceived(quint32 ioa, bool value, quint8 quality,
                            const QDateTime &sourceTime,
                            const QDateTime &receivedTime);

private:
    void refreshEventTable();
    void refreshMasterEventTable();
    void refreshResultTable(const QVector<BackendVerifyResult> &results);

    BackendVerifyView m_view;
    QWidget *m_window;
    StationRemoteCheckEngine *m_engine = nullptr;
    QVector<HistoryEvent> m_events;
    QVector<MasterStationYxEvent> m_masterEvents;
    QVector<BackendVerifyResult> m_results;
    QString m_filePath;
    bool m_captureRun = false;
    int m_runId = -1;
};
