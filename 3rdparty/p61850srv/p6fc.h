#ifndef P6FC_H
#define P6FC_H
#include "p6model.h"
#include "p6data.h"

class P6FC : public P6Data
{
    Q_OBJECT
public:
    explicit P6FC(QObject *parent = 0);
    virtual QString GetRefName();
    virtual P6Model * CreateChild();
    virtual QVariant GetModel();
};

#endif // P6FC_H
