#ifndef SUBSCRIBEHANDLER_H
#define SUBSCRIBEHANDLER_H

#include <QObject>
#include "p6datahandler.h"
#include <QBitArray>
#include <QVariant>

class SubscribeHandler : public P6DataHandler
{
    Q_OBJECT
public:
    explicit SubscribeHandler(P6Data* data,QObject *parent = 0);
    virtual int WriteValue(P6Data* data,const QVariant& v, void* clientID,bool& update);
    bool SetValue(P6Data *data, const QVariant &v);
    QVariant UpdatedValue(const QVariant& from, const QStringList& names, const QVariant& v);
public:
    P6Data* m_value;
    P6Data* m_q;
    P6Data* m_t;

    P6Data* m_subEna;
    P6Data* m_subQ;
    P6Data* m_subVal;
    P6Data* m_subID;

    QVariant m_bakValue;
    QBitArray m_bakQ;
    QVariant m_backT;
};

#endif // SUBSCRIBEHANDLER_H
