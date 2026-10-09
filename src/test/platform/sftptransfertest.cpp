#include "platform/filetransfer/sftptransfer.h"
#include <QtTest>
#include "report/reportintegrity.h"
#include <QFile>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QScopeGuard>
#include <cstdio>
#include <QThread>
#include <QElapsedTimer>
class SftpTransferTest : public QObject
{
    Q_OBJECT
private slots:
    void validatesAndQuotes(){
        QTemporaryDir dir;SftpRequest r;r.host="127.0.0.1";r.user="operator";r.remotePath="/files/source.scd";r.localPath=dir.filePath("target.scd");
        QVERIFY(SftpTransfer::validate(r).isEmpty());auto args=SftpTransfer::arguments(r);QVERIFY(args.contains("-oStrictHostKeyChecking=yes"));QVERIFY(args.contains("-oBatchMode=yes"));
        for(const auto& value:{"-oProxyCommand=x","bad host","host\nquit"}){auto bad=r;bad.host=value;QVERIFY(!SftpTransfer::validate(bad).isEmpty());}
        auto bad=r;bad.remotePath="/a\n!touch /tmp/bad";QVERIFY(!SftpTransfer::validate(bad).isEmpty());
        bad=r;bad.port=0;QVERIFY(!SftpTransfer::validate(bad).isEmpty());bad=r;bad.identity=dir.filePath("missing");QVERIFY(!SftpTransfer::validate(bad).isEmpty());
        bad=r;bad.maxDownloadBytes=0;QVERIFY(!SftpTransfer::validate(bad).isEmpty());
        bad=r;bad.maxDownloadBytes=256LL*1024*1024+1;QVERIFY(!SftpTransfer::validate(bad).isEmpty());
        QCOMPARE(SftpTransfer::quotePath("/a b*[x]?\""),QString("\"/a b\\*\\[x\\]\\?\\\"\""));
        QFile f(r.localPath);QVERIFY(f.open(QIODevice::WriteOnly));f.write("source");f.close();QVERIFY(!SftpTransfer::validate(r).isEmpty());r.upload=true;QVERIFY(SftpTransfer::validate(r).isEmpty());
    }
    void capacityBoundaries(){
        const qint64 reserve=32LL*1024*1024;
        QVERIFY(SftpTransfer::downloadCapacityError(0,reserve+1024,1024).isEmpty());
        QVERIFY(!SftpTransfer::downloadCapacityError(0,reserve+1023,1024).isEmpty());
        QVERIFY(SftpTransfer::downloadCapacityError(1024,reserve,1024).isEmpty());
        QVERIFY(!SftpTransfer::downloadCapacityError(1025,reserve,1024).isEmpty());
        QVERIFY(!SftpTransfer::downloadCapacityError(0,-1,1024).isEmpty());
    }
    void processContract_data(){QTest::addColumn<QString>("mode");for(const auto& mode:{"download","upload","failure","cancel","sealed","tampered","boundary","oversized","startFailure"})QTest::newRow(mode)<<QString(mode);}
    void processContract(){
        QFETCH(QString,mode);QTemporaryDir dir;
#ifdef Q_OS_WIN
        const auto program=dir.filePath("sftp.exe");
#else
        const auto program=dir.filePath("sftp");
#endif
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(),program));QVERIFY(QFile::setPermissions(program,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
        const auto oldPath=qgetenv("PATH"),oldMode=qgetenv("PMG_SFTP_FAKE");auto restore=qScopeGuard([&]{qputenv("PATH",oldPath);qputenv("PMG_SFTP_FAKE",oldMode);});
        qputenv("PATH",dir.path().toLocal8Bit());qputenv("PMG_SFTP_FAKE",mode.toUtf8());
        SftpRequest r;r.host="host";r.user="user";r.remotePath="/source";r.localPath=dir.filePath("test.scd");r.upload=mode=="upload" || mode=="sealed" || mode=="tampered";
        if(r.upload){QFile f(r.localPath);QVERIFY(f.open(QIODevice::WriteOnly));f.write("local source");}
        if(mode=="sealed" || mode=="tampered"){
            QVERIFY(ReportIntegrity::seal(r.localPath,"report-id","operator","now"));
            if(mode=="tampered"){QVERIFY(QFile::setPermissions(r.localPath,QFile::ReadOwner|QFile::WriteOwner));QFile f(r.localPath);QVERIFY(f.open(QIODevice::Append));f.write("changed");}
            r.checkSnapshot=[](const QString& file){QString error;ReportIntegrity::verify(file,&error);return error;};
        }
        if(mode=="boundary" || mode=="oversized")r.maxDownloadBytes=1024;
        QElapsedTimer elapsed;elapsed.start();
        SftpTransfer transfer;QSignalSpy finished(&transfer,&SftpTransfer::finished);QVERIFY(transfer.start(r));QVERIFY(transfer.busy());QVERIFY(!transfer.start(r));
        if(mode=="startFailure")QVERIFY(QFile::remove(program));
        if(mode=="cancel")transfer.cancel();QTRY_COMPARE(finished.size(),1);QVERIFY(!transfer.busy());
        QCOMPARE(finished[0][0].toBool(),mode=="download" || mode=="upload" || mode=="sealed" || mode=="boundary");
        if(mode=="download"){QFile f(r.localPath);QVERIFY(f.open(QIODevice::ReadOnly));QCOMPARE(f.readAll(),QByteArray("remote source"));}
        else if(mode=="boundary")QCOMPARE(QFileInfo(r.localPath).size(),qint64(1024));
        else if(!r.upload)QVERIFY(!QFileInfo::exists(r.localPath));
        if(mode=="oversized")QVERIFY(elapsed.elapsed()<5000); // The child would otherwise remain alive for 10 seconds.
        QVERIFY(QDir(dir.path()).entryList({".sftp-*"},QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot).isEmpty());
    }
};
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
    if(argc>1 && QString::fromLocal8Bit(argv[1])=="-b"){
        QFile input;if(!input.open(stdin,QIODevice::ReadOnly))return 10;const auto batch=QString::fromUtf8(input.readAll());
        const auto mode=qEnvironmentVariable("PMG_SFTP_FAKE");if(mode=="failure")return 1;
        if(!app.arguments().contains("-oStrictHostKeyChecking=yes"))return 2;
        if(mode=="upload" || mode=="sealed")return batch.startsWith("mkdir ") && batch.count("\nput ")== (mode=="sealed"?3:2) ? 0:3;
        const auto match=QRegularExpression("get \\\"[^\\\"]+\\\" \\\"([^\\\"]+)\\\"\\n").match(batch);
        if(!match.hasMatch())return 4;QFile output(match.captured(1));if(!output.open(QIODevice::WriteOnly))return 5;if(mode=="oversized") {output.resize(2048);output.flush();QThread::sleep(10);return 0;}
        if(mode=="boundary"){return output.write(QByteArray(1024,'x'))==1024?0:6;}
        output.write("remote source");return 0;
    }
    SftpTransferTest test;return QTest::qExec(&test,argc,argv);
}
#include "sftptransfertest.moc"
