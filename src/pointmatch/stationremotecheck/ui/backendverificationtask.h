#pragma once
#include "pointmatch/stationremotecheck/store/backendverificationrepository.h"
struct BackendVerificationCompletion {
    BackendVerificationSnapshot snapshot;
    QString error, message, importNotice;
    bool committed = false;
};
class BackendVerificationTask
{
public:
    static BackendVerificationCompletion importLog(const QString &directory,int runId,const QString &source,const QString &operatorName = {});
    static BackendVerificationCompletion importAndVerifyLog(const QString &directory,int runId,const QString &source,double threshold,int windowSeconds,const QString &operatorName = {});
    static BackendVerificationCompletion verify(const QString &directory,int runId,double threshold,int windowSeconds,const QString &operatorName = {});
    static BackendVerificationCompletion verifySoe(const QString &directory,int runId,double threshold,int windowSeconds,int toleranceMs,const QString &operatorName = {});
    static BackendVerificationCompletion exportRevision(const QString &directory,int runId,int checkRevisionId,const QString &destination);
    static BackendVerificationCompletion exportResults(const QString &directory,int runId,const QString &destination);
private:
    static BackendVerificationCompletion importLogLocked(const QString &,int,const QString &,const QString &);
    static BackendVerificationCompletion verifyLocked(const QString &,int,double,int,const QString &);
};
