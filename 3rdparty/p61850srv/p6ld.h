#ifndef P6LD_H
#define P6LD_H

#include <QObject>
#include <QDomElement>
#include "p6model.h"
#include "p6dataset.h"
#include <QMap>
#include <QSet>

class P6IED;
class P6LD : public P6Model
{
    Q_OBJECT
public:
    explicit P6LD(P6IED *parent = 0);
    void Load(QDomElement e);
    void LoadDS(QDomElement e);
    QString GetRefName();
    QStringList GetDSNameList(bool & more,bool after, int max=100,const QString& afterName=QString());
    virtual QVariant GetModel();


    P6DataSet* FindDataSet(const QString& ref);
    void AddDataToMap(MMSData* data);
public:
    QMap<QString,QSet<MMSData*> > m_mapSAddrToDatas;

};

#endif // P6LD_H
