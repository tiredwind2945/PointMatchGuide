#pragma once

#include <QString>
#include <QStringList>

/// SCD 点表记录。
struct ScdPointRecord
{
    int id = 0;
    int projectId = 0;
    int iedId = 0;
    QString name;
    QString description;
    int pointType = 0;
    QString fc;
    QString ldInst;
    QString lnClass;
    QString lnInst;
    QString doName;
    QString daName;
    QString reference;
    QString iedName;
    QString remark;
};

/// RCD 点表记录。
struct RcdPointRecord
{
    int id = 0;
    int projectId = 0;
    int orderIndex = 0;
    int pointNo = 0;
    int pointType = 0;
    QString name;
    QString description;
    QString alias;
    QString reference;
    int negative = 0;
    bool timeTag = false;
    QString privateInfo;
    QString remark;
    QStringList mergedReferences;
    QStringList mergedErrors;
    QString selectedMergedReference;
    int bayId = 0;
    QString bayName;
};

/// 合成 RCD 信号的一个可选叶子子信号。
struct RcdMergedMemberRecord
{
    int id = 0;
    int projectId = 0;
    int rcdPointId = 0;
    int sequenceNo = 0;
    QString reference;
    bool selected = false;
    QString description;
    QString alias;
};

/// 主站点表记录。
struct MasterPointRecord
{
    int id = 0;
    int projectId = 0;
    int masterPointNo = 0;
    QString name;
    QString description;
    int pointType = 0;
    int ioa = 0;
    int asdu = 0;
    double ratio = 1.0;
    QString remark;
    int bayId = 0;
    QString bayName;
};

/// CIME 数据记录。
struct CimeRecord
{
    int id = 0;
    QString cimeType;
    QString mrid;
    QString name;
    QString pathName;
    QString substationId;
    QString voltageLevelId;
    QString bayId;
    double pMeasure = 0.0;
    double qMeasure = 0.0;
    double iMeasure = 0.0;
    QString fileMd5;
    QString updatedAt;
};

/// 跨点表的映射记录以及查询时填充的展示字段。
struct PointMappingRecord
{
    int id = 0;
    int projectId = 0;
    int scdPointId = 0;
    int rcdPointId = 0;
    int masterPointId = 0;
    int cimeRecordId = 0;
    double similarity = 0.0;
    QString mappingStatus;
    bool manualConfirmed = false;
    QString operatorName;
    QString updatedAt;
    QString checkStatus;
    QString lastTestTime;
    QString testValueSent;
    QString testValueRecv;
    double testError = 0.0;
    QString testReason;
    QString actionTime;
    QString resetTime;
    QString acceptanceTime;
    QString acceptorName;
    QString channelResults;
    QString notes;
    QString scdReference;
    QString scdPointName;
    int scdPointType = 0;
    QString rcdPointName;
    int rcdPointNo = 0;
    int rcdPointType = 0;
    int rcdNegative = 0;
    QString masterPointName;
    int masterPointNo = 0;
    int masterPointType = 0;
    int masterIoa = 0;
    int masterAsdu = 0;
    double masterRatio = 1.0;
    QString rcdReference;
    bool rcdComposite = false; // Point definition, independent of acceptance execution.
    QString iedName;
    int bayId = 0;
    QString bayName;
    QString baySource;
    int masterBayId = 0;
    QString masterBayName;
};

/// 最近一次逐点验收的签署与时序元数据。
struct PointAcceptanceMetadata
{
    QString actionTime;
    QString resetTime;
    QString acceptanceTime;
    QString acceptorName;
    QString channelResults;
};

/// 主厂站自动对点页面使用的主站基准查询记录。
struct MasterStationPointRecord
{
    int masterPointId = 0;
    int masterPointNo = 0;
    QString masterPointName;
    int masterPointType = 0;
    int masterIoa = 0;
    int masterAsdu = 0;
    double masterRatio = 1.0;
    int mappingId = 0;
    int mappingCount = 0;
    QString mappingStatus;
    int rcdPointId = 0;
    QString rcdPointName;
    QString rcdReference;
    int rcdPointType = 0;
    int scdPointId = 0;
    QString scdPointName;
    int scdPointType = 0;
    QString scdReference;
    QString iedName;
    int bayId = 0;
    QString bayName;
};
