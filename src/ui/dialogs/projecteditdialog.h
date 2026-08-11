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

private slots:
    void onAccept();
    void onBrowseSCD();

private:
    void fillFromScd(const QString &scdPath);

    QString m_scdPath;
    std::unique_ptr<Ui::ProjectEditDialog> ui;
};
