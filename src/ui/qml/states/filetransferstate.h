#pragma once
#include "platform/filetransfer/sftptransfer.h"
#include <QUrl>
class ImportPageState;
class FileTransferState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canTransfer READ canTransfer NOTIFY changed)
    Q_PROPERTY(QString unavailableReason READ unavailableReason NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit FileTransferState(ImportPageState*);
    bool busy() const {return m_transfer.busy();}
    bool canTransfer() const {return unavailableReason().isEmpty();}
    QString unavailableReason() const;
    QString statusText() const;
    bool failed() const {return m_status == Status::Failed;}
    QString message() const {return m_message;}
    Q_INVOKABLE void transfer(const QString& host,int port,const QString& user,const QString& identity,
                              const QString& remote,const QString& local,bool upload);
    Q_INVOKABLE void cancel();
signals:
    void changed();
private:
    enum class Status { Ready, Completed, Failed, Cancelled };
    ImportPageState* m_imports;
    SftpTransfer m_transfer;
    QString m_message;
    Status m_status = Status::Ready;
    bool m_cancelRequested = false;
};
