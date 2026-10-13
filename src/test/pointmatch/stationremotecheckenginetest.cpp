#include "pointmatch/stationremotecheck/core/stationremotecheckengine.h"
#include "pointmatch/stationremotecheck/ui/stationremotecheckasyncdata.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include <QtTest>
#include <QPromise>
#include <QSemaphore>
#include <QScopeGuard>
#include <atomic>
#include <limits>

namespace {
class Transport final : public PointMatchTransport
{
public:
    double sent=0;
    bool connected=true;
    bool is104Connected()const override{return connected;}
    int commonAddress()const override{return 1;}
    bool is61850ServerRunning()const override{return true;}
    int clientCount()const override{return 1;}
    bool hasRequiredReportReceivers()const override{return true;}
    bool is61850PointReady(const QString &,int)const override{return true;}
    bool readYXValue(const QString &,bool &v)const override{v=false;return true;}
    bool simulateYX(const QString &,bool,quint8,const QDateTime &)override{return true;}
    bool simulateYC(const QString &,double v,quint8,const QDateTime &)override{sent=v;return true;}
    bool sendRemoteControl(int,bool)override{return true;}
    bool sendSetpoint(int,double v)override{sent=v;return true;}
};
class Data : public StationRemoteCheckData
{
public:
    int type=PointType::YC;
    QVector<PtmResult> saved;
    QVector<PointMappingRecord> mappings(int)const override{
        PointMappingRecord p;p.id=1;p.rcdPointId=1;p.scdPointId=1;
        p.rcdPointNo=1;p.rcdPointType=type;p.scdPointType=type;p.scdReference="IED/ref";p.masterRatio=1;
        return {p};
    }
    PointMatchConfig config(int)const override{
        PointMatchConfig c;c.retryCount=0;c.sendIntervalMs=0;c.timeoutMs=1000;c.ycErrorThresholdPct=0.5;return c;
    }
    bool save(const PtmResult &r,const PointAcceptanceMetadata &)override{saved.append(r);return true;}
};
class PendingData final : public Data
{
public:
    QPromise<bool> pending;
    QFuture<bool> saveAsync(const PtmResult &r,const PointAcceptanceMetadata &)override{
        saved.append(r);pending.start();return pending.future();
    }
    void complete(bool success){pending.addResult(success);pending.finish();}
};
class BlockingData final : public Data
{
public:
    QSemaphore release;
    std::atomic_bool started{false},workerThread{false};
    bool save(const PtmResult &r,const PointAcceptanceMetadata &metadata)override{
        workerThread=QThread::currentThread()!=QCoreApplication::instance()->thread();
        started=true;release.acquire();return Data::save(r,metadata);
    }
};
}
class StationRemoteCheckEngineTest final : public QObject
{
    Q_OBJECT
private slots:
    void numericalPrecision_data(){
        QTest::addColumn<int>("type");QTest::addColumn<double>("sent");
        QTest::addColumn<double>("received");QTest::addColumn<bool>("pass");
        for(int type:{int(PointType::YC),int(PointType::YT)}){
            const auto name=QString::number(type);
            QTest::newRow(qPrintable(name+"-false-rejection"))<<type<<0.004<<0.008<<true;
            QTest::newRow(qPrintable(name+"-false-pass"))<<type<<0.004<<-0.004<<false;
            QTest::newRow(qPrintable(name+"-negative"))<<type<<-0.004<<-0.008<<true;
            QTest::newRow(qPrintable(name+"-exact"))<<type<<50.0<<50.0<<true;
            QTest::newRow(qPrintable(name+"-zero-boundary"))<<type<<0.0<<0.004<<true;
            QTest::newRow(qPrintable(name+"-infinity"))<<type<<0.004<<std::numeric_limits<double>::infinity()<<false;
            QTest::newRow(qPrintable(name+"-nan"))<<type<<0.004<<std::numeric_limits<double>::quiet_NaN()<<false;
        }
    }
    void numericalPrecision(){
        QFETCH(int,type);QFETCH(double,sent);QFETCH(double,received);QFETCH(bool,pass);
        Transport t;auto data=std::make_shared<Data>();data->type=type;
        StationRemoteCheckEngine engine(&t,data,nullptr);QSignalSpy results(&engine,&StationRemoteCheckEngine::pointFinished);
        engine.startSelected(1,{1},sent);QCOMPARE(t.sent,sent);
        if(type==PointType::YC)emit t.ycReceived(0x4001,float(received),0,{});
        else emit t.mmsWriteReceived("IED/ref",QVariant(received));
        QTRY_COMPARE(results.size(),1);
        const auto result=qvariant_cast<PtmResult>(results.first().first());
        QCOMPARE(result.status,pass?QString("PASS"):QString("FAIL"));
        QCOMPARE(result.sent.toDouble(),sent);
    }
    void stopWaitsForSave_data(){
        QTest::addColumn<bool>("success");QTest::addColumn<bool>("disconnect");
        QTest::newRow("saved-stop")<<true<<false;
        QTest::newRow("failed-stop")<<false<<false;
        QTest::newRow("saved-disconnect")<<true<<true;
    }
    void stopWaitsForSave(){
        QFETCH(bool,success);QFETCH(bool,disconnect);
        Transport t;auto data=std::make_shared<PendingData>();
        StationRemoteCheckEngine engine(&t,data,nullptr);
        QSignalSpy results(&engine,&StationRemoteCheckEngine::pointFinished),done(&engine,&StationRemoteCheckEngine::finished);
        engine.startSelected(1,{1});emit t.ycReceived(0x4001,50,0,{});
        QVERIFY(engine.isRunning());QCOMPARE(results.size(),0);
        if(disconnect){t.connected=false;emit t.channelStateChanged();}else engine.stop();
        QVERIFY(engine.isRunning());QCOMPARE(done.size(),0);
        emit t.ycReceived(0x4001,51,0,{});QCOMPARE(data->saved.size(),1);
        data->complete(success);QTRY_COMPARE(done.size(),1);QCOMPARE(results.size(),1);
        QVERIFY(!engine.isRunning());
        QCOMPARE(qvariant_cast<PtmResult>(results.first().first()).status,success?QString("PASS"):QString("FAIL"));
        QCOMPARE(qvariant_cast<PtmFinishReason>(done.first().at(3)),disconnect?PtmFinishReason::ChannelDisconnected:PtmFinishReason::UserStopped);
    }
    void hostStorageRunsOutsideGui(){
        Transport t;auto data=std::make_shared<BlockingData>();
        auto adapter=std::make_shared<StationRemoteCheckAsyncData>(data);
        StationRemoteCheckEngine engine(&t,adapter,nullptr);
        auto release=qScopeGuard([&]{data->release.release();});
        QSignalSpy done(&engine,&StationRemoteCheckEngine::finished);
        engine.startSelected(1,{1});emit t.ycReceived(0x4001,50,0,{});
        QTRY_VERIFY(data->started.load());QVERIFY(data->workerThread.load());
        bool heartbeat=false;QTimer::singleShot(0,this,[&]{heartbeat=true;});QTRY_VERIFY(heartbeat);
        engine.stop();QCOMPARE(done.size(),0);QVERIFY(engine.isRunning());
        data->release.release();release.dismiss();QTRY_COMPARE(done.size(),1);
        QCOMPARE(data->saved.size(),1);
    }
};
QTEST_GUILESS_MAIN(StationRemoteCheckEngineTest)
#include "stationremotecheckenginetest.moc"
