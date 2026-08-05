#ifndef P6IED_H
#define P6IED_H

#include <QObject>
#include <QDomElement>
#include "p6model.h"
#include "p6data.h"
#include "p6dataset.h"
#include <QSet>

class P6IED : public P6Model
{
    Q_OBJECT
public:
    explicit P6IED(QObject *parent = 0);
    void Load(QDomElement eied);
    QString GetDesc();
    QString GetIP();
    virtual QVariant GetModel();
    void SetFileName(const QString& name);
    QString GetFileName();
private:
    QSet<quint32> m_setIP;
    QString m_desc;
    QString m_fileName;

public:
    quint32 m_tm_abort=0;
};

#endif // P6IED_H
