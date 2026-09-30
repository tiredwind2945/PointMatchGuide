#pragma once

#include <QDateTime>
#include <QString>
#include <QtGlobal>
#include <QVector>
#include "store/pointdata/pointdatarecords.h"

/// 站内后台验证的一条模拟主站实收遥信。
struct MasterStationYxEvent
{
    quint32 ioa = 0;
    bool value = false;
    quint8 quality = 0;
    QDateTime sourceTime;
    QDateTime receivedTime;
};

/// 持久化后的监控后台遥信日志行。
struct BackendHistoryEventRecord
{
    int seq = 0;
    QString level;
    QDateTime time;
    QString station;
    QString bay;
    QString device;
    QString object;
    QString action;
};

/// 模拟主站遥信与后台日志的一对一验证结果。
struct BackendVerifyResult
{
    int mappingId = 0;
    int masterEventIndex = -1;
    int backendEventIndex = -1;
    QString name;
    int ioa = 0;
    QString sent;
    QDateTime sourceTime;
    QDateTime receivedTime;
    QDateTime backendTime;
    QString backendStation;
    QString backendBay;
    QString backendDevice;
    QString backendObject;
    QString backendAction;
    QString status;
    QString note;
};

struct BackendVerificationSnapshot {
    QString directory, sourceFile, state, error;
    int runId = -1;
    QVector<MasterStationYxEvent> master;
    QVector<BackendHistoryEventRecord> history;
    QVector<BackendVerifyResult> results;
    QVector<PointMappingRecord> mappings;
};
