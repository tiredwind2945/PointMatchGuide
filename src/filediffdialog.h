#pragma once

#include <QDialog>
#include <QMap>
#include <QVector>

class QComboBox;
class QLineEdit;
class QLabel;
class QTableWidget;

/// SCD / RCD 文件版本对比弹窗
///
/// 直接解析两个文件（复用 ScdParser / RcdParser），按 点号(RCD) / Reference(SCD)
/// 做键级差异：新增 / 删除 / 修改（修改逐字段高亮）。支持从工程版本记录快速选择。
class FileDiffDialog : public QDialog
{
    Q_OBJECT
public:
    explicit FileDiffDialog(QWidget *parent = nullptr);

private slots:
    void onModeChanged(int index);
    void onBrowse(int which);
    void onVersionPicked(int which, int versionIndex);
    void onCompare();
    void onExport();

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

    QComboBox *m_mode;
    QComboBox *m_version1;
    QComboBox *m_version2;
    QLineEdit *m_path1;
    QLineEdit *m_path2;
    QLabel *m_summary;
    QTableWidget *m_table;
};
