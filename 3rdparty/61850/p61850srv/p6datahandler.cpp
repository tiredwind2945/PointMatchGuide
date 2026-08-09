#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "p6datahandler.h"
#include "comm/mmsdata.h"
#include "toolapi.h"

P6DataHandler::P6DataHandler(QObject *parent) :
    QObject(parent)
{
}

int P6DataHandler::WriteValue(P6Data *data, const QVariant &v, void *clientID, bool &update)
{
	DEBUG_MARK_POS;
    Q_UNUSED(update);
    Q_UNUSED(data);
    Q_UNUSED(v);
    Q_UNUSED(clientID);
    return MMS_DA_OK;
}

bool P6DataHandler::SetValue(P6Data* data,const QVariant& v)
{
    Q_UNUSED(data)
    Q_UNUSED(v)
    return true;
}
