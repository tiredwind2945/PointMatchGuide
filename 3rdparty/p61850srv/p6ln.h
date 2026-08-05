#ifndef P6LN_H
#define P6LN_H

#include <QObject>
#include "p6model.h"
#include <QDomElement>
#include "p6fc.h"
#include "p6data.h"
#include "p6dataset.h"

class P6LN : public P6Data
{
    Q_OBJECT
public:
	//构造函数
    explicit P6LN(QObject *parent = 0);
	//析构函数
    virtual ~P6LN();
	//从xml节点加载模型
    void Load(QDomElement e);

	//从xml节点数据集\报告控制块\日志控制块
    void LoadDS(QDomElement e);

	//获取名称
    QString GetRefName();

	//创建子对象虚函数，不同继承类有不同含义
    virtual P6Model * CreateChild();

	//返回当前逻辑节点包含的所有数据集
    QList<P6DataSet*> GetDSList();

    virtual QVariant GetModel();

	//枚举值
    int EnumValue(const QString& s,const QString& e,QDomElement scl);

	//从xml节点加载报告控制块
    void LoadReport(QDomElement e);

	//加载配置
    void LoadSetting(QDomElement e);

    void LoadLog(QDomElement e);

    void InitControl();
private:
	//创建一个数据对象
    void AddDo(QDomElement e, const QString& parentName=QString());

	//创建一个数据对象属性
    void AddDA(QDomElement e,
               const QString& cdc,
               const QString& parentName=QString(),
               const QString& fc=QString());

	//从数据对象实例设置数据值
    void SetDataValueFromDOI(QDomElement e,const QString parentName);
private:
    QList<P6DataSet*> m_lstDataSet;
};

#endif // P6LN_H
