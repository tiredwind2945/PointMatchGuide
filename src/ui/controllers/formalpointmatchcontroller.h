#pragma once

#include "core/formalpointmatchengine.h"

#include <QHash>
#include <QObject>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow;
class QTimer;

/// 主厂站自动对点页面控制器，只负责编排界面和业务引擎。
class FormalPointMatchController final : public QObject
{
    Q_OBJECT
public:
    FormalPointMatchController(Ui::MainWindow *ui, MainWindow *window,
                               FormalPointMatchEngine *engine);

    void init();
    void reset();
    void reloadMappings();
    void handleAllChannelsDisconnected();

private:
    void onStart();
    void onPause();
    void onStop();
    void onClear();
    /// 工具栏手动总召：对端为被动型远动时拉全量初值（变化上送流程无需总召）
    void onGeneralInterrogation();
    void onPointProcessed(const FormalPointMatchResult &result);
    void refreshStatus();
    void refilterTable();
    void updateSummary();
    void populatePointTable(const QVector<FormalPointRecord> &points);
    void updateResultRow(int row, const FormalPointMatchResult &result);
    bool matchesRowFilter(const QString &typeText, const QString &statusText) const;
    /// 行定位键：(点类型, 归一化 104 IOA)，与引擎 mappingKey 同一套地址约定
    static quint64 rowKey(int pointType, int ioa);
    static QString pointTypeText(int pointType);
    static QString statusText(const QString &status);

    Ui::MainWindow *ui = nullptr;
    MainWindow *m_window = nullptr;
    FormalPointMatchEngine *m_engine = nullptr;
    QTimer *m_statusTimer = nullptr;
    /// 列宽自适应节流定时器：合并突发（总召）期间的逐点 resize，避免冻结 UI
    QTimer *m_resizeTimer = nullptr;
    int m_receivedCount = 0;
    int m_updatedCount = 0;
    int m_failedCount = 0;
    int m_pausedCount = 0; ///< 暂停期间收到的点数，与“异常”分开统计
    int m_pointCount = 0;
    int m_runId = 0; ///< 当前持久化运行标识；每次成功开始创建一条运行记录
    QHash<int, int> m_rowByMappingId;
    /// 预填行按（类型+归一化IOA）的备用索引：映射缺失/歧义/暂停的结果
    /// 没有 mappingId，靠它定位回预填行，避免重复追加新行。
    QHash<quint64, int> m_rowByTypeIoa;
};
