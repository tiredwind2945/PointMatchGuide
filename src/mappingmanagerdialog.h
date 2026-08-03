#pragma once

#include <QDialog>
#include <QVector>
#include "dbtypes.h"

class QTableWidget;
class QComboBox;
class QLineEdit;
class QPushButton;

/// 点映射人工修正对话框
///
/// 展示当前工程的 point_mapping 全表，支持：
///   选中行回填 → 修改主站/RCD/SCD 关联、状态、备注后应用；
///   新建映射、删除映射、按类型/关键字筛选。
class MappingManagerDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MappingManagerDialog(QWidget *parent = nullptr);

    /// 定位并选中指定映射（用于一致性校验双击联动）；未找到时保持当前视图
    void locateMapping(int mappingId);

private slots:
    void refresh();        // 重新加载映射与点表
    void applyFilter();    // 按类型/关键字重建表格
    void onRowSelected();  // 选中映射行 → 回填编辑区
    void onApply();        // 保存当前编辑（关联/状态/备注）
    void onCreate();       // 用当前编辑区选择新建映射（MANUAL）
    void onDelete();       // 删除选中映射

private:
    void buildUi();
    void fillPointCombos();
    int comboId(QComboBox *cmb) const;

    QTableWidget *m_table = nullptr;
    QLineEdit *m_search = nullptr;
    QComboBox *m_typeFilter = nullptr;
    QComboBox *m_cmbMaster = nullptr;
    QComboBox *m_cmbRcd = nullptr;
    QComboBox *m_cmbScd = nullptr;
    QComboBox *m_cmbStatus = nullptr;
    QLineEdit *m_notes = nullptr;
    QPushButton *m_btnApply = nullptr;
    QPushButton *m_btnCreate = nullptr;
    QPushButton *m_btnDelete = nullptr;
    QPushButton *m_btnRefresh = nullptr;

    QVector<PointMappingRecord> m_mappings;
    QVector<MasterPointRecord> m_masters;
    QVector<RcdPointRecord> m_rcds;
    QVector<ScdPointRecord> m_scds;
    int m_currentMappingId = -1;
};
