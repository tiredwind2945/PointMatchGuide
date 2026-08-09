#ifndef MMSHANDLER_H
#define MMSHANDLER_H


#include <QObject>
#include <QMap>
#include "mmseventthread.h"
#include "glbtypes.h"
#include "mvl_acse.h"
#include "mvl_defs.h"
#include "lean_a.h"


class MMSHandler : public QObject
{
    Q_OBJECT
public:
    explicit MMSHandler(QObject* parent = 0);
    virtual ~MMSHandler();

    static MMSHandler* GetInstance();

    bool IsDoingEvent();

    bool InitServer();
    bool InitClient();
    /// 停止 MMS 事件线程并等待退出（重启/停止服务用，原实现仅析构时处理）
    void stopThread();
    void SetTimeFail(bool v);
    void SetTimeError(bool v);
    bool IsTimeFail();
    bool IsTimeError();

    QString GetIpOfNetInfo(MVL_NET_INFO* net_info);

    uint GetLocalIpOfNetInfo(MVL_NET_INFO* net_info);
    uint GetRemoteIpOfNetInfo(MVL_NET_INFO* net_info);

    QVariant GetValueFromBuf(const QByteArray& buf, int typeID);
    QByteArray SetValueToBuf(int typeID, const QVariant& val);
    QByteArray LocalDataToAsn1(int typeID, const QByteArray& data);

    void EmitDisConnected(void* client);

    int GetTypeIdFromTdl(const QString& tdl);
    int GetTypeIdFromAsn1(const QByteArray& asn1);
    int GetTypeSize(int typeID);
    QString GetTypeTDL(int id);
signals:
    void DisConnected(void* client);
private:
    bool Init();
    bool InitCfg(int calling, int called, int msgSize);
    void InitLocalDibTable();
private slots:
    void DoEvent();
private:
    int m_pduSize;
    bool m_timeFail;
    bool m_timeError;
    /// ACSE 栈是否已启动（InitServer 成功后置位），stopThread 据此拆除以便重启
    bool m_bStarted;
    MMSEventThread m_thread;
    static MMSHandler* m_instance;
    QMap<QString, int> m_mapType;
    bool m_doingEvent;
};

#endif // MMSHANDLE_H
