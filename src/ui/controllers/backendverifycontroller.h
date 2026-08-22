#pragma once

#include <QObject>
#include <QVector>
#include "backendverifier.h"
#include "parser/historyeventparser.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow;

/// 后台验证控制器（对点工作页 "后台验证" tab）
///
/// 控件全部声明在 mainwindow.ui，本类只做告警导入、比对与展示接线。
class BackendVerifyController : public QObject
{
    Q_OBJECT
public:
    explicit BackendVerifyController(Ui::MainWindow *ui, MainWindow *window);

    /// 初始化表格列并绑定信号（initPointCheckPage 调用）
    void init();

    /// 复位（切换/关闭工程时清空）
    void reset();

    /// 当前导入的告警记录（供报告页后台验证统计使用）
    QVector<HistoryEvent> events() const { return m_events; }

private slots:
    void onImport();
    void onVerify();
    void onExport();

private:
    void refreshEventTable();
    void refreshResultTable(const QVector<BackendVerifyResult> &results);

    Ui::MainWindow *ui;
    MainWindow *m_window;
    QVector<HistoryEvent> m_events;
    QString m_filePath;
};
