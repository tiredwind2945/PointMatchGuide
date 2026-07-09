#pragma once

#include <QWidget>
#include <QPointer>
#include <QStandardItemModel>
#include <QStringList>
#include <QVariantMap>
#include <qvariant.h>

namespace Ui {
class Page_61850;
}

class QStandardItem;

class Page_61850 : public QWidget
{
    Q_OBJECT
public:
    explicit Page_61850(QWidget *parent = nullptr);
    ~Page_61850();
    void initUI();

    QSet<QString> getScdReferences();                   // 从SCD解析出的点位中获取所有的reference，返回一个set集合

    void setSCDInfo(const QString &scd_path);
    void addIEDTreeItem(QStandardItem *tree_item);

    /// 从数据库加载 IED/Point 数据并重建树
    void loadFromDB(int projectId);
    /// 清空 IED 树
    void clearIEDTree();

    // 根据传入的reference和新的数值，更新表格中对应行的数值、质量、时标等信息
    void updateSimuDataByRef(const QVariantList &dataList);

private:
    void addRowYX(int row,
        QString ldInst,
        QString lnClass,
        QString lnInst,
        QString doName,
        QString daName,
        QString fc,
        QString ref
        );
    void addRowYC(int row,
        QString ldInst,
        QString lnClass,
        QString lnInst,
        QString doName,
        QString daName,
        QString fc,
        QString ref
        );

private slots:
    void onSimuYXClicked();     // 手动模拟遥信按钮点击槽
    void onSimuYCClicked();     // 手动模拟遥测按钮点击槽

private:
    Ui::Page_61850 *ui;

    QStandardItemModel *m_treemodel_ied;
    QString m_current_scdfile;

    QMap<QString, int> m_map_ref_yx_row;   // reference到遥信表格行号的映射
    QMap<QString, int> m_map_ref_yc_row;   // reference到遥测表格行号的映射
};
