#include "mappingmanagerdialog.h"

#include "dbmanager.h"
#include "include/simuui_helper.h"
#include "models/mapping_model.h"
#include "models/mapping_filter_proxy.h"

#include <QTableView>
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
#include <QAbstractItemView>
#include <QEvent>
#include <QTimer>
#include <QDebug>
#include <functional>

namespace {

QString typeLabel(int pointType)
{
    if (pointType == 1) return "遥信";
    if (pointType == 2) return "遥测";
    return "未知";
}

QString masterLabel(const MasterPointRecord &mp)
{
    return QString("%1  %2（%3）").arg(mp.masterPointNo).arg(mp.name).arg(typeLabel(mp.pointType));
}

QString rcdLabel(const RcdPointRecord &r)
{
    return QString("%1  %2（%3）").arg(r.pointNo).arg(r.description).arg(typeLabel(r.pointType));
}

QString scdLabel(const ScdPointRecord &s)
{
    return QString("%1  %2（%3）").arg(s.iedName).arg(s.reference).arg(typeLabel(s.pointType));
}

/// 下拉弹出监视器：监听 QComboBox 弹层 viewport 的 Show 事件触发懒加载
/// （本 Qt 5.15 构建的 QComboBox 未提供 popupAboutToShow 信号，故用事件过滤器）
class ComboPopupWatcher : public QObject
{
public:
    ComboPopupWatcher(QObject *parent, std::function<void()> onShow)
        : QObject(parent)
        , m_onShow(std::move(onShow))
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Show && m_onShow)
            m_onShow();
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> m_onShow;
};

} // namespace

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

MappingManagerDialog::~MappingManagerDialog()
{
    // 显式断开 model → proxy → view 的引用链：
    // 三者均为本对话框的子对象，QObject 按创建顺序析构（model/proxy 先于 view），
    // 若不先断开，view/proxy 将持有悬空模型指针导致关闭窗口时崩溃。
    if (m_table)
        m_table->setModel(nullptr);
    if (m_proxy)
        m_proxy->setSourceModel(nullptr);
}

void MappingManagerDialog::buildUi()
{
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText("搜索：主站名称/点号、RCD名称/点号、SCD引用、IED、备注");
    m_typeFilter = new QComboBox(this);
    m_typeFilter->addItems({"全部", "遥信", "遥测"});

    // 模型/视图分离：表格只渲染可见行，过滤交给代理模型，避免全量重建
    m_model = new MappingModel(this);
    m_proxy = new MappingFilterProxy(this);
    m_proxy->setSourceModel(m_model);

    m_table = new QTableView(this);
    m_table->setModel(m_proxy);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setHighlightSections(false);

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
    connect(m_table, &QTableView::clicked, this,
            [this](const QModelIndex &) { onRowSelected(); });
    connect(m_btnApply, &QPushButton::clicked, this, &MappingManagerDialog::onApply);
    connect(m_btnCreate, &QPushButton::clicked, this, &MappingManagerDialog::onCreate);
    connect(m_btnDelete, &QPushButton::clicked, this, &MappingManagerDialog::onDelete);
    connect(m_btnRefresh, &QPushButton::clicked, this, &MappingManagerDialog::refresh);

    // 下拉懒加载：首次展开时才填充全量项（弹层 Show 事件触发，
    // 延迟到事件循环中执行，避免在弹层打开过程中改动模型）
    auto installPopupWatcher = [this](QComboBox *cmb, int kind) {
        cmb->view()->viewport()->installEventFilter(
            new ComboPopupWatcher(cmb, [this, cmb, kind]() {
                QTimer::singleShot(0, this, [this, cmb, kind]() {
                    ensureComboLoaded(cmb, kind);
                });
            }));
    };
    installPopupWatcher(m_cmbMaster, CmbMaster);
    installPopupWatcher(m_cmbRcd, CmbRcd);
    installPopupWatcher(m_cmbScd, CmbScd);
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
        resetComboLazyState();
        m_model->setMappings(m_mappings);
        return;
    }

    const int projectId = DBManager::instance().currentProjectId();
    m_mappings = DBManager::instance().loadPointMappings(projectId);
    m_masters  = DBManager::instance().loadMasterPoints(projectId);
    m_rcds     = DBManager::instance().loadRcdPoints(projectId);
    m_scds     = DBManager::instance().loadScdPoints(projectId);

    // 数据可能变化：重置下拉懒加载状态，恢复仅"（未关联）"的基态
    resetComboLazyState();
    m_model->setMappings(m_mappings);
    // 列宽自适应：先按全量行测宽（此时代理未过滤、行数最多），再应用筛选，避免列宽收缩
    resizeTableColumnsToContents(m_table);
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

    const int srcRow = m_model->rowByMappingId(mappingId);
    if (srcRow < 0)
        return;
    const QModelIndex proxyIdx = m_proxy->mapFromSource(m_model->index(srcRow, 0));
    if (!proxyIdx.isValid())
        return;
    m_table->selectRow(proxyIdx.row());
    m_table->scrollTo(proxyIdx, QAbstractItemView::PositionAtCenter);
}

// ================= 下拉懒加载 =================

bool MappingManagerDialog::comboLoaded(int kind) const
{
    if (kind == CmbMaster) return m_masterLoaded;
    if (kind == CmbRcd)    return m_rcdLoaded;
    return m_scdLoaded;
}

void MappingManagerDialog::ensureComboLoaded(QComboBox *cmb, int kind)
{
    if (comboLoaded(kind))
        return;
    if (kind == CmbMaster)      m_masterLoaded = true;
    else if (kind == CmbRcd)    m_rcdLoaded = true;
    else                        m_scdLoaded = true;

    const QVariant prevId = cmb->currentData();
    cmb->blockSignals(true);
    cmb->clear();
    cmb->addItem("（未关联）", 0);
    if (kind == CmbMaster) {
        for (const auto &mp : m_masters)
            cmb->addItem(masterLabel(mp), mp.id);
    } else if (kind == CmbRcd) {
        for (const auto &r : m_rcds)
            cmb->addItem(rcdLabel(r), r.id);
    } else {
        for (const auto &s : m_scds)
            cmb->addItem(scdLabel(s), s.id);
    }
    // 重建后尽量恢复原选中项
    const int idx = cmb->findData(prevId);
    cmb->setCurrentIndex(idx >= 0 ? idx : 0);
    cmb->blockSignals(false);
}

int MappingManagerDialog::insertComboItem(QComboBox *cmb, int kind, int id)
{
    if (kind == CmbMaster) {
        for (const auto &mp : m_masters)
            if (mp.id == id) { cmb->addItem(masterLabel(mp), id); return cmb->count() - 1; }
    } else if (kind == CmbRcd) {
        for (const auto &r : m_rcds)
            if (r.id == id) { cmb->addItem(rcdLabel(r), id); return cmb->count() - 1; }
    } else {
        for (const auto &s : m_scds)
            if (s.id == id) { cmb->addItem(scdLabel(s), id); return cmb->count() - 1; }
    }
    return 0;   // 未找到则回退到"（未关联）"
}

void MappingManagerDialog::selectCombo(QComboBox *cmb, int kind, int id)
{
    if (id <= 0) {
        cmb->setCurrentIndex(0);
        return;
    }
    // 未全量加载时先按 id 预置对应项，保证回填显示正确（不触发全量加载）
    if (!comboLoaded(kind)) {
        int idx = cmb->findData(id);
        if (idx < 0)
            idx = insertComboItem(cmb, kind, id);
        cmb->setCurrentIndex(idx);
        return;
    }
    const int idx = cmb->findData(id);
    cmb->setCurrentIndex(idx >= 0 ? idx : 0);
}

void MappingManagerDialog::resetComboLazyState()
{
    m_masterLoaded = m_rcdLoaded = m_scdLoaded = false;
    for (QComboBox *cmb : {m_cmbMaster, m_cmbRcd, m_cmbScd}) {
        cmb->blockSignals(true);
        cmb->clear();
        cmb->addItem("（未关联）", 0);
        cmb->setCurrentIndex(0);
        cmb->blockSignals(false);
    }
}

// ================= 表格 =================

void MappingManagerDialog::applyFilter()
{
    m_proxy->setSearchText(m_search->text());
    m_proxy->setTypeFilter(m_typeFilter->currentIndex());
}

// ================= 编辑 =================

void MappingManagerDialog::onRowSelected()
{
    const int row = m_table->currentIndex().row();
    if (row < 0)
        return;
    const QModelIndex proxyIdx = m_proxy->index(row, 0);
    if (!proxyIdx.isValid())
        return;
    const QModelIndex srcIdx = m_proxy->mapToSource(proxyIdx);
    if (!srcIdx.isValid())
        return;

    const int mappingId = m_model->data(srcIdx, Qt::UserRole).toInt();
    m_currentMappingId = mappingId;
    if (mappingId <= 0)
        return;

    const PointMappingRecord *found = m_model->recordAt(srcIdx.row());
    if (!found)
        return;

    selectCombo(m_cmbMaster, CmbMaster, found->masterPointId);
    selectCombo(m_cmbRcd, CmbRcd, found->rcdPointId);
    selectCombo(m_cmbScd, CmbScd, found->scdPointId);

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
