#pragma once

#include "projectdata/pointtypes.h"
#include <QDialog>
#include <QTimer>
#include <QMap>
#include <QHash>
#include <memory>

#include "integration/powercomm/communicationfacades.h"

namespace Ui { class Iec104ServerDialog; }

/// 104 服务端应用界面（模拟远动装置/子站）
///
/// 提供：启动/停止、监听参数、点表（总召应答数据源 + 自发上送）、
/// 连接/收发状态与事件日志、遥控/遥调命令接收展示。
class Iec104ServerDialog : public QDialog
{
    Q_OBJECT
public:
    explicit Iec104ServerDialog(QWidget *parent = nullptr);
    ~Iec104ServerDialog() override;

private slots:
    void onStartClicked();
    void onStopClicked();
    void onImport();
    void onImportProject();
    void onRowDoubleClicked(int row, int column);
    void applyFilter();
    void onServerStateChanged(bool running);
    void onServerEvent(const QString &event);
    void onCommandReceived(quint8 type, quint32 ioa, const QString &desc);
    void onPointUpdated(int ioa, int type, bool yxOn, float ycValue, quint8 quality);
    void onClientConnected(const QString &ip);
    void onClientDisconnected(const QString &ip);
    void updateStatus();

private:
    struct PointRow {
        int type = 0;          ///< PointType::YX / PointType::YC / PointType::YK（遥控反馈）
        bool yxOn = false;
        float ycValue = 0.0f;
        quint8 quality = 0;    ///< 104 QDS：bit7=IV=0x80 表示 BAD
        QString desc;          ///< 描述/名称（来自导入来源，可能为空）
    };

    void highlightRow(int ioa);
    /// 遍历最终点表按类型清点数量（重复点号已覆盖、非法点号已过滤），保证导入汇总与表格行一致
    static void countPointTypes(const QMap<int, PointRow> &points,
                                int &yxCnt, int &ycCnt, int &ykCnt);
    void refreshTable();
    void updateClientLabel();
    /// 将原始帧按 IEC 104 功能分类后交给通用报文控件。
    void appendFrame(const QByteArray &raw, bool sent);
    void applyPointToServer(int ioa, const PointRow &row, bool spontaneous);
    /// 按点表是否为空更新“启动”按钮可用性（无点表不可启动）
    void updateStartEnabled();
    /// 用新点表整体替换（先删除旧点，再写入新点，不触发自发上送）
    void importPoints(const QMap<int, PointRow> &newPoints, const QString &summary);

    std::unique_ptr<Ui::Iec104ServerDialog> ui;
    Iec104Server m_server;
    QTimer m_statusTimer;
    QMap<int, PointRow> m_points;
    QHash<QString, int> m_connectedIpCounts; ///< 客户端 IP → 当前连接数
    bool m_giInProgress = false; ///< 总召应答期间将数据帧统一归类为总召
};
