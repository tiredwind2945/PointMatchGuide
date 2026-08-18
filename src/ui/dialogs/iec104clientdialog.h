#pragma once

#include <QDialog>
#include <QTimer>
#include <QMap>
#include <memory>

#include "iec104/iec104client.h"

class QComboBox;

namespace Ui { class Iec104ClientDialog; }

/// 104 客户端应用界面（独立版主站模拟）
///
/// 复用 Iec104Client 协议核心，提供独立连接管理、Excel/RCD 点表导入、
/// 总召/对时/测试帧/链路复位、遥控/遥调预置-执行-撤销、接收展示。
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
    void onTestFrame();
    void onLinkReset();
    void onImport();
    void onImportProject();
    void onYkPreset();
    void onYkExec();
    void onYkCancel();
    void onYtPreset();
    void onYtExec();
    void onYtCancel();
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
        int type = 0;          ///< PointType::YX / PointType::YC / PointType::YK / PointType::YT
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
    /// 按点表是否为空更新"连接"按钮可用性（无点表不可连接）
    void updateConnectEnabled();
    void importPoints(const QMap<int, ClientPoint> &points, const QString &summary);
    int selectedIoa() const;

    /// 按 m_points 重新填充遥控/遥调 IOA 下拉（工程点表保留 YK/YT 类型）
    void reloadControlPointCombos();

    /// 从可编辑 combo 读取 IOA（优先 itemData，否则文本直接转换）
    /// \param fromCombo  输出：是否来自 combo 选中项（非手输）
    /// \return IOA，解析失败返回 0
    int readIoaFromCombo(QComboBox *combo, bool *fromCombo = nullptr) const;

    /// 勾选 +0x6000 偏移时，若 IOA 来自手输且 <0x6000，弹窗二次确认
    /// \return true 用户确认继续；false 取消
    bool confirmOffsetIfNeeded(int ioa, bool fromCombo, const QString &kind);

    std::unique_ptr<Ui::Iec104ClientDialog> ui;
    Iec104Client m_client;
    QTimer m_statusTimer;
    QMap<int, ClientPoint> m_points;

    // 遥控/遥调命令上下文
    int m_pendingYkIoa = -1;    ///< 已预置确认的遥控 IOA（允许执行）
    bool m_pendingYkClose = false; ///< 预置确认的遥控目标值（false=分，true=合）
    int m_pendingYtIoa = -1;    ///< 已预置确认的遥调 IOA（允许执行）
    float m_pendingYtValue = 0.0f; ///< 预置时记录的遥调设定值（执行阶段复用）
    bool m_lastCmdYkClose = false; ///< 最近一次遥控预置的目标值
    float m_lastCmdYtValue = 0.0f; ///< 最近一次遥调预置的目标值
    quint32 m_lastCmdIoa = 0;   ///< 最近一次 UI 命令的 IOA（用于确认回调匹配）
    bool m_lastCmdIsYt = false; ///< 最近一次 UI 命令是否为遥调
    bool m_lastCmdIsPreset = false; ///< 最近一次 UI 命令是否为预置（否则为执行）
    bool m_lastCmdIsCancel = false; ///< 最近一次 UI 命令是否为撤销
};
