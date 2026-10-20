#pragma once

#include <QDateTime>
#include <QString>
#include <QtGlobal>
#include <QVector>
#include <QJsonObject>
#include "store/pointdata/pointdatarecords.h"

/// 站内后台验证的一条模拟主站实收遥信。
struct MasterStationYxEvent
{
    quint32 ioa = 0;
    bool value = false;
    quint8 quality = 0;
    QDateTime sourceTime;
    QDateTime receivedTime;
    int channel = 0;
    int typeId = 0;
    int cause = 0;
    bool hasFullTimestamp = false;
    QString stage;
    QDateTime captureStartedAt;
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
    int sourceLine = 0;
    QJsonObject evidence;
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
    int channel = 0;
    qint64 deltaMs = 0; // 后台时标减源端时标。
    bool hasDelta = false;
    QString timeQuality;
    QString stage;
};

struct BackendVerificationContext
{
    QString sourceKind, sourceRunId, operatorName;
    QJsonObject basis;
    QVector<PointMappingRecord> mappings;
    QVector<int> channels;
    QVector<quint32> expectedIoas;
};

struct BackendHistoryRevision
{
    int id=0, runId=0, revision=0;
    QDateTime createdAt;
    QString operatorName, sourceFile, sha256;
    QVector<BackendHistoryEventRecord> events;
};
struct BackendCheckRevision
{
    int id=0, runId=0, revision=0, historyRevisionId=0, sourceEventCount=0;
    QDateTime createdAt;
    QString operatorName, checkKind;
    double nameThreshold=0.5;
    int windowSeconds=60, toleranceMs=0;
    QVector<BackendVerifyResult> results;
};
struct BackendLifecycleEvent
{
    int id=0, runId=0, sourceEventCount=0;
    QString action, state, operatorName, reason;
    QDateTime timestamp;
};

struct BackendVerificationSnapshot {
    QString directory, sourceFile, state, error;
    int runId = -1;
    QVector<MasterStationYxEvent> master;
    QVector<MasterStationYxEvent> allMaster;
    QVector<BackendHistoryEventRecord> history;
    QVector<BackendVerifyResult> results;
    QVector<PointMappingRecord> mappings;
    BackendVerificationContext context;
    QString checkKind = QStringLiteral("LOG");
    int toleranceMs = 0;
    double nameThreshold = 0.5;
    int windowSeconds = 60;
    QString finishReason;
    QDateTime startedAt, finishedAt;
    int historyRevisionId=0, checkRevisionId=0;
    QString sourceSha256;
    QVector<BackendHistoryRevision> historyRevisions;
    QVector<BackendCheckRevision> checkRevisions;
    QVector<BackendLifecycleEvent> lifecycle;
};
