#ifndef P6DATASET_H
#define P6DATASET_H
#include "p6data.h"
#include <QDomElement>
#include "comm/mmsdataset.h"

class ReportHandler;
class P6LN;
class LogHandler;

class P6DataSet : public MMSDataSet
{
public:
    P6DataSet(P6LN* ln);
    void Load(QDomElement e);
    void MarkChange(int index, int reason);
public:
    virtual QList<MMSData*> GetVars();
public:
    QList<P6Data*> m_lstVars;
    QString m_name;
    QList<ReportHandler*> m_lstReport;
    QList<LogHandler*> m_lstLog;
    P6LN* m_ln;
};

#endif // P6DATASET_H
