#pragma once

#include <QSet>
#include <QStringList>
#include <QVector>

#include "projectdata/matching/refmatcher.h"

struct CoherenceRow
{
    int rowIndex = 0;
    int mappingId = 0;
    bool manualConfirmed = false;
    QString rcdPointNo;
    QString rcdName;
    QString type;
    QString rcdRef;
    QStringList mergedReferences;
    QStringList mergedErrors;
    QString scdRef;
    QString masterPointNo;
    QString masterName;
    QString ioa;
    QString rcdIoa;
    int rcdType = 0;
    int scdType = 0;
    int masterType = 0;
};

enum class CoherenceCheckScope { RcdToScd, RcdToScdToMaster, MasterToRcd };

/// 一次静态校验批次的不可变输入；两个 Worker 只读取各自需要的字段。
struct CoherenceSnapshot
{
    QVector<CoherenceRow> coherenceRows;
    CoherenceCheckScope coherenceScope = CoherenceCheckScope::RcdToScd;
    QVector<RefMatcher::Entry> scdEntries;
    QSet<QString> iedNames;
};

Q_DECLARE_METATYPE(CoherenceRow)
