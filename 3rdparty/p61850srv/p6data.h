#ifndef P6DATA_H
#define P6DATA_H
#include "../mmssrv/mmsdata.h"
#include "p6model.h"

class P6DataSet;
class P6DataHandler;
class P6LD;
class P6IED;
class P6LN;
class P6FC;

enum DataReason{
    TRIG_RES=0,
    TRIG_DCHG,
    TRIG_QCHG,
    TRIG_DUPD,
    TRIG_INTG,
    TRIG_GI
};

class P6Data : public P6Model,public MMSData
{
    Q_OBJECT
public:
    explicit P6Data(QObject *parent = 0);
    ~P6Data();

    QString GetRefInIed();
    QString GetFullRef();
    virtual QString GetRefName();
    virtual P6Model * CreateChild();
    void SetType(const QString& type);
    void SetEnum(const QString& e);
    QString GetEnum();
    void SetTDL(const QString& type);
    void SetHandler(P6DataHandler* h,bool recursive=false);
    P6DataHandler* GetHandler();
    void AddDataSet(P6DataSet* ds,int index);
    bool IsEqual(const QVariant& v1, const QVariant& v2, int type);
    void SetSAddr(const QString& sAddr);
    P6LD* GetLD();
    P6IED* GetIED();
    P6LN* GetLN();
    P6FC* GetFC();

    bool IsDA();
    void BecomeDa();

    void SetDesc(const QString& desc);
    void SetCDC(const QString& cdc);

    void AddDataToList(QList<MMSData*>& list);
    void SetDefaultValue();
    virtual QVariant GetModel();
    void SetValueIn(const QVariant &v, bool bReport=false);
protected:
    void MarkChange(int reason);
public:
    virtual void UpdateValue();
    virtual QString GetType();
    virtual QString GetDataName();
    virtual QVariant GetValue();
    virtual QString GetIEDName();
    virtual int WriteValue(const QVariant &v, void *clientID=0);
    virtual QString GetSAddr();
    virtual QString GetLDName();
    virtual void SetValue(const QVariant &v, bool bReport=false);
    virtual QString GetDesc();

    virtual void SetName(const QString &name);
    virtual QString GetCDC();

    virtual MMSData* GetTimeData();
    virtual MMSData* GetQData();
private:
    QString GetDescIn();
private:
    QString m_type;
    QVariant m_value;
    P6DataHandler* m_handler;
    QList<QPair<P6DataSet*,int> > m_lstDataSet;
    QString m_sAddr;
    QString m_desc;
    QString m_cdc;
    QString m_enum;
    bool m_isDA;
};

#endif // P6DATA_H
