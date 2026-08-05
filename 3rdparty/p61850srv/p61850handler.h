#ifndef P61850HANDLER_H
#define P61850HANDLER_H

#include <QObject>
#include "p6ied.h"
#include "p6ld.h"
#include "loghandler.h"

class P61850Handler : public QObject
{
    Q_OBJECT
public:
    explicit P61850Handler(QObject *parent = 0);
    static P61850Handler* GetInstance();

    QString BTypeToTdl(const QString& btype);
    void SetIpForIED(P6IED* ied, quint32 ip);
    void AddLD(P6LD* ld);
    void LoadBasicType();

    bool LoadCID(const QString& file, const QString& name=QString());
    bool LoadSCD(const QString& file,QStringList lstFilter);
    bool LoadDir(const QString& dir);
private:
    static P61850Handler* m_instance;
public:
    P6IED* m_ied;
    QMap<QString,QString> m_mapBasicType;
    QMap<quint32,P6IED*> m_mapIpToIED;
    QMap<QString,P6IED*> m_mapNameToIED;
    QMap<QString,P6LD*> m_mapLD;
    QMap<QString,LogHandler*> m_mapLogHandler;

    QList<P6IED*> m_lstIED;
    bool m_single;
    int m_maxDataPerReport;
    int m_maxBufferCount;
    bool m_ctlOperWriteSuccess;
signals:
    void sigProgress(int type,int current, int max);
};

#endif // P61850HANDLER_H
