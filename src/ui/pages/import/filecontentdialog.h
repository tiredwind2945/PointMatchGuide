#pragma once

#include <QDialog>
#include <QVector>
#include <QVariantMap>
#include <memory>
#include <QMap>
#include <QFutureWatcher>

#include "ui_filecontentdialog.h"

// 注意：这些类型在 pointdatarecords.h 中以 struct 定义，前向声明必须用 struct，
// 否则 MSVC 会按 class 编名导致跨 TU 链接失败（GCC/Clang 不区分）
struct ScdPointRecord;
struct RcdPointRecord;
struct MasterPointRecord;
struct CimeRecord;

/// 查看模式：SCD / RCD / 主站点表 / CIME
enum class FileContentMode { Scd, Rcd, Master, Cime };

/// 文件解析内容查看弹窗（数据导入页"查看"按钮）
///
/// 直接展示数据库中已解析的结果，而不是外部打开原始文件：
/// SCD → IED 列表 + 当前 IED 点表；RCD → 四遥点表；
/// 主站点表 → 点位/IOA/变比；CIME → 一次模型记录。
class FileContentDialog : public QDialog
{
    Q_OBJECT
public:
    explicit FileContentDialog(FileContentMode mode, QWidget *parent = nullptr,
                               const QString &filePath = QString());
    ~FileContentDialog() override;

private slots:
    void onIedRowSelected(int row);
    void onFilterChanged();
    void onExport();
    void updateRcdDetails();

private:
    void loadScd();
    void loadRcd();
    void loadMaster();
    void loadCime();
    void fillScdIeds();
    void fillScdPoints(const QString &iedName);
    void setSummary(const QString &text);
    void updateSummary();
    void restoreViewSettings();
    void saveViewSettings();
    QString settingsGroup() const;
    static QString typeName(int type);
    static void setupTable(QTableWidget *table, const QStringList &headers);

    FileContentMode m_mode;
    QString m_filePath;
    QString m_currentIed;
    QMap<QString, QString> m_mergedExpressions;
    QString m_formulaStatus;
    QFutureWatcher<QPair<QMap<QString, QString>, QString>> m_formulaWatcher;

    /// 由 .ui 生成的界面成员（结构/布局见 ui/pages/import/filecontentdialog.ui）
    std::unique_ptr<Ui::FileContentDialog> ui;

    QVector<QVariantMap> m_iedRows;      // SCD: IED 列表
    QVector<ScdPointRecord> m_scdPoints; // SCD: 全部点
    QVector<RcdPointRecord> m_rcdPoints; // RCD: 全部点
    QVector<MasterPointRecord> m_masterPoints;
    QVector<CimeRecord> m_cimeRecords;
};
