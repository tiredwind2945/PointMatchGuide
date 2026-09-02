#pragma once

#include <QObject>
#include <QString>
#include <QVector>
#include <QMetaType>
#include "projectdata/matching/refmatcher.h"

/// 一致性校验单行输入数据；每一行必须对应一个 RCD 核心点。
struct CoherenceRow
{
    int rowIndex = 0;         // 输入顺序，仅供诊断；UI使用mappingId定位。
    int mappingId = 0;
    bool manualConfirmed = false;  // 人工确认过的映射
    QString rcdPointNo;
    QString rcdName;
    QString type;             // RCD 类型（遥信/遥测/遥控/遥调）
    QString rcdRef;
    QStringList mergedReferences; // 解析器已展开的合成点叶子快照
    QStringList mergedErrors; // 同一导入快照的公式完整性诊断
    QString scdRef;
    QString masterPointNo;
    QString masterName;
    QString ioa;
    int rcdType = 0;
    int scdType = 0;
    int masterType = 0;
};

/// 一致性校验单行结果（工作线程计算，主线程写回表格）
struct CoherenceRowResult
{
    int rowIndex = 0;
    int mappingId = 0;
    QString statusText;       // 状态列显示文本
    QString role;             // manual / synthetic / gateway / pass / diff / suspect
    QString reason;           // 结构化原因（UserRole+1），| 分隔
    bool failBackground = false;  // 失败行整行浅红背景
};

/// 一致性校验范围由已导入的数据源决定，避免把未提供的主站点表判为数据错误。
enum class CoherenceCheckScope
{
    RcdToScd,
    RcdToScdToMaster
};

/// 一致性校验工作线程（参照 ScdWorker 模式）
///
/// 逐行名称匹配（PowerPointEnginePro）是最耗时环节，移入工作线程后
/// 主线程事件循环保持空闲，点表上万行时不再卡界面。
class CoherenceCheckWorker : public QObject
{
    Q_OBJECT
public:
    CoherenceCheckWorker(const QVector<CoherenceRow> &rows, CoherenceCheckScope scope,
                         const QVector<RefMatcher::Entry> &scdPoints,
                         const QSet<QString> &iedNames);

signals:
    /// 阶段文本（用于更新进度框标签）
    void progressText(const QString &text);
    /// 进度反馈（done 为已处理行数）
    void progress(int done, int total);
    /// 校验结束，返回全部行结果
    void finished(const QVector<CoherenceRowResult> &results);

public slots:
    void process();

private:
    QVector<CoherenceRow> m_rows;
    CoherenceCheckScope m_scope = CoherenceCheckScope::RcdToScd;
    QVector<RefMatcher::Entry> m_scdPoints; // 全部SCD快照，不局限于已关联的可见行
    QSet<QString> m_iedNames;
};

Q_DECLARE_METATYPE(CoherenceRow)
Q_DECLARE_METATYPE(CoherenceRowResult)
