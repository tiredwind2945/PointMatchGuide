#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include "projectdata/validate/validatetypes.h"
#include "integration/powercomm/dataparsers.h"
#include "projectdata/validate/validationsnapshot.h"

struct ValidationDataSnapshot
{
    QString projectDir;
    QString mode;
    QStringList rcdExtraPoints;
    QStringList categories;
    QString scdFile;
    QString rcdFile;
    QString cimeFile;
    QString excelFile;
    QVector<IEDInfo> ieds;
    CoherenceSnapshot coherence;
};

/// 文件校验工作线程（参照 ScdWorker 模式）
///
/// SCD/RCD/CIME/主站点表的解析与校验全部在工作线程执行，主线程事件循环
/// 保持空闲，避免大文件校验期间界面卡顿。IED 列表由主线程预先从数据库
/// 加载后传入（SCD 校验数据源），工作线程不触碰主线程的 DB 连接。
class FileValidationWorker : public QObject
{
    Q_OBJECT
public:
    /// @param categories  待校验的分类（SCD / RCD / CIME / PointTable 子集）
    /// @param scdFile     SCD 文件路径（SCD 校验时使用）
    /// @param rcdFile     RCD 文件路径（RCD 校验时使用）
    /// @param cimeFile    CIME 文件路径（CIME 校验时使用）
    /// @param excelFile   主站点表路径（PointTable 校验时使用）
    /// @param ieds        数据库加载的 IED 列表（SCD 校验与映射校验的数据源）
    explicit FileValidationWorker(const ValidationDataSnapshot &snapshot);

signals:
    /// 阶段文本（用于更新进度框标签）
    void progressText(const QString &text);
    /// 进度（done/total；total<=0 表示不定长阶段）
    void progress(int done, int total);
    /// 校验结束（result 为本次校验的条目集合）
    void finished(const ValidateResult &result);

public slots:
    void process();

private:
    QStringList m_categories;
    QString m_scdFile;
    QString m_rcdFile;
    QString m_cimeFile;
    QString m_excelFile;
    QVector<IEDInfo> m_ieds;
};
