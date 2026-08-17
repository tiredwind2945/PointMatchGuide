#pragma once

#include <QDialog>
#include <QTimer>
#include <QMap>
#include <memory>

#include "iec104/iec104client.h"

namespace Ui { class Iec104ClientDialog; }

/// 104 客户端应用界面（独立版主站模拟）
///
/// 复用 Iec104Client 协议核心，提供独立连接管理、Excel/RCD 点表导入、
/// 总召/对时/遥控测试、发送遥信/遥测与接收展示。
class Iec104ClientDialog : public QDialog
{
    Q_OBJECT
public:
    explicit Iec104ClientDialog(QWidget *parent = nullptr);
    ~Iec104ClientDialog() override;

private slots:
    void onConnect();
    void onDisconnect();
    void onGI();
    void onTimeSync();
    void onRemoteTest();
    void onImport();
    void onImportProject();
    void onSendYx();
    void onSendYc();
    void onRemovePoint();
    void onRowDoubleClicked(int row, int column);
    void applyFilter();
    void onClientStateChanged(Iec104Client::ConnState state);
    void onClientEvent(const QString &event);
    void onCommandFinished(quint8 type, quint32 ioa, bool ok,
                           const QString &desc, bool silent);
    void onYXReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &ts);
    void onYCReceived(quint32 ioa, float value, quint8 quality, const QDateTime &ts);
    void onGIComplete();
    void updateStatus();

private:
    struct ClientPoint {
        int type = 0;          ///< PointType::YX / PointType::YC
        QString name;          ///< 点名称（导入或接收自动补名）
        bool yxOn = false;
        float ycValue = 0.0f;
        quint8 quality = 0;    ///< 104 QDS：bit7=IV=0x80 表示 BAD
    };

    void appendEvent(const QString &event);
    void highlightRow(int ioa);
    QString valueText(const ClientPoint &pt) const;
    void refreshTable();
    void updateRow(int ioa);
    /// 按点表是否为空更新“连接”按钮可用性（无点表不可连接）
    void updateConnectEnabled();
    void importPoints(const QMap<int, ClientPoint> &points, const QString &summary);
    int selectedIoa() const;

    std::unique_ptr<Ui::Iec104ClientDialog> ui;
    Iec104Client m_client;
    QTimer m_statusTimer;
    QMap<int, ClientPoint> m_points;
};
