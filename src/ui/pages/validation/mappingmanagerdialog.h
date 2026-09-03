#pragma once

#include <QDialog>
#include <QVector>
#include <memory>
#include "store/pointdata/pointdatarecords.h"
#include "ui_mappingmanagerdialog.h"

class MappingModel;
class MappingFilterProxy;

/// 点映射人工修正对话框
///
/// 展示当前工程的 point_mapping 全表，支持：
///   选中行回填 → 修改主站/RCD/SCD 关联、状态、备注后应用；
///   新建映射、删除映射、按类型/关键字筛选。
///
/// 性能优化（相对旧 QTableWidget 逐行重建）：
///   1. 表格改为 模型/视图 分离（MappingModel + MappingFilterProxy），
///      视图只渲染可见行，过滤由代理完成，打开/筛选不再全量构建；
///   2. 主站/RCD/SCD 三个大下拉改为首次展开懒加载，避免每次打开全量填充。
class MappingManagerDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MappingManagerDialog(QWidget *parent = nullptr);
    ~MappingManagerDialog() override;

    /// 定位并选中指定映射（用于一致性校验双击联动）；未找到时保持当前视图
    void locateMapping(int mappingId);

signals:
    /// 实际写入后通知使用映射快照的页面撤销旧结论。
    void mappingsChanged();

private slots:
    void refresh();        // 重新加载映射与点表
    void applyFilter();    // 按类型/关键字过滤（代理模型）
    void onRowSelected();  // 选中映射行 → 回填编辑区
    void onApply();        // 保存当前编辑（关联/状态/备注）
    void onCreate();       // 用当前编辑区选择新建映射（MANUAL）
    void onDelete();       // 删除选中映射

private:
    enum ComboKind { CmbMaster = 0, CmbRcd, CmbScd };

    int comboId(QComboBox *cmb) const;

    // ---- 下拉懒加载 ----
    bool comboLoaded(int kind) const;
    void ensureComboLoaded(QComboBox *cmb, int kind);
    int insertComboItem(QComboBox *cmb, int kind, int id);
    void selectCombo(QComboBox *cmb, int kind, int id);
    void resetComboLazyState();

    MappingModel *m_model = nullptr;
    MappingFilterProxy *m_proxy = nullptr;

    QVector<PointMappingRecord> m_mappings;
    QVector<MasterPointRecord> m_masters;
    QVector<RcdPointRecord> m_rcds;
    QVector<ScdPointRecord> m_scds;
    int m_currentMappingId = -1;

    // 下拉懒加载状态（false = 仅"（未关联）"基态，首次弹出才全量填充）
    bool m_masterLoaded = false;
    bool m_rcdLoaded = false;
    bool m_scdLoaded = false;

    std::unique_ptr<Ui::MappingManagerDialog> ui;
};
