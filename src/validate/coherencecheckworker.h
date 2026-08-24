#pragma once

#include <QObject>
#include <QString>
#include <QVector>
#include <QMetaType>

/// 一致性校验单行输入数据（由主线程从 tbw_dataverify 表格提取）
struct CoherenceRow
{
    int rowIndex = 0;         // 表格行号，结果写回定位
    bool manualConfirmed = false;  // 人工确认过的映射
    QString masterName;       // 列1 主站点名称
    QString type;             // 列2 类型（遥信/遥测/遥控/遥调）
    QString ioa;              // 列3 IOA
    QString rcdName;          // 列4 RCD点名
    QString rcdRef;           // 列5 RCD Reference
    QString scdRef;           // 列6 SCD Reference
    int masterType = 0;       // 列2 UserRole 主站类型
    int scdType = 0;          // 列2 UserRole+1 SCD 类型
};

/// 一致性校验单行结果（工作线程计算，主线程写回表格）
struct CoherenceRowResult
{
    int rowIndex = 0;
    QString statusText;       // 状态列显示文本
    QString role;             // manual / synthetic / pass / diff / suspect
    QString reason;           // 结构化原因（UserRole+1），| 分隔
    bool failBackground = false;  // 失败行整行浅红背景
};

/// 一致性校验工作线程（参照 ScdWorker 模式）
///
/// 逐行名称匹配（PowerPointEnginePro）是最耗时环节，移入工作线程后
/// 主线程事件循环保持空闲，点表上万行时不再卡界面。
class CoherenceCheckWorker : public QObject
{
    Q_OBJECT
public:
    explicit CoherenceCheckWorker(const QVector<CoherenceRow> &rows);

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
};

Q_DECLARE_METATYPE(CoherenceRow)
Q_DECLARE_METATYPE(CoherenceRowResult)

