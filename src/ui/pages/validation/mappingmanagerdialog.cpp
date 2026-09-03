#include "projectdata/pointtypes.h"
#include "mappingmanagerdialog.h"

#include "store/facade/dbmanager.h"
#include "ui/helpers/simuuihelper.h"
#include "ui/models/mappingmodel.h"
#include "ui/models/mappingfilterproxy.h"
#include "ui/widgets/filterheaderview.h"

#include <QTableView>
#include <QHeaderView>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QMessageBox>
#include <QAbstractItemView>
#include <QEvent>
#include <QTimer>
#include <functional>

namespace {

QString masterLabel(const MasterPointRecord &mp)
{
    return QString("%1  %2（%3）").arg(mp.masterPointNo).arg(mp.name).arg(pointTypeName(mp.pointType));
}

QString rcdLabel(const RcdPointRecord &r)
{
    return QString("%1  %2（%3）").arg(r.pointNo).arg(r.description).arg(pointTypeName(r.pointType));
}

QString scdLabel(const ScdPointRecord &s)
{
    return QString("%1  %2（%3）").arg(s.iedName).arg(s.reference).arg(pointTypeName(s.pointType));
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
    , ui(new Ui::MappingManagerDialog)
{
    ui->setupUi(this);
    // QDialog 默认窗口标志（Qt::Dialog）在 X11 下不可缩放且无最大化按钮，
    // 改为独立窗口标志以支持拖拽缩放与最大化
    setWindowFlags(Qt::Window);

    // 模型/视图分离：表格只渲染可见行，过滤交给代理模型，避免全量重建
    m_model = new MappingModel(this);
    m_proxy = new MappingFilterProxy(this);
    m_proxy->setSourceModel(m_model);

    // 表格交互配置：QHeaderView 等设置无法在 .ui 中表达，保留在代码中
    ui->table->setModel(m_proxy);
    ui->table->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table->setSelectionMode(QAbstractItemView::SingleSelection);
    ui->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table->setAlternatingRowColors(true);
    ui->table->verticalHeader()->setVisible(false);
    // 表头过滤行：先替换表头，再在其上应用列宽策略；
    // 逐列输入即时过滤，与顶部搜索/类型下拉叠加生效
    auto *filterHeader = new FilterHeaderView(Qt::Horizontal, ui->table);
    ui->table->setHorizontalHeader(filterHeader);
    connect(filterHeader, &FilterHeaderView::filterTextChanged,
            m_proxy, &ColumnFilterProxyModel::setColumnFilter);
    // 点击表头排序：由代理基类的数值感知 lessThan 完成，升序/降序切换
    ui->table->setSortingEnabled(true);
    ui->table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->table->horizontalHeader()->setStretchLastSection(true);
    ui->table->horizontalHeader()->setHighlightSections(false);

    connect(ui->search, &QLineEdit::textChanged, this, &MappingManagerDialog::applyFilter);
    connect(ui->typeFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MappingManagerDialog::applyFilter);
    connect(ui->table, &QTableView::clicked, this,
            [this](const QModelIndex &) { onRowSelected(); });
    connect(ui->btnApply, &QPushButton::clicked, this, &MappingManagerDialog::onApply);
    connect(ui->btnCreate, &QPushButton::clicked, this, &MappingManagerDialog::onCreate);
    connect(ui->btnDelete, &QPushButton::clicked, this, &MappingManagerDialog::onDelete);
    connect(ui->btnRefresh, &QPushButton::clicked, this, &MappingManagerDialog::refresh);
    // 映射行由 RCD 导入自动创建，一条 RCD 只能有一条核心行；禁止手工新增平行记录。
    ui->btnCreate->hide();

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
    installPopupWatcher(ui->cmbMaster, CmbMaster);
    installPopupWatcher(ui->cmbRcd, CmbRcd);
    installPopupWatcher(ui->cmbScd, CmbScd);

    refresh();
}

MappingManagerDialog::~MappingManagerDialog()
{
    // 显式断开 model → proxy → view 的引用链：
    // 三者均为本对话框的子对象，QObject 按创建顺序析构（model/proxy 先于 view），
    // 若不先断开，view/proxy 将持有悬空模型指针导致关闭窗口时崩溃。
    if (ui->table)
        ui->table->setModel(nullptr);
    if (m_proxy)
        m_proxy->setSourceModel(nullptr);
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
    resizeTableColumnsToContents(ui->table);
    applyFilter();
}

void MappingManagerDialog::locateMapping(int mappingId)
{
    if (mappingId <= 0)
        return;
    // 清除筛选，保证目标行可见
    ui->search->clear();
    ui->typeFilter->setCurrentIndex(0);
    applyFilter();

    const int srcRow = m_model->rowByMappingId(mappingId);
    if (srcRow < 0)
        return;
    const QModelIndex proxyIdx = m_proxy->mapFromSource(m_model->index(srcRow, 0));
    if (!proxyIdx.isValid())
        return;
    ui->table->selectRow(proxyIdx.row());
    ui->table->scrollTo(proxyIdx, QAbstractItemView::PositionAtCenter);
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
    for (QComboBox *cmb : {ui->cmbMaster, ui->cmbRcd, ui->cmbScd}) {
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
    m_proxy->setSearchText(ui->search->text());
    m_proxy->setTypeFilter(ui->typeFilter->currentIndex());
}

// ================= 编辑 =================

void MappingManagerDialog::onRowSelected()
{
    const int row = ui->table->currentIndex().row();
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

    selectCombo(ui->cmbMaster, CmbMaster, found->masterPointId);
    selectCombo(ui->cmbRcd, CmbRcd, found->rcdPointId);
    selectCombo(ui->cmbScd, CmbScd, found->scdPointId);

    const int si = ui->cmbStatus->findText(found->mappingStatus);
    ui->cmbStatus->setCurrentIndex(si >= 0 ? si : 0);
    ui->notes->setText(found->notes);
}

void MappingManagerDialog::onApply()
{
    if (m_currentMappingId <= 0) {
        QMessageBox::information(this, "映射管理", "请先在表格中选择一条映射。");
        return;
    }

    const int rcdId = comboId(ui->cmbRcd);
    if (rcdId <= 0) {
        QMessageBox::information(this, "映射管理", "RCD 是映射核心，不能解除 RCD 关联。");
        return;
    }

    auto &db = DBManager::instance();
    bool ok = db.updateMappingLinks(m_currentMappingId,
                                    comboId(ui->cmbScd), rcdId, comboId(ui->cmbMaster));
    ok = db.updateMappingStatus(m_currentMappingId, ui->cmbStatus->currentText()) && ok;
    ok = db.updateMappingNotes(m_currentMappingId, ui->notes->text().trimmed()) && ok;

    // 即使后续字段写入失败，关联可能已经修改，仍使旧快照失效。
    emit mappingsChanged();

    if (!ok)
        QMessageBox::warning(this, "映射管理", "保存失败，请查看日志。");
    refresh();
}

void MappingManagerDialog::onCreate()
{
    const int scdId = comboId(ui->cmbScd);
    const int rcdId = comboId(ui->cmbRcd);
    const int masterId = comboId(ui->cmbMaster);
    if (rcdId <= 0) {
        QMessageBox::information(this, "新建映射", "RCD 是映射核心，请先选择 RCD 点。");
        return;
    }

    const int id = DBManager::instance().savePointMapping(
        DBManager::instance().currentProjectId(), scdId, rcdId, masterId, 0, 0.0, "MANUAL");
    if (id > 0) {
        emit mappingsChanged();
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
    const int rcdId = comboId(ui->cmbRcd);
    if (rcdId <= 0) {
        QMessageBox::warning(this, "重置映射", "当前记录没有 RCD 核心点，无法重置。");
        return;
    }
    if (QMessageBox::question(this, "重置映射",
            "确定清除当前 RCD 点的 SCD、主站关联并恢复为未映射吗？",
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    auto &db = DBManager::instance();
    bool ok = db.updateMappingLinks(m_currentMappingId, 0, rcdId, 0);
    ok = db.updateMappingStatus(m_currentMappingId, QStringLiteral("UNMAPPED")) && ok;
    ok = db.updateMappingNotes(m_currentMappingId, QString()) && ok;
    ok = db.setMappingManualConfirmed(m_currentMappingId, false, QString()) && ok;
    emit mappingsChanged();
    if (ok)
        refresh();
    else
        QMessageBox::warning(this, "重置映射", "重置失败，请查看日志。");
}

int MappingManagerDialog::comboId(QComboBox *cmb) const
{
    return cmb->currentData().toInt();
}
