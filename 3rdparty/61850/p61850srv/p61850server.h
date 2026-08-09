#ifndef P61850SERVER_H
#define P61850SERVER_H

#include <QMap>
#include <QList>
#include "../mmssrv/mmsserver.h"
#include "p61850srv_export.h"
#include "../tool/tooldef.h"
class P61850Handler;
class P6LD;
enum AddCause
{
    AddCause_Unknown=0,
    AddCause_Not_supported=1,
    AddCause_Blocked_by_switching_hierarchy=2,
    AddCause_Select_failed=3,
    AddCause_Invalid_position=4,
    AddCause_Position_reached=5,
    AddCause_Parameter_change_in_execution=6,
    AddCause_Step_limit=7,
    AddCause_Blocked_by_Mode=8,
    AddCause_Blocked_by_process=9,
    AddCause_Blocked_by_interlocking=10,
    AddCause_Blocked_by_synchrocheck=11,
    AddCause_Command_already_in_execution=12,
    AddCause_Blocked_by_health=13,
    AddCause_One_of_n_control=14,
    AddCause_Abortion_by_cancel=15,
    AddCause_Time_limit_over=16,
    AddCause_Abortion_by_trip=17,
    AddCause_Object_not_selected=18,
    AddCause_Object_already_selected=19,
    AddCause_No_access_authority=20,
    AddCause_Ended_with_overshoot=21,
    AddCause_Abortion_due_to_deviation=22,
    AddCause_Abortion_by_communication_loss=23,
    AddCause_Blocked_by_command=24,
    AddCause_None=25,
    AddCause_Inconsistent_parameters=26,
    AddCause_Locked_by_other_client=27
};

class P61850SRV_EXPORT P61850Server : public MMSServer
{
    Q_OBJECT
public:
    explicit P61850Server(class MMSHandler* pHandler,QObject *parent = 0);
    bool LoadCID(const QString& file, const QString& name=QString());
    bool LoadSCD(const QString& file,QStringList lstFilter);
    bool LoadDir(const QString& dir);

    void SetValue(const QString& ref, const QVariant& val,bool bReport=true);
    QList<MMSData*> FindDataBySAddr(const QString& ldName, const QString& sAddr);

    void ControlSelectResult(MMSData* data, int result, bool finish, AddCause ac = AddCause_Unknown);
    void ControlOperResult(MMSData* data, int result, bool finish, AddCause ac = AddCause_Unknown);

    QVariantList GetIEDList();
    QStringList  GetIEDNames();
    QList<MMSData*> GetDataForIED(const QString& ied);
	QList<MMSData*> GetCtrlDataForIED(const QString& ied);
    QVariant GetModel(const QString& iedName);
    void ExportPoints(const QString& ied,const QString& file);

	P61850Handler* getP61850Handler() { return m_p61850Handler; }

    int abortIEDConnect(const QString &ied,int timeout);

    int getClientNum(const QString &ied);
private:
	P61850Handler* m_p61850Handler = nullptr;
public:
    virtual QStringList GetLDs();
    virtual QStringList GetNameList(const QString& ldName,
                                    int max,
                                    bool & more,
                                    bool after,
                                    const QString& afterName);
    virtual QStringList GetDSNameList(const QString& ldName,
                                    int max,
                                    bool & more,
                                    bool after,
                                    const QString& afterName);

    virtual MMSData* FindData(const QString& ldName,const QString& refName);
    virtual MMSDataSet* FindDataSet(const QString &ldName, const QString &refName);
    virtual void* BindServer(quint32 remoteip, quint32 localip);
    virtual void SetCurrentServer(void *server);
    virtual bool InCurrentServer(const QString& iedName);
    /// 按当前关联 IED 校验域归属：跨 IED 的域返回空，防止客户端越权枚举/读取
    P6LD *ldForCurrentServer(const QString &ldName);

    QVariantMap QueryLog(const QVariantMap &q);

    QVariantList Dir(const QString dir, const QString& after, bool& more);
    bool MMSDeleteFile(const QString& name);

	virtual int   getDeviceStatus();
public:
    virtual bool UpdateValue(MMSData* data, QVariant& value);
    virtual int WriteValue(MMSData* data,bool& update,const QVariant& value);
    virtual void ControlSelect(MMSData* data,const QVariant& v);
    virtual void ControlOper(MMSData* data,const QVariant& v);
    virtual void ControlCancel(MMSData* data,const QVariant& v);

    virtual void WriteSetting(MMSData* data,const QVariant& v);
    virtual void WriteSettingDone();

signals:
    void Loaded();
    void sigProgress(int type,int current, int max);
	void signalSendLog(const QString & msg, const QString &objName, AddCause type);
};

#endif // P61850SERVER_H
