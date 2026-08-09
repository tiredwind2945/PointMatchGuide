#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "logthread.h"
#include <QCoreApplication>
#include <QFile>
#include <QDataStream>
#include <QVariant>
#include <QtDebug>
#include <QMutexLocker>
#include "tool/toolapi.h"
#include "p61850server.h"



IMP_INSTANCE(LogThread,0)

LogThread::LogThread(QObject *parent) : QThread(parent)
{
    QString strLog = MMSServer::getPathByRootDir("log");
   // QString("%1/log").arg(QString::fromLocal8Bit(qgetenv(PLATFORM_ROOT)));
    m_dir.setPath(strLog);
    m_extDat="dat";
    m_extIdx="idx";
    moveToThread(this);
}

void LogThread::StartQuery(const QVariantMap &q, void *arg)
{
    QMutexLocker locker(&m_mutex);
    QVariantMap map;
    QVariantList list;
    bool more=false;
    bool finish=false;
    bool begin=false;
    int max=100;
    QVariant start = q.value("start");
    bool isStartTime=false;
    bool isStartEntry=false;
    QDateTime startTime;
    quint64 startEntry=0;
    if(!start.isNull()){
        if(start.type()==QVariant::DateTime){
            startTime=start.toDateTime();
            isStartTime=true;
        }
        else{
            startEntry=start.toULongLong();
            isStartEntry=true;
        }
    }
    bool isEndTime=false;
    bool isNum=false;
    QDateTime endTime;
    QVariant end=q.value("end");
    int numEntry=0;
    if(!end.isNull()){
        if(end.type()==QVariant::DateTime){
            isEndTime=true;
            endTime=end.toDateTime();
        }
    }
    QVariant num=q.value("num");
    if(!num.isNull()){
        isNum=true;
        numEntry=num.toInt();
    }
    bool after=q.value("after").toBool();
    quint64 entry = q.value("entry").toULongLong();

    QString fn=LogRefToFileName(q.value("name").toString());
    QStringList filter;
    filter.append(fn+"*."+m_extIdx);
    QStringList sl = m_dir.entryList(filter,QDir::Files,QDir::Name);
    //qDebug()<<sl;
    foreach (QString s, sl) {
        QString name=s.section(".",0,-2);
        QString sdate=name.section("-",-1);
        //qDebug()<<sdate;
        QDate dd = QDate::fromString(sdate,"yyyyMMdd");
        if(!begin){
            if(isStartTime){
                if(dd<startTime.date()){
                    //qDebug()<<dd<<startTime;
                    continue;
                }
            }
            if(isStartEntry || after ){
                quint64 le = GetLastEntry(s);
                if(isStartEntry){
                    if(le<=startEntry){
                        //qDebug()<<le<<startEntry;
                        continue;
                    }
                }
                if(after){
                    if(le<=entry){
                        //qDebug()<<le<<entry;
                        continue;
                    }
                }
            }
        }

        QString idxName=name+"."+m_extIdx;
        QString datName=name+"."+m_extDat;
        QFile fIdx(m_dir.absoluteFilePath(idxName));
        if(!fIdx.open(QIODevice::ReadOnly)){
            continue;
        }
        QFile fDat(m_dir.absoluteFilePath(datName));
        if(!fDat.open(QIODevice::ReadOnly)){
            continue;
        }
        QDataStream ds(&fDat);
        while(!fIdx.atEnd()){
            LOG_INDEX l;
            fIdx.read((char*)&l,sizeof(l));
            QDateTime dt;
            dt.setTime_t(l.tm_sec);
            dt=dt.addMSecs(l.tm_ms);
            //qDebug()<<dt<<l.entry_id<<startTime;

            if(!begin){       
                if(isStartEntry){
                    if(l.entry_id<=startEntry){
                        fIdx.seek(fIdx.pos()+(startEntry-l.entry_id)*sizeof(l));
                        continue;
                    }
                }
                if(after){
                    if(l.entry_id<=entry){
                        fIdx.seek(fIdx.pos()+(entry-l.entry_id)*sizeof(l));
                        continue;
                    }
                }
                if(isStartTime){
                    if(dt<=startTime){
                        continue;
                    }
                }
                begin=true;
            }
            if(isEndTime){
                if(dt>endTime){
                    finish=true;
                    break;
                }
            }
            if(isNum){
                if(list.count()>numEntry){
                    finish=true;
                    break;
                }
            }
            if(list.count()>=max){
                finish=true;
                more=true;
                break;
            }
            QVariantMap e;
            QString ref;
            QByteArray data;
            QByteArray reason;
            fDat.seek(l.pos);
            ds>>ref>>data>>reason;
            e["ref"]=ref;
            e["data"]=data;
            e["reason"]=reason;
            e["entry"]=l.entry_id;
            e["time"]=dt;
            list.append(e);
        }
        if(finish){
            break;
        }
    }

    map["more"]=more;
    map["list"]=list;
    //qDebug()<<list.count();
    emit EndQuery(map,arg);
}

QVariantMap LogThread::GetOldEntry(const QString &logRef)
{
    QVariantMap map;
    QMutexLocker locker(&m_mutex);
    QString fn = LogRefToFileName(logRef);
    QStringList filter;
    filter.append(fn+"*."+m_extIdx);
    QStringList sl = m_dir.entryList(filter,QDir::Files,QDir::Name);
    if(sl.isEmpty()){
        return map;
    }
    fn = sl.at(0);
    QFile f(m_dir.absoluteFilePath(fn));
    if(!f.open(QIODevice::ReadOnly)){
        return map;
    }
    if(f.size()==0){
        f.close();
        return map;
    }
    LOG_INDEX l;
    f.read((char*)&l,sizeof(l));
    f.close();
    map["id"]=l.entry_id;
    QDateTime dt;
    dt.setTime_t(l.tm_sec);
    dt=dt.addMSecs(l.tm_ms);
    map["time"]=dt;
    return map;
}

QVariantMap LogThread::GetNewEntry(const QString &logRef)
{
    QVariantMap map;
    QMutexLocker locker(&m_mutex);
    QString fn = LogRefToFileName(logRef);
    QStringList filter;
    filter.append(fn+"*."+m_extIdx);
    QStringList sl = m_dir.entryList(filter,QDir::Files,QDir::Name);
    if(sl.isEmpty()){
        return map;
    }
    fn = sl.last();
    QFile f(m_dir.absoluteFilePath(fn));
    if(!f.open(QIODevice::ReadOnly)){
        return map;
    }
    if(f.size()==0){
        f.close();
        return map;
    }
    LOG_INDEX l;
    f.seek(f.size()-sizeof(l));
    f.read((char*)&l,sizeof(l));
    f.close();
    map["id"]=l.entry_id;
    QDateTime dt;
    dt.setTime_t(l.tm_sec);
    dt=dt.addMSecs(l.tm_ms);
    map["time"]=dt;
    return map;
}

void LogThread::AddLog(const QString &logRef, const QDateTime &dt, const QString &ref, const QByteArray &data, const QByteArray &reason)
{
    QMutexLocker locker(&m_mutex);
    QString fn = LogRefToFileName(logRef);
    QString lastIndex = LastIndexName(fn);
    quint64 entryID=1;
    if(!lastIndex.isEmpty()){
        entryID=GetLastEntry(lastIndex)+1;
    }
    LOG_INDEX l;
    l.entry_id=entryID;
    l.tm_sec=dt.toTime_t();
    l.tm_ms=dt.time().msec();

    QString name = QString("%1-%2")
            .arg(fn)
            .arg(dt.toString("yyyyMMdd"));
    QString idxName=name+"."+m_extIdx;
    QString datName=name+"."+m_extDat;
    QFile fIdx(m_dir.absoluteFilePath(idxName));
    if(!fIdx.open(QIODevice::WriteOnly|QIODevice::Append)){
        return;
    }
    QFile fDat(m_dir.absoluteFilePath(datName));
    if(!fDat.open(QIODevice::WriteOnly|QIODevice::Append)){
        return;
    }
    l.pos=fDat.size();
    fIdx.write((char*)&l,sizeof(l));
    QDataStream ds(&fDat);
    ds<<ref<<data<<reason;
}


void LogThread::run()
{
    exec();
}

QString LogThread::LogRefToFileName(const QString &ref)
{
    QString s=ref;
    return s.replace("/","_");
}

QString LogThread::LastIndexName(const QString &fn)
{
    QStringList filter;
    filter.append(fn+"*."+m_extIdx);
    QStringList sl = m_dir.entryList(filter,QDir::Files,QDir::Name|QDir::Reversed);
    if(sl.isEmpty()){
        return QString();
    }
    return sl.at(0);
}


quint64 LogThread::GetLastEntry(const QString &name)
{
    QFile f(m_dir.absoluteFilePath(name));
    if(!f.open(QIODevice::ReadOnly)){
        return 0;
    }
    if(f.size()==0){
        f.close();
        return 0;
    }
    f.seek(f.size()-sizeof(LOG_INDEX));
    LOG_INDEX l;
    f.read((char*)&l,sizeof(l));
    f.close();
    return l.entry_id;
}
