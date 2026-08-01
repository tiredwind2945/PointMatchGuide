#pragma once

#include <QObject>
#include <QMap>
#include <QSet>
#include <QString>
#include <QVector>
#include "validate/validate_types.h"
#include "parser/scdparser.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow;
struct MasterPointRecord;
struct RcdPointRecord;
struct ScdPointRecord;

/// 静态校验控制器（页面2）
///
/// 职责：文件校验（SCD/RCD/主站点表）、SCD↔RCD 一致性校核、校验总览展示。
///       校验结果缓存与统计保存在本类内部，页面与数据导入页互不感知。
class ValidationController : public QObject
{
public:
    explicit ValidationController(Ui::MainWindow *ui, MainWindow *window);

    /// 绑定页面2 的按钮、表格与筛选信号（initPage2 调用）
    void init();

    /// 更新文件路径/勾选状态（切换到校验页时调用）
    void onFileTypeChanged();

    /// 从数据库刷新一致性校验表格
    void refreshDataVerifyTable();

    /// 使用预加载数据刷新一致性校验表格（避免重复查询）
    void refreshDataVerifyTable(const QVector<MasterPointRecord> &masterPts,
                                const QVector<RcdPointRecord> &rcdPts,
                                const QVector<ScdPointRecord> &scdPts);

    /// 刷新一致性校验统计（总数/遥信/遥测/通过/失败/通过率）
    void updateCoherenceStats();

    /// 刷新校验总览上半部分（工程信息 + 文件状态）
    void updateOverviewTop();

    /// 刷新校验总览（文件校验 + 一致性校验结果）
    void updateOverviewUI();

    /// 重置文件校验/一致性校验的缓存状态
    void resetValidationState();

private:
    /// 一键校验（原 slot_dataverify）：文件校验 + 一致性校验 + 统计弹窗
    void runAllChecks();

    /// 文件校验（原 slot_vertifyfile）
    void runFileValidation();

    /// 一致性校验（原 slot_verifyCoherence）
    void runCoherenceCheck();

    /// 按类型/关键字筛选校验结果表格
    void applyFilter();

    /// 从数据库组装 IED 列表（含 AccessPoint 与点位）
    QVector<IEDInfo> loadIedList();

    Ui::MainWindow *ui;
    MainWindow *m_window;

    // ---- 校验缓存 ----
    ValidateResult m_lastValidateResult;
    QMap<QString, QVector<ValidateItem>> m_categorizedResults;
    QSet<QString> m_validatedCategories;
    int m_coherencePassCount = 0;
    int m_coherenceFailCount = 0;
    int m_coherenceSuspectCount = 0;
    int m_coherenceDiffCount = 0;
};
