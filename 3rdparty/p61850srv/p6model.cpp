#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "p6model.h"
#include <QStringList>
#include "p6ld.h"
#include <QtDebug>

P6Model::P6Model(QObject *parent) :
    QObject(parent)
{
}

QString P6Model::GetDataName()
{
    return GetRefName();
}

QString P6Model::GetRefName()
{
    return m_name;
}

P6Model * P6Model::CreateChild()
{
    return 0;
}

P6Model* P6Model::GetParent(const QString &clName)
{
    if(this->inherits(clName.toUtf8())){
        return this;
    }
    P6Model* pm =   qobject_cast<P6Model*>(parent());
    if(pm){
        return pm->GetParent(clName);
    }
    return 0;
}

P6Model* P6Model::FindChild(const QString& name)
{
    int n=name.indexOf("$");
    QString name_d = (n>=0)?name.left(n):name;
    QString name_left = (n>=0)?name.mid(n+1):QString();
    P6Model* m=0;
    foreach (QObject* ch, children()) {
        P6Model* cm = qobject_cast<P6Model*>(ch);
        if(!cm){
            continue;
        }
        //qDebug()<< cm->m_name<<":"<<cm->m_name.length();
        //qDebug()<< name_d<<":"<<cm->GetName();
        if(cm->GetName() == name_d){
            m=cm;
            break;
        }
    }
    if(!m){
        //qDebug()<< m_name<<"没有子对象"<<name_d;
        return 0;
    }
    if(name_left.isEmpty()){
        return m;
    }
    return m->FindChild(name_left);
}
/*模型增加子对象*/
P6Model* P6Model::AddChild(const QString& name)
{
    int pos = name.indexOf("$");//从左至右查找$分隔符
	//逻辑设备/逻辑节点$数据对象$对象属性
    QString name_d;
    QString name_left;
    if(pos==-1){
        name_d=name;
    }
    else{
        name_d = name.left(pos);    //如果分隔到左侧部分
        name_left = name.mid(pos+1);//剩余部分
    }
	//查找本对象的子对象
    P6Model* m=0;
    foreach (QObject* ch, children()) 
	{
        P6Model* cm = qobject_cast<P6Model*>(ch);
        if(!cm){
            continue;
        }
        if(cm->GetName() == name_d){
            m=cm;
            break;
        }
    }

	//根据名称未能查到子对象则需要创建
    if(!m){
        m = CreateChild();
        if(!m){
            return 0;
        }
        m->SetName(name_d);
    }
	//如果已经是最后一层了(数据属性层)
    if(name_left.isEmpty()){
        return m;
    }

	//否则递归调用创建下一层子对象
    return m->AddChild(name_left);
}

QString P6Model::GetName()
{
    return m_name;
}

void P6Model::SetName(const QString& name)
{
    m_name=name;
}

QVariant P6Model::GetModel()
{
    QVariantMap map;
    map["name"]=GetName();
    map["children"]=GetChildrenModel();
    return map;
}


QVariantList P6Model::GetChildrenModel()
{
    QVariantList list;
    foreach (QObject* o, children()) {
        P6Model* m = qobject_cast<P6Model*>(o);
        if(!m){
            continue;
        }
        list<<m->GetModel();
    }
    return list;
}

QStringList P6Model::GetNameList(bool &more, bool &after, int max, const QString &afterName)
{
    QStringList sl;
    QString ref = GetRefName();
    if(!this->inherits("P6LD")){
        if(after){
            if( ref == afterName){
                after=false;
            }
        }
        else{
            if(max==0){
                more=true;
            }
            else{
                sl += ref;
                more=false;
            }
        }
        if(more){
           return sl;
        }
    }
    foreach (QObject* o, children()) {
        P6Model* m = qobject_cast<P6Model*>(o);
        if(!m){
            continue;
        }
        sl += m->GetNameList(more,after,max-sl.count(),afterName);
        if(more){
            return sl;
        }
    }
    return sl;
}
