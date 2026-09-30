#pragma once
#include "pointmatch/stationremotecheck/store/backendverificationrepository.h"
struct BackendVerificationCompletion {
    BackendVerificationSnapshot snapshot;
    QString error, message;
};
class BackendVerificationTask
{
public:
    static BackendVerificationCompletion importLog(const QString &directory,int runId,const QString &source);
    static BackendVerificationCompletion verify(const QString &directory,int runId,double threshold,int windowSeconds);
    static BackendVerificationCompletion exportResults(const QString &directory,int runId,const QString &destination);
};
