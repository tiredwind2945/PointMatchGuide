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
    /// 对点模式标识（ProjectMode::kStation / kMasterSim / kFormal）
    QString mode() const;

    /// 以编辑模式打开：标题改为“编辑工程”，禁用 SCD 区，预填工程信息
    void setEditMode(const QString &name, const QString &station,
                     const QString &voltage, const QString &desc, const QString &modeKey);

private slots:
    void onAccept();
    void onBrowseSCD();

private:
    void fillFromScd(const QString &scdPath);

    QString m_scdPath;
    std::unique_ptr<Ui::ProjectEditDialog> ui;
};
