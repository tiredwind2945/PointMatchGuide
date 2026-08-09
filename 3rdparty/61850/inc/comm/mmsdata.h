#ifndef MMSDATA_H
#define MMSDATA_H
#include <QVariant>
#include "mmssrv_export.h"

#define	MMS_DA_OK       		0
#define	MMS_HW_FAULT			1
#define	MMS_TEMP_UNAVAIL		2
#define	MMS_OBJ_ACCESS_DENIED	3
#define	MMS_OBJ_UNDEFINED		4
#define	MMS_INVAL_ADDR			5
#define	MMS_TYPE_UNSUPPORTED	6
#define	MMS_TYPE_INCONSISTENT	7
#define MMS_OBJ_ATTR_INCONSISTENT	8
#define MMS_OBJ_ACC_UNSUPPORTED		9
#define MMS_OBJ_NONEXISTENT		10

#define MMS_OBJECT_VALUE_INVALID   11


class MMSSRV_EXPORT MMSVarVal
{
public:
    QString m_type;
    QVariant m_value;
    QVariant m_gspValue;
};

class MMSSRV_EXPORT MMSData
{
public:
    explicit MMSData();
    virtual MMSVarVal GetVarValue();
    virtual QVariant GetValue();
    virtual int WriteValue(const QVariant &v,void* clientID);
    virtual QString GetType();
    virtual QString GetDataName();
    virtual void UpdateValue();
    virtual QString GetSAddr();
    virtual QString GetLDName();
    virtual QString GetIEDName();
    virtual void SetValue(const QVariant &v, bool bReport=false);
    virtual QString GetDesc();
    virtual QString GetCDC();
    virtual MMSData* GetTimeData();
    virtual MMSData* GetQData();
    virtual QString GetFunctionalConstraint();
    virtual bool IsDataArribute();
};

Q_DECLARE_METATYPE( MMSData* )

#endif // MMSDATA_H
