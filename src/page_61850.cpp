#include "page_61850.h"
#include "netbridge.h"
#include "ui_page_61850.h"
#include "./include/constexpr_string.h"
#include "mainwindow.h"
#include "dbmanager.h"

#include <QDebug>
#include <qabstractitemview.h>
#include <qfileinfo.h>
#include <QProgressDialog>
#include <QThread>
#include <qjsonarray.h>
#include <qjsonobject.h>
#include <qlineedit.h>
#include <qobject.h>
#include <qpushbutton.h>
#include <QIntValidator>
#include <QDoubleValidator>
#include <QStyledItemDelegate>


void setOnlyOneColumnEditable(QTableWidget* table, int editableCol)
{
    if (!table) return;

    for (int row = 0; row < table->rowCount(); ++row)
    {
        for (int col = 0; col < table->columnCount(); ++col)
        {
            QTableWidgetItem* item = table->item(row, col);
            if (!item) continue;

            if (col == editableCol)
                item->setFlags(item->flags() | Qt::ItemIsEditable);
            else
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        }
    }
}

class YXValDelegate : public QStyledItemDelegate
{
public:
    explicit YXValDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent) {}

    QWidget *createEditor(QWidget *parent,
                          const QStyleOptionViewItem &,
                          const QModelIndex &index) const override
    {
        QLineEdit *editor = new QLineEdit(parent);

        // 假设第3列是数值列
        if (index.column() == 10)
        {
            // 这里只允许 0 或 1（遥信）
            QRegularExpression reg("^[01]$");
            editor->setValidator(new QRegularExpressionValidator(reg, editor));
        }

        return editor;
    }
};
class YCValDelegate : public QStyledItemDelegate
{
public:
    YCValDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent) {}

    QWidget *createEditor(QWidget *parent,
                          const QStyleOptionViewItem &,
                          const QModelIndex &) const override
    {
        QLineEdit *editor = new QLineEdit(parent);

        QDoubleValidator *validator = new QDoubleValidator(editor);
        validator->setRange(-100000, 100000);
        validator->setDecimals(3);

        editor->setValidator(validator);

        return editor;
    }
};


Page_61850::Page_61850(QWidget *parent) : QWidget(parent), ui(new Ui::Page_61850)
{
    ui->setupUi(this);
    this->initUI();
}

Page_61850::~Page_61850()
{
    delete ui;
}

void Page_61850::initUI()
{
    this->setWindowTitle("61850点表");
    this->setWindowIcon(QIcon(":/resources/appicon.svg"));
    ui->sp_main->setChildrenCollapsible(false);
    ui->sp_main->setSizes(QList<int>() << 2000 << 8000);
    ui->lbl_scdinfo->setText("请在首页选择SCD文件");

    // 初始化左侧IED树
    m_treemodel_ied = new QStandardItemModel(ui->tree_ied);
    // ui->tree_ied->setProperty("styleID", "navigation");
    ui->tree_ied->setHeaderHidden(true);
    ui->tree_ied->setFrameShape(QFrame::NoFrame);
    ui->tree_ied->setFocusPolicy(Qt::NoFocus);
    ui->tree_ied->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->tree_ied->setIconSize(QSize(18, 18));
    ui->tree_ied->setRootIsDecorated(false);
    ui->tree_ied->setIndentation(24);
    ui->tree_ied->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ui->tree_ied->setModel(m_treemodel_ied);

    // 初始化遥信表
    ui->tbw_simu_yx->setColumnCount(WISCOM::VAR::LBL_TABLEHEADERS_61850.size());
    ui->tbw_simu_yx->setHorizontalHeaderLabels(WISCOM::VAR::LBL_TABLEHEADERS_61850);
    ui->tbw_simu_yx->setAlternatingRowColors(true);
    ui->tbw_simu_yx->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_simu_yx->setEditTriggers(QAbstractItemView::DoubleClicked);
    ui->tbw_simu_yx->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->tbw_simu_yx->horizontalHeader()->setStretchLastSection(true);
    ui->tbw_simu_yx->setItemDelegateForColumn(10, new YXValDelegate(this)); // 为数值列设置专用的delegate

    // 初始化遥测表
    ui->tbw_simu_yc->setColumnCount(WISCOM::VAR::LBL_TABLEHEADERS_61850.size());
    ui->tbw_simu_yc->setHorizontalHeaderLabels(WISCOM::VAR::LBL_TABLEHEADERS_61850);
    ui->tbw_simu_yc->setAlternatingRowColors(true);
    ui->tbw_simu_yc->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_simu_yc->setEditTriggers(QAbstractItemView::DoubleClicked);
    ui->tbw_simu_yc->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->tbw_simu_yc->horizontalHeader()->setStretchLastSection(true);
    ui->tbw_simu_yc->setItemDelegateForColumn(10, new YCValDelegate(this)); // 为数值列设置专用的delegate

    // signal-slot
    connect(ui->tree_ied, &QTreeView::doubleClicked, this, [=](const QModelIndex &index){
        // 首先清空表格
        ui->tbw_simu_yx->setRowCount(0);
        ui->tbw_simu_yc->setRowCount(0);
        m_map_ref_yx_row.clear();
        m_map_ref_yc_row.clear();

        // 获取被双击的IED节点的数据
        auto item = m_treemodel_ied->itemFromIndex(index);
        QVariantMap data_map = item->data().toMap();
        QString name = data_map["name"].toString();
        QStringList ip_list = data_map["ip"].toStringList();
        QString manufacturer = data_map["manufacturer"].toString();
        QString desc = data_map["desc"].toString();
        auto pointList = data_map["point"].toList();

        // 遍历所有点，判断是遥信还是遥测，并填充到对应的表格中
        int row_yx = 0;
        int row_yc = 0;
        for(int i = 0; i < pointList.size(); ++i){
            auto point = pointList.at(i);
            QVariantMap pointMap = point.toMap();
            QString ldInst = pointMap["ldInst"].toString();
            QString lnClass = pointMap["lnClass"].toString();
            QString lnInst = pointMap["lnInst"].toString();
            QString doName = pointMap["doName"].toString();
            QString daName = pointMap["daName"].toString();
            QString fc = pointMap["fc"].toString();
            QString ref = pointMap["ref"].toString();
            // 判断是遥信还是遥测
            if(fc == "ST") {            // 遥信
                if(m_map_ref_yx_row.contains(ref))
                    qDebug()<<"Reference already exists in YX map:" << ref;

                this->addRowYX(row_yx, ldInst, lnClass, lnInst, doName, daName, fc, ref);
                m_map_ref_yx_row[ref] = row_yx;   // 记录reference到行号的映射
                row_yx++;
            } else if(fc == "MX") {     // 遥测
                this->addRowYC(row_yc, ldInst, lnClass, lnInst, doName, daName, fc, ref);
                m_map_ref_yc_row[ref] = row_yc;   // 记录reference到行号的映射
                row_yc++;
            }
        }

        setOnlyOneColumnEditable(ui->tbw_simu_yx, 10);
        setOnlyOneColumnEditable(ui->tbw_simu_yc, 10);
    });

    connect(ui->btn_getvalues, &QPushButton::clicked, this, [=](){
        // 首先获取当前tab页是遥信还是遥测，然后获取当前页面表格的所有选中行
        QWidget *cur_tab = ui->tab_simusub->currentWidget();
        QTableWidget *table = nullptr;
        if (cur_tab == ui->tbw_simu_yx || cur_tab->isAncestorOf(ui->tbw_simu_yx))
            table = ui->tbw_simu_yx;
        else if (cur_tab == ui->tbw_simu_yc || cur_tab->isAncestorOf(ui->tbw_simu_yc))
            table = ui->tbw_simu_yc;
        if (!table) {
            qDebug() << "未找到当前页对应的表格";
            return;
        }
        // 获取选中行
        QList<int> checkedRows;
        for (int row = 0; row < table->rowCount(); ++row) {
            QTableWidgetItem *chk = table->item(row, 0);
            if (chk && chk->checkState() == Qt::Checked)                checkedRows.append(row);
        }

        // 找到当前选中行的IED信息，放在iedArray中
        auto cur_treeitem = m_treemodel_ied->itemFromIndex(ui->tree_ied->currentIndex());
        QJsonArray  iedArray;
        iedArray.append(cur_treeitem->text());
        // 遍历选中行，获取每行的reference，放在refArray中
        QJsonArray  refArray;
        for (int row : checkedRows) {
            auto ref = table->item(row, 0)->toolTip();
            refArray.append(ref);
        }

        QJsonObject data;
        data["ref"] = refArray;
        data["ied"] = iedArray;
        table == ui->tbw_simu_yx ? data["type"] = "status" : data["type"] = "analog";

        qDebug() << "para------------------------" << data;
        MainWindow::getMainWindow()->getNetBridge()->publish(TopicGetAllVal, data);
    });
    connect(ui->btn_sendvalues, &QPushButton::clicked, this, [this](){
        // 首先获取当前tab页是遥信还是遥测，然后获取当前页面表格的所有选中行
        QWidget *cur_tab = ui->tab_simusub->currentWidget();
        QTableWidget *table = nullptr;

        if (cur_tab == ui->tbw_simu_yx || cur_tab->isAncestorOf(ui->tbw_simu_yx))
            table = ui->tbw_simu_yx;
        else if (cur_tab == ui->tbw_simu_yc || cur_tab->isAncestorOf(ui->tbw_simu_yc))
            table = ui->tbw_simu_yc;
    
        if (!table) {
            qDebug() << "未找到当前页对应的表格";
            return;
        }
    
        // 获取选中行
        QList<int> checkedRows;
        for (int row = 0; row < table->rowCount(); ++row) {
            QTableWidgetItem *chk = table->item(row, 0);
            if (chk && chk->checkState() == Qt::Checked)
                checkedRows.append(row);
        }
        // 遍历选中行，获取每行的reference和数值，通过netbridge发送出去（只能一个点一个点发）
        for (int row : checkedRows) {
            auto val_str = table->item(row, 10)->text();
            if(val_str.isEmpty())   continue;

            // 通过netbridge发送数据
            QJsonObject data;
            data["ref"] = table->item(row, 0)->toolTip();

            auto value = val_str.toInt();
            data["value"] = value;

            if(table == ui->tbw_simu_yx){
                data["nodeType"] = "遥信";
                MainWindow::getMainWindow()->getNetBridge()->publish(TopicSetDi, data);
            }
            else if(table == ui->tbw_simu_yc){
                data["nodeType"] = "遥测";
                MainWindow::getMainWindow()->getNetBridge()->publish(TopicSetAi, data);
            }
        }
    });
    connect(ui->btn_clear, &QPushButton::clicked, this, [=](){
        // 清空数值，质量，时标这几列的内容
        for(int row = 0; row <  ui->tbw_simu_yx->rowCount(); ++row) {
            ui->tbw_simu_yx->item(row, 7)->setText("");
            ui->tbw_simu_yx->item(row, 8)->setText("");
            ui->tbw_simu_yx->item(row, 9)->setText("");
            ui->tbw_simu_yx->item(row, 10)->setText("");
        }
        for(int row = 0; row <  ui->tbw_simu_yc->rowCount(); ++row) {
            ui->tbw_simu_yc->item(row, 7)->setText("");
            ui->tbw_simu_yc->item(row, 8)->setText("");
            ui->tbw_simu_yc->item(row, 9)->setText("");
            ui->tbw_simu_yc->item(row, 10)->setText("");
        }
    });

    connect(ui->le_simu_search, &QLineEdit::textChanged, [=](const QString &text){
        // 如果搜索文本为空，则显示所有行
        if(text.isEmpty()) {
            for(int row = 0; row < ui->tbw_simu_yx->rowCount(); ++row) {
                ui->tbw_simu_yx->setRowHidden(row, false);
            }
            for(int row = 0; row < ui->tbw_simu_yc->rowCount(); ++row) {
                ui->tbw_simu_yc->setRowHidden(row, false);
            }
            return;
        }
        // 如果遥信遥测的reference中包含搜索文本，则显示该行，否则隐藏
        for(int row = 0; row < ui->tbw_simu_yx->rowCount(); ++row) {
            bool match = ui->tbw_simu_yx->item(row, 0)->toolTip().contains(text, Qt::CaseInsensitive);
            ui->tbw_simu_yx->setRowHidden(row, !match);
        }
        for(int row = 0; row < ui->tbw_simu_yc->rowCount(); ++row) {
            bool match = ui->tbw_simu_yc->item(row, 0)->toolTip().contains(text, Qt::CaseInsensitive);
            ui->tbw_simu_yc->setRowHidden(row, !match);
        }
    });
}

QSet<QString> Page_61850::getScdReferences(){
    QSet<QString> scd_refs;
    for(int i = 0; i < m_treemodel_ied->rowCount(); ++i) {
        auto item = m_treemodel_ied->item(i);
        QVariantMap data_map = item->data().toMap();
        auto pointList = data_map["point"].toList();
        for(const auto &point : pointList) {
            QVariantMap pointMap = point.toMap();
            QString ref = pointMap["reference"].toString();
            scd_refs.insert(ref);
        }
    }
    return scd_refs;
}

void Page_61850::setSCDInfo(const QString &scd_path){
    if(scd_path.isEmpty()) {
        ui->lbl_scdinfo->setText("未导入SCD文件");
        ui->lbl_scdinfo->setToolTip("");
        ui->lbl_ied_num->setText("0");
    }
    else {
        ui->lbl_scdinfo->setText(QFileInfo(scd_path).fileName());
        ui->lbl_scdinfo->setToolTip("SCD文件: " + scd_path );
        ui->lbl_ied_num->setText(QString::number(m_treemodel_ied->rowCount()));
    }
}

void Page_61850::addRowYX(int row, QString ldInst, QString lnClass, QString lnInst, QString doName, QString daName, QString fc, QString ref){
    ui->tbw_simu_yx->insertRow(row);

    QTableWidgetItem *checkItem = new QTableWidgetItem(ref);                                                 // 起始（复选框）
    checkItem->setCheckState(Qt::Unchecked);
    checkItem->setToolTip(ref);
    ui->tbw_simu_yx->setItem(row, 0, checkItem);
    ui->tbw_simu_yx->setItem(row, 1, new QTableWidgetItem(ldInst));
    ui->tbw_simu_yx->setItem(row, 2, new QTableWidgetItem(lnClass));
    ui->tbw_simu_yx->setItem(row, 3, new QTableWidgetItem(lnInst));
    ui->tbw_simu_yx->setItem(row, 4, new QTableWidgetItem(doName));
    ui->tbw_simu_yx->setItem(row, 5, new QTableWidgetItem(daName));
    ui->tbw_simu_yx->setItem(row, 6, new QTableWidgetItem(fc));
    ui->tbw_simu_yx->setItem(row, 7, new QTableWidgetItem(""));
    ui->tbw_simu_yx->setItem(row, 8, new QTableWidgetItem(""));
    ui->tbw_simu_yx->setItem(row, 9, new QTableWidgetItem(""));
    ui->tbw_simu_yx->setItem(row, 10, new QTableWidgetItem(""));

    // 手动模拟按钮
    QPushButton *btn = new QPushButton("模拟");
    btn->setProperty("row", row);
    connect(btn, &QPushButton::clicked, this, &Page_61850::onSimuYXClicked);
    ui->tbw_simu_yx->setCellWidget(row, 11, btn);
}

void Page_61850::addRowYC(int row, QString ldInst, QString lnClass, QString lnInst, QString doName, QString daName, QString fc, QString ref){
    ui->tbw_simu_yc->insertRow(row);

    QTableWidgetItem *checkItem = new QTableWidgetItem(ref);                                                 // 起始（复选框）
    checkItem->setCheckState(Qt::Unchecked);
    checkItem->setToolTip(ref);
    ui->tbw_simu_yc->setItem(row, 0, checkItem);
    ui->tbw_simu_yc->setItem(row, 1, new QTableWidgetItem(ldInst));
    ui->tbw_simu_yc->setItem(row, 2, new QTableWidgetItem(lnClass));
    ui->tbw_simu_yc->setItem(row, 3, new QTableWidgetItem(lnInst));
    ui->tbw_simu_yc->setItem(row, 4, new QTableWidgetItem(doName));
    ui->tbw_simu_yc->setItem(row, 5, new QTableWidgetItem(daName));
    ui->tbw_simu_yc->setItem(row, 6, new QTableWidgetItem(fc));
    ui->tbw_simu_yc->setItem(row, 7, new QTableWidgetItem(""));
    ui->tbw_simu_yc->setItem(row, 8, new QTableWidgetItem(""));
    ui->tbw_simu_yc->setItem(row, 9, new QTableWidgetItem(""));
    ui->tbw_simu_yc->setItem(row, 10, new QTableWidgetItem(""));

    // 手动模拟按钮
    QPushButton *btn = new QPushButton("模拟");
    btn->setProperty("row", row);
    connect(btn, &QPushButton::clicked, this, &Page_61850::onSimuYCClicked);
    ui->tbw_simu_yc->setCellWidget(row, 11, btn);
}

void Page_61850::addIEDTreeItem(QStandardItem *tree_item){
    m_treemodel_ied->appendRow(tree_item);
}

void Page_61850::clearIEDTree()
{
    m_treemodel_ied->clear();
    ui->lbl_ied_num->setText("0");
}

void Page_61850::loadFromDB(int projectId)
{
    clearIEDTree();

    QVector<QVariantMap> ieds = DBManager::instance().loadIeds(projectId);
    qDebug() << "Loading IEDs from DB:" << ieds.size() << "for project" << projectId;

    for (const QVariantMap &iedRow : qAsConst(ieds)) {
        int dbIedId   = iedRow["id"].toInt();
        QString name  = iedRow["name"].toString();
        QString mfgr  = iedRow["manufacturer"].toString();
        QString desc  = iedRow["description"].toString();
        QString ap    = iedRow["access_point"].toString();
        QString ip    = iedRow["ip"].toString();

        // 构造与 ScdWorker 一致的 QVariantMap
        QVariantMap dataMap;
        dataMap["name"]         = name;
        dataMap["ip"]           = ip.isEmpty() ? QStringList() : QStringList{ip};
        dataMap["manufacturer"] = mfgr;
        dataMap["desc"]         = desc;

        // 查询该 IED 下的点
        QVector<QVariantMap> pts = DBManager::instance().loadPointsByIed(dbIedId);
        QVariantList pointList;
        for (const QVariantMap &pt : qAsConst(pts)) {
            QVariantMap pm;
            pm["ldInst"]  = pt["ld_inst"];
            pm["lnClass"] = pt["ln_class"];
            pm["lnInst"]  = pt["ln_inst"];
            pm["doName"]  = pt["do_name"];
            pm["daName"]  = pt["da_name"];
            pm["fc"]      = pt["fc"];

            // reference 字段在 DB 中是 "reference"，但在 ScdWorker 中 key 是 "ref"
            // 两者都存以保证兼容
            QString ref = pt["reference"].toString();
            pm["ref"]         = ref;
            pm["reference"]   = ref;

            pointList.append(pm);
        }
        dataMap["point"] = pointList;

        // 构建树节点
        auto *item = new QStandardItem(name);
        item->setToolTip(QString("制造商: %1\n描述: %2").arg(mfgr, desc));
        item->setData(dataMap);
        m_treemodel_ied->appendRow(item);
    }

    ui->lbl_ied_num->setText(QString::number(m_treemodel_ied->rowCount()));

    // 设置 SCD 信息（从 project_file 表查询当前 SCD）
    auto files = DBManager::instance().getProjectFiles(projectId, 1 /* SCD */);
    QString scdPath;
    for (const auto &f : files) {
        if (f["is_current"].toInt() == 1) {
            scdPath = f["file_path"].toString();
            break;
        }
    }
    if (scdPath.isEmpty() && !files.isEmpty())
        scdPath = files.first()["file_path"].toString();

    m_current_scdfile = scdPath;
    setSCDInfo(scdPath);

    qDebug() << "IED tree rebuilt from DB, count:" << m_treemodel_ied->rowCount();
}

void Page_61850::onSimuYXClicked(){
    QPushButton *btn = qobject_cast<QPushButton *>(sender());
    if (!btn) return;

    // 通过 netbridge 发布遥信模拟数据
    int row = btn->property("row").toInt();
    auto str = ui->tbw_simu_yx->item(row, 10)->text();
    if(str.isEmpty()) {
        qDebug() << "遥信模拟值不能为空";
        return;
    }

    QVariantMap map;
    map["ref"] = ui->tbw_simu_yx->item(row, 0)->text();
    map["nodeType"] = "遥信";
    map["value"] = str.toInt();

    auto json = QJsonDocument::fromVariant(map);
    MainWindow::getMainWindow()->getNetBridge()->publish(TopicSetDi, "json", json.toJson());
}

void Page_61850::onSimuYCClicked(){
    QPushButton *btn = qobject_cast<QPushButton *>(sender());
    if (!btn) return;

    // 通过 netbridge 发布遥测模拟数据
    int row = btn->property("row").toInt();
    auto str = ui->tbw_simu_yc->item(row, 10)->text();
    if(str.isEmpty()) {
        qDebug() << "遥测模拟值不能为空";
        return;
    }

    QVariantMap map;
    map["ref"] = ui->tbw_simu_yc->item(row, 0)->text();
    map["nodeType"] = "遥测";
    map["value"] = str.toInt();

    auto json = QJsonDocument::fromVariant(map);
    MainWindow::getMainWindow()->getNetBridge()->publish(TopicSetAi, "json", json.toJson());
}

void Page_61850::updateSimuDataByRef(const QVariantList &dataList) {
    for(const auto &data : dataList) {
        QVariantMap dataMap = data.toMap();
        QString ref = dataMap["ref"].toString();
        QString value = QString::number(dataMap["v"].toInt());
        QString quality = QString::number(dataMap["q"].toInt());
        QString timestamp = dataMap["t"].toString();

        // 先在遥信表中查找
        if(m_map_ref_yx_row.contains(ref)) {
            int row = m_map_ref_yx_row[ref];
            ui->tbw_simu_yx->item(row, 7)->setText(value);
            ui->tbw_simu_yx->item(row, 8)->setText(quality);
            ui->tbw_simu_yx->item(row, 9)->setText(timestamp);
        }
        // 再在遥测表中查找
        else if(m_map_ref_yc_row.contains(ref)) {
            int row = m_map_ref_yc_row[ref];
            ui->tbw_simu_yc->item(row, 7)->setText(value);
            ui->tbw_simu_yc->item(row, 8)->setText(quality);
            ui->tbw_simu_yc->item(row, 9)->setText(timestamp);
        }
    }
}