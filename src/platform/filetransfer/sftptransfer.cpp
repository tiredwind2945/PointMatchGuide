#include "sftptransfer.h"
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QUuid>
#include <QCryptographicHash>
#include <QtConcurrentRun>
#include <QStorageInfo>
#ifdef Q_OS_UNIX
#include <sys/resource.h>
#include <cerrno>
#endif

namespace {
bool unsafe(const QString& s){for(const auto c:s)if(c.unicode()<32 || c.unicode()==127)return true;return false;}
}
SftpTransfer::SftpTransfer(QObject* parent):QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_capacityMonitor.setInterval(50);
    connect(&m_capacityMonitor,&QTimer::timeout,this,[this]{checkDownloadCapacity();});
    connect(&m_preparation,&QFutureWatcher<SftpPrepared>::finished,this,[this]{
        if(!m_busy)return;
        const auto prepared=m_preparation.result();
        if(m_cancelled){settle(false,m_message);return;}
        if(!prepared.error.isEmpty()){settle(false,prepared.error);return;}
        if(!m_request.upload && !checkDownloadCapacity()){settle(false,m_message);return;}
#ifdef Q_OS_UNIX
        if(!m_request.upload){
            const auto limit=m_request.maxDownloadBytes;
            m_process.setChildProcessModifier([this,limit]{
                struct rlimit cap;
                if(getrlimit(RLIMIT_FSIZE,&cap)!=0)m_process.failChildProcessModifier("getrlimit",errno);
                cap.rlim_cur=qMin(cap.rlim_cur,rlim_t(limit));
                if(setrlimit(RLIMIT_FSIZE,&cap)!=0)m_process.failChildProcessModifier("setrlimit",errno);
            });
        }else m_process.setChildProcessModifier({});
#endif
        m_process.start(QStandardPaths::findExecutable("sftp"),arguments(m_request));
        if(!m_busy)return; // FailedToStart may settle synchronously.
        m_process.write(prepared.batch.toUtf8());m_process.closeWriteChannel();m_timeout.start(300000);
        if(!m_request.upload)m_capacityMonitor.start();
    });
    connect(&m_timeout,&QTimer::timeout,this,[this]{m_cancelled=true;m_message=QStringLiteral("SFTP 超时，已终止；远端可能保留不完整目录。");m_process.kill();});
    connect(&m_process,&QProcess::readyReadStandardError,this,[this]{m_output+=QString::fromLocal8Bit(m_process.readAllStandardError());m_output=m_output.right(8192);});
    connect(&m_process,&QProcess::readyReadStandardOutput,this,[this]{m_process.readAllStandardOutput();});
    connect(&m_process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(e==QProcess::FailedToStart)settle(false,QStringLiteral("无法启动系统 OpenSSH sftp：")+m_process.errorString());});
    connect(&m_process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus status){
        if(!m_busy)return;
        if(m_cancelled){settle(false,m_message);return;}
        if(code || status!=QProcess::NormalExit){settle(false,QStringLiteral("SFTP 失败：")+m_output);return;}
        if(!m_request.upload){
            const auto path=m_staging->filePath("download");const QFileInfo file(path);
            if(!file.isFile() || file.size()>m_request.maxDownloadBytes || QFileInfo::exists(m_request.localPath) || !QFile::rename(path,m_request.localPath)){
                settle(false,QStringLiteral("下载文件无效、超过 256 MiB 或本地目标已存在，未发布文件。"));return;
            }
        }
        settle(true,QStringLiteral("SFTP 完成：")+m_destination);
    });
}
SftpTransfer::~SftpTransfer(){disconnect(&m_process,nullptr,this,nullptr);m_preparation.waitForFinished();if(m_process.state()!=QProcess::NotRunning){m_process.kill();m_process.waitForFinished(3000);}}
QString SftpTransfer::validate(const SftpRequest& r)
{
    static const QRegularExpression host("^[A-Za-z0-9][A-Za-z0-9.:-]*$"),user("^[A-Za-z0-9_][A-Za-z0-9_.-]*$");
    if(!host.match(r.host).hasMatch() || !user.match(r.user).hasMatch() || r.port<1 || r.port>65535)return QStringLiteral("SFTP 主机、用户名或端口无效。");
    if(!r.remotePath.startsWith('/') || unsafe(r.remotePath) || unsafe(r.localPath) || unsafe(r.identity))return QStringLiteral("远端路径须为绝对路径；路径不能包含控制字符。");
    if(!r.identity.isEmpty() && !QFileInfo(r.identity).isFile())return QStringLiteral("身份密钥文件不存在。");
    if(r.maxDownloadBytes<=0 || r.maxDownloadBytes>256LL*1024*1024)return QStringLiteral("下载容量上限须为 1 字节～256 MiB。");
    const QFileInfo local(r.localPath);
    if(r.upload){if(!local.isFile() || local.isSymLink() || local.size()>256*1024*1024)return QStringLiteral("上传文件不存在、为符号链接或超过 256 MiB。");}
    else if(!local.isAbsolute() || local.fileName().isEmpty() || local.exists() || !local.dir().exists())return QStringLiteral("请选择目录已存在且尚未被使用的本地文件路径。");
    return {};
}
QString SftpTransfer::quotePath(const QString& path)
{
    QString escaped;for(const auto c:path){if(QStringLiteral("\\\"*?[]").contains(c))escaped+='\\';escaped+=c;}return '"'+escaped+'"';
}
QStringList SftpTransfer::arguments(const SftpRequest& r)
{
    QStringList args{"-b","-","-P",QString::number(r.port),"-oBatchMode=yes","-oStrictHostKeyChecking=yes","-oConnectTimeout=10","-oConnectionAttempts=1"};
    if(!r.identity.isEmpty())args<<"-oIdentitiesOnly=yes"<<"-i"<<r.identity;
    args<<r.user+"@"+(r.host.contains(':')?"["+r.host+"]":r.host);return args;
}
bool SftpTransfer::start(const SftpRequest& request)
{
#ifdef PMG_WINDOWS_DEMO
    Q_UNUSED(request);
    m_message=QStringLiteral("Windows 演示版不支持 SFTP 文件传输。");
    emit changed();
    return false;
#endif
    if(m_busy)return false;
    m_message=validate(request);if(!m_message.isEmpty()){emit changed();return false;}
    const auto executable=QStandardPaths::findExecutable("sftp");if(executable.isEmpty()){m_message=QStringLiteral("未找到系统 OpenSSH sftp，请安装客户端并配置 known_hosts 和密钥/SSH Agent。");emit changed();return false;}
    m_request=request;m_output.clear();m_cancelled=false;
    if(!request.upload){
        QStorageInfo storage(QFileInfo(request.localPath).absolutePath());
        m_message=downloadCapacityError(0,storage.isValid()&&storage.isReady()?storage.bytesAvailable():-1,request.maxDownloadBytes);
        if(!m_message.isEmpty()){emit changed();return false;}
    }
    // 与下载目标同文件系统，最终 rename 不覆盖已有文件；上传先复制冻结输入。
    m_staging=std::make_unique<QTemporaryDir>(QFileInfo(request.localPath).dir().filePath(".sftp-XXXXXX"));
    if(!m_staging->isValid()){m_message=QStringLiteral("无法创建传输暂存目录。");emit changed();return false;}
    m_destination=request.upload?request.remotePath+(request.remotePath.endsWith('/')?"":"/")+"acceptance-"+QUuid::createUuid().toString(QUuid::WithoutBraces):request.localPath;
    const auto staging=m_staging->path(),destination=m_destination;
    m_busy=true;m_message=QStringLiteral("SFTP 传输准备中；校验已知主机，使用密钥或 SSH Agent。");
    m_preparation.setFuture(QtConcurrent::run([request,staging,destination]{
        SftpPrepared out;const QDir dir(staging);
        if(!request.upload){out.batch="get "+quotePath(request.remotePath)+" "+quotePath(dir.filePath("download"))+"\n";return out;}
        const auto name=QFileInfo(request.localPath).fileName();
        const auto local=dir.filePath("payload");
        if(!QFile::copy(request.localPath,local)){out.error=QStringLiteral("无法冻结上传文件。");return out;}
        QFile file(local);if(!file.open(QIODevice::ReadOnly)){out.error=file.errorString();return out;}
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if(!hash.addData(&file)){out.error=QStringLiteral("无法读取传输摘要。");return out;}file.close();
        QFile manifest(dir.filePath("digest"));
        if(!manifest.open(QIODevice::WriteOnly) || manifest.write(hash.result().toHex()+"  "+name.toUtf8()+"\n")<0){out.error=QStringLiteral("无法写入传输摘要。");return out;}manifest.close();
        out.batch="mkdir "+quotePath(destination)+"\nput "+quotePath(local)+" "+quotePath(destination+"/"+name)+"\nput "+quotePath(manifest.fileName())+" "+quotePath(destination+"/"+name+".transfer.sha256")+"\n";
        const auto originalManifest=request.localPath+".sha256.json";
        if(QFileInfo::exists(originalManifest)){
            const auto copy=local+".sha256.json";
            if(!QFile::copy(originalManifest,copy)){out.error=QStringLiteral("无法冻结报告封存清单。");return out;}
            out.batch+="put "+quotePath(copy)+" "+quotePath(destination+"/"+name+".sha256.json")+"\n";
        }
        if(request.checkSnapshot)out.error=request.checkSnapshot(local);
        return out;
    }));emit changed();return true;
}

void SftpTransfer::cancel(){if(!m_busy)return;m_cancelled=true;m_message=QStringLiteral("SFTP 已取消；远端可能保留不完整目录。");if(!m_preparation.isRunning())m_process.kill();}
void SftpTransfer::settle(bool success,const QString& message){if(!m_busy)return;m_timeout.stop();m_capacityMonitor.stop();m_busy=false;m_message=message;m_staging.reset();emit changed();emit finished(success,message);}

QString SftpTransfer::downloadCapacityError(qint64 size,qint64 available,qint64 limit)
{
    if(size>limit)return QStringLiteral("SFTP 下载超过容量上限，已终止且不发布文件。");
    if(available<0)return QStringLiteral("无法确认下载磁盘可用容量，拒绝继续传输。");
    if(available<32LL*1024*1024+qMax(qint64(0),limit-size))
        return QStringLiteral("下载磁盘空间不足，需保留剩余下载预算及 32 MiB 余量；已终止。");
    return {};
}
bool SftpTransfer::checkDownloadCapacity()
{
    if(m_request.upload || m_cancelled || !m_staging)return !m_cancelled;
    const QFileInfo file(m_staging->filePath("download"));
    QStorageInfo storage(m_staging->path());
    const auto error=downloadCapacityError(file.exists()?file.size():0,storage.isValid()&&storage.isReady()?storage.bytesAvailable():-1,m_request.maxDownloadBytes);
    if(error.isEmpty())return true;
    m_cancelled=true;m_message=error;m_capacityMonitor.stop();
    if(m_process.state()!=QProcess::NotRunning)m_process.kill();
    return false;
}
