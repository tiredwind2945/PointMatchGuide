#pragma once

#include <QDialog>
#include <QLineEdit>
#include <QComboBox>
#include <QTextEdit>
#include <QPushButton>
#include "dbmanager.h"

class QLabel;

/// 新建/编辑工程对话框
class ProjectEditDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ProjectEditDialog(QWidget *parent = nullptr);
    explicit ProjectEditDialog(const ProjectInfo &proj, QWidget *parent = nullptr);

    ProjectInfo projectInfo() const;

    /// 获取 SCD 文件路径（供外部读取）
    QString scdFilePath() const { return m_scdPath; }

private slots:
    void onAccept();
    void onBrowseSCD();

private:
    void initUI();
    void fillFromScd(const QString &scdPath);

    QLineEdit  *m_editName       = nullptr;
    QLineEdit  *m_editStation    = nullptr;
    QComboBox  *m_cmbVoltage     = nullptr;
    QLineEdit  *m_editManufacturer = nullptr;
    QTextEdit  *m_editDesc       = nullptr;
    QLineEdit  *m_scdPathEdit    = nullptr;
    QPushButton *m_btnBrowseSCD  = nullptr;
    QLabel     *m_scdStatusLabel = nullptr;
    ProjectInfo m_origProj;         // 编辑模式下的原始工程数据（用于保留对话框未显示的字段）

    int m_editId = 0;   // 0 = 新建, >0 = 编辑
    QString m_scdPath;  // 选择的 SCD 文件路径
};
