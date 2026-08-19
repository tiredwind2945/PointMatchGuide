#pragma once

#include <QDialog>
#include <QMap>
#include <memory>

#include "iec61850/iec61850client.h"

namespace Ui { class Iec61850ClientDialog; }

/// 61850 客户端应用界面（独立版 MMS 客户端）
///
/// 连接 MMS 服务端（如独立 61850 服务端/装置模拟），提供域与变量浏览、
/// 读取选中变量、写入布尔/浮点/整数（遥控/遥调）、事件日志。
class Iec61850ClientDialog : public QDialog
{
    Q_OBJECT
public:
    explicit Iec61850ClientDialog(QWidget *parent = nullptr);
    ~Iec61850ClientDialog() override;

private slots:
    void onConnect();
    void onDisconnect();
    void onListDomains();
    void onListVars();
    void onReadSelected();
    void onWriteSelected();
    void onClientStateChanged(Iec61850Client::State state);
    void onClientEvent(const QString &event);
    void onNameListReceived(const QString &domain, const QStringList &names, bool complete);
    void onValueRead(const QString &domain, const QString &item, bool ok,
                     const QVariant &value, const QString &error);
    void onWriteFinished(const QString &domain, const QString &item, bool ok,
                         const QString &error);
    void onDomainChanged(const QString &domain);

private:
    void appendEvent(const QString &event);
    void refreshTable();
    QString selectedVariable() const;
    void setOperationPending(bool pending);

    std::unique_ptr<Ui::Iec61850ClientDialog> ui;
    Iec61850Client m_client;
    QMap<QString, QVariant> m_values;   ///< 变量名 → 最近读取值
    QString m_variableDomain;           ///< 当前变量表所属域
    bool m_operationPending = false;
};
