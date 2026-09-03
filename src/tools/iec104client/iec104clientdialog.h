#pragma once

#include "projectdata/pointtypes.h"
#include <QDialog>
#include <QTimer>
#include <QMap>
#include <QHash>
#include <QDateTime>
#include <memory>

#include "simulation/core/simu104commandpolicy.h"
#include "integration/powercomm/communicationfacades.h"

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
                           const QString &desc, bool sequenced);
    void onYXReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &ts);
    void onYCReceived(quint32 ioa, float value, quint8 quality, const QDateTime &ts);
    void onGIComplete();
    void updateStatus();

private:
    struct ClientPoint {
        int type = 0;          ///< PointType::YX / PointType::YC / PointType::YK / PointType::YT
        int ioa = 0;           ///< 该类型内的 RCD/点表 IOA
        QString name;          ///< 点名称（导入或接收自动补名）
        bool yxOn = false;
        float ycValue = 0.0f;
        quint8 quality = 0;    ///< 104 QDS：bit7=IV=0x80 表示 BAD
        QDateTime updatedAt;   ///< 最近一次收到该点数据的本地时间
    };

    void appendEvent(const QString &event);
    /// 追加一条原始 IEC 104 帧，方向由 sent 指示。
    void appendFrame(const QByteArray &raw, bool sent);
    void highlightRow(int ioa, int type);
    QString valueText(const ClientPoint &pt) const;
    void refreshTable();
    /// 填充一行点表的全部单元格（仅写内容，不负责插入行）。
    void fillPointRowItems(int row, const ClientPoint &pt);
    /// 接收数据的统一点表维护：已有点原位更新；未知点补建——
    /// 总召期间仅登记并置脏标记，其余时刻增量插行。
    void addReceivedPoint(ClientPoint pt);
    /// 判断指定行是否满足当前类型筛选与搜索关键字。
    bool rowPassesFilter(int row) const;
    void updateRow(int ioa, int type);
    /// 按点表是否为空更新"连接"按钮可用性（无点表不可连接）
    void updateConnectEnabled();
    /// 总召结束后统一重建累积的新点行（配合 m_pendingTableRebuild）。
    void flushPendingTableRebuild();
    using ClientPointMap = QMap<quint64, ClientPoint>;
    static quint64 pointKey(int type, int ioa);
    void importPoints(const ClientPointMap &points, const QString &summary);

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
    ClientPointMap m_points;
    QHash<quint64, int> m_rowByPoint; ///< 点类型+IOA 到表格行的快速索引
    bool m_giInProgress = false; ///< 总召期间抑制逐点事件和选中滚动
    bool m_pendingTableRebuild = false; ///< 总召期间有新增点待统一重建表格

    // 遥控/遥调命令上下文
    int m_pendingYkIoa = -1;    ///< 已预置确认的遥控 IOA（允许执行）
    bool m_pendingYkClose = false; ///< 预置确认的遥控目标值（false=分，true=合）
    int m_pendingYtIoa = -1;    ///< 已预置确认的遥调 IOA（允许执行）
    float m_pendingYtValue = 0.0f; ///< 预置时记录的遥调设定值（执行阶段复用）
    bool m_lastCmdYkClose = false; ///< 最近一次遥控预置的目标值
    float m_lastCmdYtValue = 0.0f; ///< 最近一次遥调预置的目标值
    /// 最近一次 UI 单步命令的在途上下文（完成回调按此归属匹配）
    Simu104CommandContext m_cmdCtx;
};
