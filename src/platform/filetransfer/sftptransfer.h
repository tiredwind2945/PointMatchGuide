#pragma once
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QFutureWatcher>
#include <QTemporaryDir>
#include <memory>
#include <functional>

struct SftpPrepared {QString batch,error;};
struct SftpRequest {
    QString host, user, identity, remotePath, localPath;
    int port=22;
    bool upload=false;
    qint64 maxDownloadBytes=256LL*1024*1024;
    // 在后台冻结副本上执行产品校验，不跨线程捕获 QObject。
    std::function<QString(const QString&)> checkSnapshot;
};
class SftpTransfer final : public QObject
{
    Q_OBJECT
public:
    explicit SftpTransfer(QObject* parent=nullptr);
    ~SftpTransfer() override;
    static QString validate(const SftpRequest&);
    static QString quotePath(const QString&);
    static QString downloadCapacityError(qint64 size, qint64 available, qint64 limit);
    static QStringList arguments(const SftpRequest&);
    bool start(const SftpRequest&);
    void cancel();
    bool busy() const {return m_busy;}
    QString message() const {return m_message;}
signals:
    void changed();
    void finished(bool success,const QString& message);
private:
    void settle(bool,const QString&);
    bool checkDownloadCapacity();
    QFutureWatcher<SftpPrepared> m_preparation;
    QProcess m_process;
    QTimer m_timeout, m_capacityMonitor;
    std::unique_ptr<QTemporaryDir> m_staging;
    SftpRequest m_request;
    QString m_message,m_destination,m_output;
    bool m_busy=false,m_cancelled=false;
};
