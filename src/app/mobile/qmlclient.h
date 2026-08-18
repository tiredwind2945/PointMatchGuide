#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QAbstractListModel>
#include <QDateTime>
#include <QList>
#include <QVariantMap>

class Iec104Client;

/// QML 可见的 104 数据点条目（遥信/遥测统一用 ListModel 展示）
struct QmlPoint {
    quint32 ioa = 0;
    QString type;        // "YX" / "YC"
    QVariant value;      // bool (YX) 或 float (YC)
    quint8 quality = 0;
    QDateTime timestamp;
    bool operator==(quint32 otherIoa) const { return ioa == otherIoa; }
};

/// 遥信遥测数据模型（供 QML ListView / TableView 绑定）
class PointListModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Roles {
        IoaRole = Qt::UserRole + 1,
        TypeRole,
        ValueRole,
        QualityRole,
        TimestampRole
    };

    explicit PointListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return m_points.size(); }

    /// 更新或追加一个点值
    void upsertPoint(quint32 ioa, const QString &type,
                     const QVariant &value, quint8 quality,
                     const QDateTime &ts);
    Q_INVOKABLE void clear();

signals:
    void countChanged();

private:
    QList<QmlPoint> m_points;
};

/// Iec104Client 的 QML 桥接类
///
/// 将 Iec104Client 的连接管理、命令发送、数据接收封装为
/// Q_PROPERTY / Q_INVOKABLE，供 QML 直接绑定。
class QmlIec104Client : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    // 连接配置
    Q_PROPERTY(QString remoteIp READ remoteIp WRITE setRemoteIp NOTIFY remoteIpChanged)
    Q_PROPERTY(int remotePort READ remotePort WRITE setRemotePort NOTIFY remotePortChanged)
    Q_PROPERTY(quint16 asduAddr READ asduAddr WRITE setAsduAddr NOTIFY asduAddrChanged)
    Q_PROPERTY(int commandFormat READ commandFormat WRITE setCommandFormat NOTIFY commandFormatChanged)

    // 连接状态
    Q_PROPERTY(int state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool connected READ isConnected NOTIFY stateChanged)
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)

    // 统计
    Q_PROPERTY(quint32 txCount READ txCount NOTIFY statsChanged)
    Q_PROPERTY(quint32 rxCount READ rxCount NOTIFY statsChanged)
    Q_PROPERTY(qint64 onlineSeconds READ onlineSeconds NOTIFY statsChanged)

    // 命令状态
    Q_PROPERTY(bool commandBusy READ isCommandBusy NOTIFY commandBusyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

    // 数据模型
    Q_PROPERTY(PointListModel* yxModel READ yxModel CONSTANT)
    Q_PROPERTY(PointListModel* ycModel READ ycModel CONSTANT)

public:
    explicit QmlIec104Client(QObject *parent = nullptr);

    // Property getters
    QString remoteIp() const { return m_remoteIp; }
    int remotePort() const { return m_remotePort; }
    quint16 asduAddr() const;
    int commandFormat() const { return m_cmdFormat; }
    int state() const;
    bool isConnected() const;
    QString stateText() const;
    quint32 txCount() const;
    quint32 rxCount() const;
    qint64 onlineSeconds() const;
    bool isCommandBusy() const;
    QString lastError() const;
    PointListModel* yxModel() { return &m_yxModel; }
    PointListModel* ycModel() { return &m_ycModel; }

    // Property setters
    void setRemoteIp(const QString &ip);
    void setRemotePort(int port);
    void setAsduAddr(quint16 asdu);
    void setCommandFormat(int format);

    // QML 可调用的操作
    Q_INVOKABLE void connectTo();
    Q_INVOKABLE void disconnect();
    Q_INVOKABLE void sendGeneralInterrogation();
    Q_INVOKABLE void sendClockSync();
    Q_INVOKABLE void sendTestFrame();

    /// 遥控选择→执行（自动串联）
    Q_INVOKABLE void sendRemoteControl(quint32 ioa, bool close);
    /// 遥调选择→执行（自动串联）
    Q_INVOKABLE void sendSetpoint(quint32 ioa, float value);

signals:
    void remoteIpChanged();
    void remotePortChanged();
    void asduAddrChanged();
    void commandFormatChanged();
    void stateChanged();
    void statsChanged();
    void commandBusyChanged();
    void lastErrorChanged();

    /// 供 QML 接收的事件信号
    void eventOccurred(const QString &event);
    void commandResult(quint8 type, quint32 ioa, bool ok, const QString &desc);

private slots:
    void onStateChanged(int state);
    void onYxDataReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &ts);
    void onYcDataReceived(quint32 ioa, float value, quint8 quality, const QDateTime &ts);
    void onCommandFinished(quint8 type, quint32 ioa, bool ok, const QString &desc, bool silent);
    void onEventOccurred(const QString &event);

private:
    Iec104Client *m_client = nullptr;
    PointListModel m_yxModel;
    PointListModel m_ycModel;

    QString m_remoteIp;
    int m_remotePort = 2404;
    int m_cmdFormat = 0;
};
