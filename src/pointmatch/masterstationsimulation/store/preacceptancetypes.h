#pragma once
#include "store/pointdata/pointdatarecords.h"
#include <QDateTime>
#include <QVariantList>
#include <QVector>
struct PreAcceptanceRun
{
    int id = 0, channel = 0;
    QString state, operatorName, endpoint;
    QVariantList channels; // {channel, endpoint}：本批次参与通道，控制仍使用 channel。
    int comparisonWindowMs = 1000;
    double ycTolerancePct = 0.1;
    QDateTime startedAt, finishedAt;
    QVector<MasterPointRecord> points;
    QVariantList files;
    QStringList validationSummary;
};
struct PreAcceptanceEvent
{
    int sequence = 0, type = 0, channel = 0;
    quint32 ioa = 0;
    QString kind = "RECEIVE", value, note;
    quint8 quality = 0;
    bool success = true;
    QDateTime protocolTime, receivedAt;
};
struct PreAcceptanceConfirmation
{
    int type = 0, sampleSequence = 0;
    quint32 ioa = 0;
    QString status, note, operatorName;
    QDateTime acceptedAt;
};
struct PreAcceptanceSnapshot
{
    QString error;
    QVector<MasterPointRecord> points;
    QVariantList files;
    PreAcceptanceRun run;
    QVector<PreAcceptanceRun> resumableRuns;
    QVector<PreAcceptanceRun> soeRuns;
    QVector<PreAcceptanceEvent> events;
    QVector<PreAcceptanceConfirmation> confirmations;
};
