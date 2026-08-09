#ifndef MMSDATASET_H
#define MMSDATASET_H
#include <QList>
#include "comm/mmssrv_export.h"

class MMSData;
class MMSSRV_EXPORT MMSDataSet
{
public:
    MMSDataSet();
    virtual ~MMSDataSet();
    virtual QList<MMSData*> GetVars();
};

#endif // MMSDATASET_H
