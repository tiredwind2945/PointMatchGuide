#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include <QVariant>
#include "mmsdata.h"
#include "toolapi.h"

MMSData::MMSData()
{
}

QVariant MMSData::GetValue()
{
    return QVariant();
}

int MMSData::WriteValue(const QVariant& v, void *clientID)
{
	DEBUG_MARK_POS;
    Q_UNUSED(v);
    Q_UNUSED(clientID);
    return MMS_DA_OK;
}

QString MMSData::GetType()
{
    return QString();
}


QString MMSData::GetDataName()
{
    return QString();
}

void MMSData::UpdateValue()
{

}

QString MMSData::GetSAddr()
{
    return QString();
}

QString MMSData::GetLDName()
{
    return QString();
}

QString MMSData::GetIEDName()
{
    return QString();
}

QString MMSData::GetCDC()
{
    return QString();
}

QString MMSData::GetDesc()
{
    return QString();
}

void MMSData::SetValue(const QVariant &v, bool bReport)
{
    Q_UNUSED(v);
    Q_UNUSED(bReport);
}

MMSData* MMSData::GetTimeData()
{
    return 0;
}

QString MMSData::GetFunctionalConstraint()
{
    return QString();
}

bool MMSData::IsDataArribute()
{
    return false;
}

MMSData* MMSData::GetQData()
{
    return 0;
}

MMSVarVal MMSData::GetVarValue()
{
    MMSVarVal vv;
    vv.m_type = GetType();
    vv.m_value = GetValue();
    return vv;
}
