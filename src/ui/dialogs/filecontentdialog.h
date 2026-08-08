#pragma once

#include <QDialog>
#include <QVector>
#include <QVariantMap>

class QTableWidget;
class QLabel;
class QComboBox;
class QLineEdit;
class QSplitter;
// 注意：这些类型在 dbtypes.h 中以 struct 定义，前向声明必须用 struct，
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
    explicit FileContentDialog(FileContentMode mode, QWidget *parent = nullptr);

private slots:
    void onIedRowSelected(int row);
    void onFilterChanged();
    void onExport();

private:
    void loadScd();
    void loadRcd();
    void loadMaster();
    void loadCime();
    void fillScdIeds();
    void fillScdPoints(const QString &iedName);
    void setSummary(const QString &text);
    static QString typeName(int type);
    static int typeIndex(const QString &typeNameText);
    static void setupTable(QTableWidget *table, const QStringList &headers);

    FileContentMode m_mode;
    QSplitter *m_splitter = nullptr;   // 仅 SCD 模式使用
    QTableWidget *m_iedTable = nullptr;
    QTableWidget *m_table = nullptr;
    QLabel *m_summary = nullptr;
    QComboBox *m_typeFilter = nullptr;
    QLineEdit *m_search = nullptr;

    QVector<QVariantMap> m_iedRows;      // SCD: IED 列表
    QVector<ScdPointRecord> m_scdPoints; // SCD: 全部点
    QVector<RcdPointRecord> m_rcdPoints; // RCD: 全部点
    QVector<MasterPointRecord> m_masterPoints;
    QVector<CimeRecord> m_cimeRecords;
};
