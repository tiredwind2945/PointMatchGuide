#include "filetransferstate.h"
#include "importpagestate.h"
#include "reportpagestate.h"
#include "report/reportintegrity.h"
#include <QFileInfo>
FileTransferState::FileTransferState(ImportPageState* imports):QObject(imports),m_imports(imports)
{
    connect(imports,&ImportPageState::busyChanged,this,&FileTransferState::changed);
    connect(imports,&ImportPageState::workflowNavigationChanged,this,&FileTransferState::changed);
    connect(&m_transfer,&SftpTransfer::changed,this,[this]{
        m_message=m_transfer.message();
        emit changed();emit m_imports->busyChanged();
    });
    connect(&m_transfer,&SftpTransfer::finished,this,[this](bool success,const QString& message){
        m_status=success?Status::Completed:m_cancelRequested?Status::Cancelled:Status::Failed;
        m_cancelRequested=false;
        m_message=message;
        emit changed();
    });
}
QString FileTransferState::unavailableReason() const
{
#ifdef PMG_WINDOWS_DEMO
    return QStringLiteral("Windows 演示版不支持 SFTP 文件传输。");
#endif
    if(busy())return QStringLiteral("文件传输正在进行，请等待完成或取消当前传输。");
    const auto accounts=m_imports->accounts();
    if(!accounts->ready())return QStringLiteral("请先完成登录和初始密码修改。");
    if(!accounts->canOperate())return QStringLiteral("当前账号没有文件传输权限。");
    if(accounts->locked())return QStringLiteral("请先完成当前账号认证或操作授权。");
    if(m_imports->busy())return QStringLiteral("工程操作正在进行，请等待完成后再传输。");
    if(m_imports->pointMatchBusy())return QStringLiteral("对点或其他后台任务正在进行，请等待完成后再传输。");
    if(qobject_cast<ReportPageState*>(m_imports->report())->exporting())return QStringLiteral("报告正在封存导出，请等待完成后再传输。");
    return {};
}
QString FileTransferState::statusText() const
{
    if(busy())return m_cancelRequested?QStringLiteral("正在取消"):QStringLiteral("传输中");
    switch(m_status){
    case Status::Ready:return QStringLiteral("待传输");
    case Status::Completed:return QStringLiteral("已完成");
    case Status::Failed:return QStringLiteral("失败");
    case Status::Cancelled:return QStringLiteral("已取消");
    }
    return {};
}
void FileTransferState::transfer(const QString& host,int port,const QString& user,const QString& identity,
                                const QString& remote,const QString& local,bool upload)
{
    const auto reason=unavailableReason();
    if(!reason.isEmpty()){m_message=reason;emit changed();return;}
    if(!m_imports->accounts()->check()){
        m_message=m_imports->accounts()->message();emit changed();return;
    }
    m_message.clear();
    m_status=Status::Ready;
    m_cancelRequested=false;
    const auto path=[](const QString& s){return s.startsWith("file:")?QUrl(s).toLocalFile():s;};
    SftpRequest request;request.host=host;request.port=port;request.user=user;request.identity=path(identity);request.remotePath=remote;request.localPath=path(local);request.upload=upload;
    m_message=SftpTransfer::validate(request);
    if(!m_message.isEmpty()){m_status=Status::Failed;emit changed();return;}
    request.checkSnapshot=[](const QString& staged){
        QString error;if(QFileInfo::exists(staged+".sha256.json"))ReportIntegrity::verify(staged,&error);return error;
    };
    if(!m_imports->accounts()->authorize(this,"SFTP_TRANSFER",QStringLiteral("SFTP %1 %2:%3 %4").arg(upload?"上传":"下载",host).arg(port).arg(remote),
        [this,host,port,user,identity,remote,local,upload]{transfer(host,port,user,identity,remote,local,upload);})){
        if(!m_imports->accounts()->pending())m_message=m_imports->accounts()->message();
        emit changed();return;
    }
    if(!m_transfer.start(request))m_status=Status::Failed;
    emit changed();
}
void FileTransferState::cancel()
{
    if(!busy())return;
    m_cancelRequested=true;
    m_transfer.cancel();
    m_message=m_transfer.message();
    emit changed();
}
