#ifndef P6MODEL_H
#define P6MODEL_H

#include <QObject>
/*61850模型描述类，包含层次关系*/
class P6Model : public QObject
{
    Q_OBJECT
public:
    explicit P6Model(QObject *parent = 0);
    virtual QString GetRefName();
    virtual QString GetDataName();
    virtual P6Model * CreateChild();

    P6Model* AddChild(const QString& name);
    P6Model* FindChild(const QString& name);

    P6Model* GetParent(const QString& clName);
    QStringList GetNameList(bool & more,bool &after, int max=100,const QString& afterName=QString());

    QString GetName();
    virtual void SetName(const QString& name);

    virtual QVariant GetModel();
    QVariantList GetChildrenModel();
private:
    QString m_name;
};

#endif // P6MODEL_H
