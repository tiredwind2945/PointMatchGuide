#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "p6fc.h"
#include "p6data.h"

P6FC::P6FC(QObject *parent) :
    P6Data(parent)
{
}

QString P6FC::GetRefName()
{
    QString n;
    P6Model* pm = qobject_cast<P6Model*>(parent());
    if(pm){
        n+=pm->GetRefName();
    }
    n+="$";
    n+=GetName();
    return n;
}

P6Model * P6FC::CreateChild()
{
    return new P6Data(this);
}

QVariant P6FC::GetModel()
{
    QVariantMap map=P6Model::GetModel().toMap();
    map["type"]="FC";
    return map;
}
