#ifndef LOGHANDLER_H
#define LOGHANDLER_H
#include "p6datahandler.h"
#include "p6data.h"
#include <QDateTime>
#include <QEventLoop>
#include <QPointer>

class P6DataSet;

struct LOG_VAR_DATA
{
    P6Data* val;
    P6Data* reason;
    LOG_VAR_DATA(){
        val=0;
        reason=0;
    }
};

class LogHandler : public P6DataHandler
{
    Q_OBJECT
public:
    explicit LogHandler(QObject *parent = 0);
    virtual ~LogHandler();
    int WriteValue(P6Data *data, const QVariant &v, void *clientID, bool &update);
    void MarkChange(int index,int reason);
    void Init();

    QVariantMap Query(const QVariantMap& q);
signals:
    void AddLog(const QString& logRef, const QDateTime& dt,const QString &ref, const QByteArray &data, const QByteArray &reason);
    void StartQuery(const QVariantMap& q,void* arg);
public slots:
    void EndQuery(const QVariantMap& result,void* arg);
public:
    P6Data* m_log;
    P6Data* m_LogEna;
    P6Data* m_LogRef;
    P6Data* m_DatSet;

    P6Data* m_OldEntrTm;
    P6Data* m_NewEntrTm;

    P6Data* m_OldEnt;
    P6Data* m_NewEnt;

    P6Data* m_TrgOps;
    P6Data* m_IntgPd;

    P6DataSet* m_ds;

    QList<LOG_VAR_DATA> m_lstVars;
    QVariantMap m_queryResult;
    QPointer<QEventLoop> m_eventLoop;
};

#endif // LOGHANDLER_H
