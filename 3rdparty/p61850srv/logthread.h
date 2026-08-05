#ifndef LOGTHREAD_H
#define LOGTHREAD_H

#include <QThread>
#include "tool/tooldef.h"
#include <QDir>
#include <QDateTime>
#include <QMutex>

struct LOG_INDEX
{
    int tm_sec;
    int tm_ms;
    quint64 entry_id;
    quint64 pos;
};

class LogThread : public QThread
{
    Q_OBJECT
public:
    explicit LogThread(QObject *parent = 0);
    QVariantMap GetOldEntry(const QString& logRef);
    QVariantMap GetNewEntry(const QString& logRef);

protected:
    void run();
public slots:
    void AddLog(const QString& logRef,const QDateTime& dt, const QString& ref, const QByteArray& data,const QByteArray & reason);
    void StartQuery(const QVariantMap& q,void* arg);
signals:
    void EndQuery(const QVariantMap& result,void* arg);
private:
    QString LogRefToFileName(const QString& ref);
    QString LastIndexName(const QString& fn);
    quint64 GetLastEntry(const QString& name);
private:
    QDir m_dir;
    QString m_extIdx;
    QString m_extDat;
    QMutex m_mutex;
private:
    DEF_INSTANCE(LogThread)
};

#endif // LOGTHREAD_H
