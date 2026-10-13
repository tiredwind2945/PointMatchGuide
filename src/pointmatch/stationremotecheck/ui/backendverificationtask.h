#pragma once
#include "pointmatch/stationremotecheck/store/backendverificationrepository.h"
struct BackendVerificationCompletion {
    BackendVerificationSnapshot snapshot;
    QString error, message;
};
class BackendVerificationTask
{
public:
    static BackendVerificationCompletion importLog(const QString &directory,int runId,const QString &source,const QString &operatorName = {});
    static BackendVerificationCompletion verify(const QString &directory,int runId,double threshold,int windowSeconds,const QString &operatorName = {});
    static BackendVerificationCompletion verifySoe(const QString &directory,int runId,double threshold,int windowSeconds,int toleranceMs,const QString &operatorName = {});
    static BackendVerificationCompletion exportRevision(const QString &directory,int runId,int checkRevisionId,const QString &destination);
    static BackendVerificationCompletion exportResults(const QString &directory,int runId,const QString &destination);
};
