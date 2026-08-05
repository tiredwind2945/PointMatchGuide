#ifndef SETTINGHANDLER_H
#define SETTINGHANDLER_H

#include <QObject>
#include "p6datahandler.h"
#include <QVariantList>

class P6LN;
class SettingHandler : public P6DataHandler
{
    Q_OBJECT
public:
    explicit SettingHandler(QObject *parent = 0);
    virtual int WriteValue(P6Data* data,const QVariant& v, void* clientID,bool& update);
    bool SetValue(P6Data *data, const QVariant &v);
    QString GetRef();
    void InitVars();
    bool IsSG(P6Data* data);
    bool IsSE(P6Data* data);

    void SelectEditSG();
    void SelectActSG(bool write=true);

    void SavedEditSG();
    QVariant Load(const QString& group, const QString& name);
    void Save(const QString& group, const QString& name, const QVariant& value);
    QString SettingFile(const QString& group);
    P6Data* GetSE(P6Data* data);

    void AddSetting(P6Data* d,bool edit);
public:
    P6Data* m_NumOfSG;
    P6Data* m_ActSG;
    P6Data* m_EditSG;
    P6Data* m_CnfEdit;
    P6Data* m_LActTm;
    P6LN*   m_ln;
    QList<P6Data*> m_lstSG;
    QList<P6Data*> m_lstSE;

    QVariantList m_lstCfg;
};

#endif // SETTINGHANDLER_H
