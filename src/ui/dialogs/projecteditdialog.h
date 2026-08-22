#pragma once

#include <QDialog>
#include <memory>
#include "ui_projecteditdialog.h"

class ProjectEditDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ProjectEditDialog(QWidget *parent = nullptr);

    QString projectName() const;
    QString stationName() const;
    QString voltageLevel() const;
    QString description() const;
    QString scdFilePath() const { return m_scdPath; }
    /// 对点模式标识（ProjectMode::kStationRemoteCheck / kMasterStationSimulation / kMasterStationPointMatch）
    QString mode() const;

    /// 新建工程时应用前置对话框选择的模式；模式在本窗口中仅展示，不能再次修改。
    /// 模拟主站模式使用现场真实装置数据，因此不提供 SCD 导入入口。
    void setCreationMode(const QString &modeKey);

    /// 以编辑模式打开：标题改为“编辑工程”，禁用 SCD 区，预填工程信息
    void setEditMode(const QString &name, const QString &station,
                     const QString &voltage, const QString &desc, const QString &modeKey);

private slots:
    void onAccept();
    void onBrowseSCD();

private:
    void fillFromScd(const QString &scdPath);
    void setScdImportVisible(bool visible);

    QString m_scdPath;
    std::unique_ptr<Ui::ProjectEditDialog> ui;
};
