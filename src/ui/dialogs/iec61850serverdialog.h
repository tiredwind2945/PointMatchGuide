#pragma once

#include <QDialog>
#include <QString>
#include <QVector>
#include <memory>

#include "include/dataparsers.h"

namespace Ui { class Iec61850ServerDialog; }
class Simu61850Controller;

/// 独立 61850 装置模拟工具。
///
/// 仅负责独立工具特有的 SCD 选择并应用默认监听参数；IED 树、点表、筛选、单点/批量
/// 操作、自动模拟和协议生命周期统一由 Simu61850Controller 编排。
class Iec61850ServerDialog : public QDialog
{
    Q_OBJECT
public:
    explicit Iec61850ServerDialog(QWidget *parent = nullptr);
    ~Iec61850ServerDialog() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onChooseScd();
    void onReload();

private:
    void syncStandaloneEndpoint();
    bool parseScd(const QString &path, const QString &title, QVector<IEDInfo> *ieds);
    void applyPendingScdAndStart();

    std::unique_ptr<Ui::Iec61850ServerDialog> ui;
    std::unique_ptr<Simu61850Controller> m_controller;
    bool m_reloadPending = false;
    QString m_pendingScdPath;
    QVector<IEDInfo> m_pendingIeds;
};
