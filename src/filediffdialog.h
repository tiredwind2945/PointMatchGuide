#pragma once

#include <QDialog>
#include <QMap>
#include <QVector>

class QComboBox;
class QLineEdit;
class QLabel;
class QTableWidget;
class QTabWidget;
class QCheckBox;

/// SCD / RCD 文件版本对比弹窗
///
/// 直接解析两个文件（复用 ScdParser / RcdParser），按 点号(RCD) / Reference(SCD)
/// 做键级差异：新增 / 删除 / 修改（修改逐字段高亮）。支持从工程版本记录快速选择。
class FileDiffDialog : public QDialog
{
    Q_OBJECT
public:
    explicit FileDiffDialog(QWidget *parent = nullptr);

    /// 关闭前复位输入法（见实现注释：百度/搜狗等中文输入法在窗口销毁时
    /// 若仍持有输入上下文会崩溃并把进程带崩）
    void done(int result) override;

private slots:
    void onModeChanged(int index);
    void onBrowse(int which);
    void onVersionPicked(int which, int versionIndex);
    void onCompare();
    void onExport();
    void onFetchRemoteRcd();
    void onDiffTableRowClicked(int row, int column);
    void onSideTableRowClicked(int row, int column);
    void onDiffOnlyToggled(bool checked);

private:
    /// 单个文件解析后的键值记录（key → 字段表）
    using RecordMap = QMap<QString, QMap<QString, QString>>;

    struct DiffRow {
        QString diffType;   // 新增 / 删除 / 修改
        QString key;        // 点号 / Reference / IED名
        QString kind;       // 遥信 / 遥测 / IED
        QString field;      // 修改的字段名（新增/删除为空）
        QString oldVal;
        QString newVal;
    };

    bool collectScd(const QString &path, RecordMap *map, QString *err) const;
    bool collectRcd(const QString &path, RecordMap *map, QString *err) const;
    void computeDiff(const RecordMap &oldMap, const RecordMap &newMap,
                     QVector<DiffRow> *rows) const;
    void refreshVersionCombo(QComboBox *combo, int fileType);
    static QString recordSummary(const QMap<QString, QString> &fields);
    void rebuildTables();
    void fillDiffList();
    void fillSideBySide();
    void applySideFilter();
    void showDetailFor(const QString &key);

    /// 远端 RCD 下载参数（FTP）
    struct FtpSettings {
        QString host;
        quint16 port = 21;
        QString user;
        QString password;
        QString remotePath;
    };
    bool askFtpSettings(FtpSettings *out) const;
    bool downloadViaFtp(const FtpSettings &ftp, const QString &destPath,
                        QString *err) const;

    QComboBox *m_mode;
    QComboBox *m_version1;
    QComboBox *m_version2;
    QLineEdit *m_path1;
    QLineEdit *m_path2;
    QLabel *m_summary;
    QTableWidget *m_table;
    QTabWidget *m_tabs;
    QTableWidget *m_sideTable;      // 并排对齐视图（少/多行自动补齐）
    QTableWidget *m_detailTable;    // 选中差异行的新旧明细
    QCheckBox *m_diffOnly;          // 并排视图"仅显示差异"
    RecordMap m_oldMap;
    RecordMap m_newMap;
    QVector<DiffRow> m_rows;
};
