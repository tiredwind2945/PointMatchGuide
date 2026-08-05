#ifndef MMSSERVER_H
#define MMSSERVER_H

#include <QObject>
#include <QMap>
#include "mmssrv_export.h"
#include "mmsdata.h"
#include "mmsdataset.h"
#include <QFileInfo>

class MMSSRV_EXPORT MMSServer : public QObject
{
    Q_OBJECT
public:
    explicit MMSServer(class MMSHandler* pHandler,QObject* parent = 0);

    virtual bool Init();

    static MMSServer* Instance();

    static QString getRootDir();
    static QString getPathByRootDir(const QString& child);

    virtual QString GetIEDName();
    virtual QStringList GetLDs();
    virtual QStringList GetNameList(const QString& ldName,
                                    int max,
                                    bool& more,
                                    bool after,
                                    const QString& afterName);

    virtual QStringList GetDSNameList(const QString& ldName,
                                      int max,
                                      bool& more,
                                      bool after,
                                      const QString& afterName);

    virtual QStringList GetLogNameList(const QString& ldName,
                                       int max,
                                       bool& more,
                                       bool after,
                                       const QString& afterName);


    virtual MMSData* FindData(const QString& ldName, const QString& refName);
    virtual MMSDataSet* FindDataSet(const QString& ldName, const QString& refName);

    QByteArray LocalDataToAsn1(int typeID, const QByteArray& data);
    QByteArray LocalDataFromAns1(int typeID, const QByteArray& data);
    int GetTypeID(const QString& tdl);
    QByteArray SetValueToBuf(int typeID, const QVariant& val);
    QVariant GetValueFromBuf(const QByteArray& buf, int typeID);
    void SendReport(const QList<MMSVarVal>& list, void* client);
    void SendLastAppError(const MMSVarVal& var, void* client);
    void SendOper(const QString& name, const MMSVarVal& var, void* client);

    virtual void* BindServer(quint32 remoteip, quint32 localip);
    virtual void SetCurrentServer(void* server);
    virtual QVariantMap QueryLog(const QVariantMap& q);
    virtual QVariantList Dir(const QString dir, const QString& after, bool& more);
    virtual bool MMSDeleteFile(const QString& name);
    virtual void HandleMMSRead(const QList<MMSData*>& list);
    virtual void PutFileOver(const QString& file);
    quint32 GetIPOfClient(void* client);

    void SetTimeFail(bool v);
    void SetTimeError(bool v);
    bool IsTimeFail();
    bool IsTimeError();
    uint GetMaxPduSize(void* client);
    int AbortConnect(void *server);
    void* getNetInfo(void *server);
signals:
    void DisConnected(void* client);
public:
    static  MMSServer* m_instance;
    class   MMSHandler *m_handler=nullptr;

    int GetClientNum(void *server);
};

#endif // MMSSERVER_H
