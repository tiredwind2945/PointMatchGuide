#pragma once

#include <QDateTime>
#include <QDialog>
#include <QTimer>
#include <QMap>
#include <memory>

#include "iec61850/ported61850server.h"

namespace Ui { class Iec61850ServerDialog; }

/// 61850 服务端应用界面（独立版装置模拟）
///
/// 直接加载 SCD 文件运行 MMS 服务，提供点表展示、遥信变位/遥测修改值
/// （修改即触发报告上送）、连接/报告状态与事件日志。
class Iec61850ServerDialog : public QDialog
{
    Q_OBJECT
public:
    explicit Iec61850ServerDialog(QWidget *parent = nullptr);
    ~Iec61850ServerDialog() override;

private slots:
    void onChooseScd();
    void onStart();
    void onStop();
    void onServerStateChanged(Ported61850Server::ServerState state);
    void onServerEvent(const QString &event);
    void onServerError(const QString &error);
    void onRowDoubleClicked(int row, int column);
    void updateStatus();

private:
    struct PointRow {
        QString ref;         ///< DO 级引用（P6 形式）
        QString desc;
        int type = 0;        ///< PointType（由 FC 推导）
        bool yxOn = false;
        double ycValue = 0.0;
        quint8 quality = 0;  ///< 内部约定 bit5=BAD（Ported61850Server::onDataChanged 约定）
    };

    void appendEvent(const QString &event);
    void buildPointTable();
    void refreshTable();
    QString valueText(const PointRow &pt) const;

    std::unique_ptr<Ui::Iec61850ServerDialog> ui;
    Ported61850Server m_server;
    QTimer m_statusTimer;
    QDateTime m_startTime;
    QMap<QString, PointRow> m_points;   ///< ref → 行数据
};
