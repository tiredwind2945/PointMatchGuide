#ifndef P6DATAHANDLER_H
#define P6DATAHANDLER_H

#include <QObject>

class P6Data;

class P6DataHandler : public QObject
{
    Q_OBJECT
public:
    explicit P6DataHandler(QObject *parent = 0);

    virtual int WriteValue(P6Data* data,const QVariant& v, void* clientID,bool& update);

    virtual bool SetValue(P6Data *data, const QVariant& v);
};

#endif // P6DATAHANDLER_H
