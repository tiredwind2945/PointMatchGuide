#include "mappingmanagerdialog.h"

#include "dbmanager.h"
#include "include/simuui_helper.h"

#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QGroupBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QMessageBox>
#include <QDebug>

MappingManagerDialog::MappingManagerDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("点映射人工修正");
    // QDialog 默认窗口标志（Qt::Dialog）在 X11 下不可缩放且无最大化按钮，
    // 改为独立窗口标志以支持拖拽缩放与最大化
    setWindowFlags(Qt::Window);
    resize(1100, 640);
    setMinimumSize(720, 420);
    buildUi();
    refresh();
}

void MappingManagerDialog::buildUi()
{
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText("搜索：主站名称/点号、RCD名称/点号、SCD引用、IED、备注");
    m_typeFilter = new QComboBox(this);
    m_typeFilter->addItems({"全部", "遥信", "遥测"});

    m_table = new QTableWidget(this);
    m_table->setColumnCount(9);
    m_table->setHorizontalHeaderLabels(
        {"状态", "主站号", "主站名称", "RCD点号", "RCD名称", "SCD Reference", "IED", "相似度", "备注"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);

    m_cmbMaster = new QComboBox(this);
    m_cmbRcd = new QComboBox(this);
    m_cmbScd = new QComboBox(this);
    m_cmbStatus = new QComboBox(this);
    m_cmbStatus->addItems({"AUTO", "MANUAL", "UNMAPPED"});
    m_notes = new QLineEdit(this);

    m_btnApply = new QPushButton("应用修改", this);
    m_btnCreate = new QPushButton("新建映射", this);
    m_btnDelete = new QPushButton("删除选中", this);
    m_btnRefresh = new QPushButton("刷新", this);

    auto *topBar = new QHBoxLayout;
    topBar->addWidget(m_search, 1);
    topBar->addWidget(new QLabel("类型:", this));
    topBar->addWidget(m_typeFilter);
    topBar->addStretch();
    topBar->addWidget(m_btnRefresh);

    auto *editForm = new QFormLayout;
    editForm->addRow("主站点:", m_cmbMaster);
    editForm->addRow("RCD点:", m_cmbRcd);
    editForm->addRow("SCD点:", m_cmbScd);
    editForm->addRow("状态:", m_cmbStatus);
    editForm->addRow("备注:", m_notes);

    auto *editBox = new QGroupBox("修正当前映射（未关联 = 留空即可解除对应关联）", this);
    editBox->setLayout(editForm);

    auto *btnRow = new QHBoxLayout;
    btnRow->addWidget(m_btnApply);
    btnRow->addWidget(m_btnCreate);
    btnRow->addWidget(m_btnDelete);
    btnRow->addStretch();

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(topBar);
    mainLayout->addWidget(m_table, 1);
    mainLayout->addWidget(editBox);
    mainLayout->addLayout(btnRow);

    connect(m_search, &QLineEdit::textChanged, this, &MappingManagerDialog::applyFilter);
    connect(m_typeFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MappingManagerDialog::applyFilter);
    connect(m_table, &QTableWidget::cellClicked, this,
            [this](int, int) { onRowSelected(); });
    connect(m_btnApply, &QPushButton::clicked, this, &MappingManagerDialog::onApply);
    connect(m_btnCreate, &QPushButton::clicked, this, &MappingManagerDialog::onCreate);
    connect(m_btnDelete, &QPushButton::clicked, this, &MappingManagerDialog::onDelete);
    connect(m_btnRefresh, &QPushButton::clicked, this, &MappingManagerDialog::refresh);
}

// ================= 数据加载 =================

void MappingManagerDialog::refresh()
{
    m_currentMappingId = -1;
    if (!DBManager::instance().isProjectOpen()) {
        m_mappings.clear();
        m_masters.clear();
        m_rcds.clear();
        m_scds.clear();
        m_table->setRowCount(0);
        return;
    }

    const int projectId = DBManager::instance().currentProjectId();
    m_mappings = DBManager::instance().loadPointMappings(projectId);
    m_masters  = DBManager::instance().loadMasterPoints(projectId);
    m_rcds     = DBManager::instance().loadRcdPoints(projectId);
    m_scds     = DBManager::instance().loadScdPoints(projectId);

    fillPointCombos();
    applyFilter();
}

void MappingManagerDialog::locateMapping(int mappingId)
{
    if (mappingId <= 0)
        return;
    // 清除筛选，保证目标行可见
    m_search->clear();
    m_typeFilter->setCurrentIndex(0);
    applyFilter();
    for (int r = 0; r < m_table->rowCount(); ++r) {
        auto *idItem = m_table->item(r, 0);
        if (!idItem || idItem->data(Qt::UserRole).toInt() != mappingId)
            continue;
        m_table->selectRow(r);
        m_table->scrollToItem(m_table->item(r, 0), QAbstractItemView::PositionAtCenter);
        break;
    }
}

void MappingManagerDialog::fillPointCombos()
{
    // 下拉不做类型过滤，保证任意映射都能回填显示
    m_cmbMaster->clear();
    m_cmbMaster->addItem("（未关联）", 0);
    QStringList masters;
    for (const auto &mp : m_masters) {
        const QString t = mp.pointType == 1 ? "遥信" : (mp.pointType == 2 ? "遥测" : "未知");
        masters << QString("%1  %2（%3）").arg(mp.masterPointNo).arg(mp.name).arg(t);
    }
    m_cmbMaster->addItems(masters);
    for (int i = 0; i < m_masters.size(); ++i)
        m_cmbMaster->setItemData(i + 1, m_masters[i].id);

    m_cmbRcd->clear();
    m_cmbRcd->addItem("（未关联）", 0);
    QStringList rcds;
    for (const auto &r : m_rcds) {
        const QString t = r.pointType == 1 ? "遥信" : (r.pointType == 2 ? "遥测" : "未知");
        rcds << QString("%1  %2（%3）").arg(r.pointNo).arg(r.description).arg(t);
    }
    m_cmbRcd->addItems(rcds);
    for (int i = 0; i < m_rcds.size(); ++i)
        m_cmbRcd->setItemData(i + 1, m_rcds[i].id);

    m_cmbScd->clear();
    m_cmbScd->addItem("（未关联）", 0);
    QStringList scds;
    for (const auto &s : m_scds) {
        const QString t = s.pointType == 1 ? "遥信" : (s.pointType == 2 ? "遥测" : "未知");
        scds << QString("%1  %2（%3）").arg(s.iedName).arg(s.reference).arg(t);
    }
    m_cmbScd->addItems(scds);
    for (int i = 0; i < m_scds.size(); ++i)
        m_cmbScd->setItemData(i + 1, m_scds[i].id);
}

// ================= 表格 =================

void MappingManagerDialog::applyFilter()
{
    m_table->setRowCount(0);
    const int typeFilter = m_typeFilter->currentIndex();   // 0=全部 1=遥信 2=遥测
    const QString kw = m_search->text().trimmed().toLower();

    for (const auto &m : m_mappings) {
        int type = m.masterPointType != 0 ? m.masterPointType : m.scdPointType;
        if (typeFilter != 0 && type != typeFilter)
            continue;

        if (!kw.isEmpty()) {
            const QString hay = QString("%1 %2 %3 %4 %5 %6 %7")
                .arg(m.masterPointName).arg(m.masterPointNo)
                .arg(m.rcdPointName).arg(m.rcdPointNo)
                .arg(m.scdReference).arg(m.iedName).arg(m.notes)
                .toLower();
            if (!hay.contains(kw))
                continue;
        }

        const int row = m_table->rowCount();
        m_table->insertRow(row);

        auto *stItem = new QTableWidgetItem(m.mappingStatus);
        if (m.mappingStatus == "AUTO")      stItem->setForeground(Qt::darkGreen);
        else if (m.mappingStatus == "MANUAL") stItem->setForeground(Qt::blue);
        else stItem->setForeground(Qt::gray);
        m_table->setItem(row, 0, stItem);
        m_table->setItem(row, 1, new QTableWidgetItem(m.masterPointNo > 0 ? QString::number(m.masterPointNo) : ""));
        m_table->setItem(row, 2, new QTableWidgetItem(m.masterPointName));
        m_table->setItem(row, 3, new QTableWidgetItem(m.rcdPointNo > 0 ? QString::number(m.rcdPointNo) : ""));
        m_table->setItem(row, 4, new QTableWidgetItem(m.rcdPointName));
        m_table->setItem(row, 5, new QTableWidgetItem(m.scdReference));
        m_table->setItem(row, 6, new QTableWidgetItem(m.iedName));
        m_table->setItem(row, 7, new QTableWidgetItem(m.similarity > 0 ? QString::number(m.similarity, 'f', 2) : ""));
        m_table->setItem(row, 8, new QTableWidgetItem(m.notes));

        m_table->item(row, 0)->setData(Qt::UserRole, m.id);
    }

    resizeTableColumnsToContents(m_table);
    m_table->horizontalHeader()->setStretchLastSection(true);
}

// ================= 编辑 =================

void MappingManagerDialog::onRowSelected()
{
    const int row = m_table->currentRow();
    if (row < 0 || !m_table->item(row, 0)) return;

    const int mappingId = m_table->item(row, 0)->data(Qt::UserRole).toInt();
    m_currentMappingId = mappingId;
    if (mappingId <= 0) return;

    const PointMappingRecord *found = nullptr;
    for (const auto &m : m_mappings) {
        if (m.id == mappingId) { found = &m; break; }
    }
    if (!found) return;

    const auto select = [this](QComboBox *cmb, int id) {
        const int idx = cmb->findData(id);
        cmb->setCurrentIndex(idx >= 0 ? idx : 0);
    };
    select(m_cmbMaster, found->masterPointId);
    select(m_cmbRcd, found->rcdPointId);
    select(m_cmbScd, found->scdPointId);

    const int si = m_cmbStatus->findText(found->mappingStatus);
    m_cmbStatus->setCurrentIndex(si >= 0 ? si : 0);
    m_notes->setText(found->notes);
}

void MappingManagerDialog::onApply()
{
    if (m_currentMappingId <= 0) {
        QMessageBox::information(this, "映射管理", "请先在表格中选择一条映射。");
        return;
    }

    auto &db = DBManager::instance();
    bool ok = db.updateMappingLinks(m_currentMappingId,
                                    comboId(m_cmbScd), comboId(m_cmbRcd), comboId(m_cmbMaster));
    ok = db.updateMappingStatus(m_currentMappingId, m_cmbStatus->currentText()) && ok;
    ok = db.updateMappingNotes(m_currentMappingId, m_notes->text().trimmed()) && ok;

    if (!ok)
        QMessageBox::warning(this, "映射管理", "保存失败，请查看日志。");
    refresh();
}

void MappingManagerDialog::onCreate()
{
    const int scdId = comboId(m_cmbScd);
    const int rcdId = comboId(m_cmbRcd);
    const int masterId = comboId(m_cmbMaster);
    if (scdId <= 0 && rcdId <= 0 && masterId <= 0) {
        QMessageBox::information(this, "新建映射", "请至少选择主站点、RCD 或 SCD 中的一个。");
        return;
    }

    const int id = DBManager::instance().savePointMapping(
        DBManager::instance().currentProjectId(), scdId, rcdId, masterId, 0, 0.0, "MANUAL");
    if (id > 0) {
        refresh();
        QMessageBox::information(this, "新建映射", "已创建映射（MANUAL）。");
    } else {
        QMessageBox::warning(this, "新建映射", "创建失败！");
    }
}

void MappingManagerDialog::onDelete()
{
    if (m_currentMappingId <= 0) {
        QMessageBox::information(this, "映射管理", "请先在表格中选择一条映射。");
        return;
    }
    if (QMessageBox::question(this, "删除映射",
            "确定删除当前选中的映射吗？", QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    if (DBManager::instance().deletePointMapping(m_currentMappingId))
        refresh();
    else
        QMessageBox::warning(this, "删除映射", "删除失败！");
}

int MappingManagerDialog::comboId(QComboBox *cmb) const
{
    return cmb->currentData().toInt();
}
