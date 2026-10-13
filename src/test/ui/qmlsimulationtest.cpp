#include "pointmatch/common/core/projectmode.h"
#include "pointmatch/report/pointmatchreportbuilder.h"
#include <QStandardPaths>
#include <QGuiApplication>
#include <QMetaMethod>
#include <QClipboard>
#include <algorithm>
#include <limits>
#include "pointmatch/stationremotecheck/core/stationsequence.h"
#include "pointmatch/stationremotecheck/core/yxstrategy.h"
#include "pointmatch/stationremotecheck/store/yxstrategystore.h"
#include "pointmatch/stationremotecheck/store/yxbatchstore.h"
#include "pointmatch/stationremotecheck/core/yxbatch.h"
#include "pointmatch/stationremotecheck/core/yxcompositepolicy.h"
#include "pointmatch/report/pointmatchreportreader.h"
#include "report/reportexcelwriter.h"
#include "report/reportpdfwriter.h"
#include <xlsxdocument.h>
#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/states/importpagestate.h"
#include "projectdata/import/rcdpointtablepreview.h"
#include "ui/qml/states/simulationpagestate.h"
#include "ui/qml/states/backendverificationstate.h"
#include "ui/qml/states/workflowstate.h"
#include "ui/qml/states/qmlpointmatchtransport.h"
#include "ui/qml/states/networkpagestate.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include "store/configuration/channelconfigstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include <QAbstractItemModelTester>
#include <QQmlApplicationEngine>
#include <QJSValue>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QtConcurrentRun>
#include <QSemaphore>
#include <QThread>
#include "store/metadata/projectdatabase.h"

class FakeTransport final : public PointMatchTransport
{
public:
    bool online=true;
    QString unavailableReference;
    bool connected104=true, serverRunning=true, receiverConnected=true;
    QVariantList channels;
    QVariantList numericValues;
    QVector<bool> strategyValues;
    QStringList strategyReferences;
    bool autoAck=true;
    bool asyncCancelAck=false;
    int syncCancelResult=-1;
    int cancelled=0;
    bool hasChannelSamples() const override {return !channels.isEmpty();}
    QVariantList acceptanceChannels() const override {return channels.isEmpty()?PointMatchTransport::acceptanceChannels():channels;}
    quint64 requestUpdate(const QString& reference,int,const QVariant& value,const QDateTime&,quint8 = 0) override {
        if(!sendOk)return 0;
        numericValues.append(value);strategyReferences.append(reference);strategyValues.append(value.toBool()); const auto id=quint64(strategyValues.size());
        if(autoAck)QTimer::singleShot(0,this,[this,id]{emit updateFinished(id,UpdateResult::Updated);});
        return id;
    }
    void cancelUpdate(quint64 id) override {++cancelled;if(syncCancelResult>=0)emit updateFinished(id,UpdateResult(syncCancelResult));else if(asyncCancelAck)QTimer::singleShot(0,this,[this,id]{emit updateFinished(id,UpdateResult::Cancelled);});}
    QMap<int,quint64> gi;
    quint64 giSequence=0;
    int rejectedGi=-1;
    quint64 requestInterrogation(int channel) override {
        if(channel==rejectedGi)return 0;
        const auto id=++giSequence;gi[channel]=id;return id;
    }
    void releaseInterrogation(int channel,quint64 id) override {if(gi.value(channel)==id)gi.remove(channel);}
    void giFeedback(int channel,bool value,quint8 quality=0) {
        const auto id=gi.value(channel);
        emit interrogationYxReceived(channel,id,1,value,quality,QDateTime::currentDateTimeUtc().addDays(-1));
        emit interrogationFinished(channel,id,true,{});
    }
    bool sendOk=true;
    int writes=0, commands=0;
    explicit FakeTransport(QObject *p=nullptr):PointMatchTransport(p){}
    bool is104Connected() const override{return online && connected104;}
    int commonAddress() const override{return 1;}
    bool is61850ServerRunning() const override{return online && serverRunning;}
    int clientCount() const override{return online?1:0;}
    bool hasRequiredReportReceivers() const override{return online && serverRunning && receiverConnected;}
    bool is61850PointReady(const QString& ref,int)const override{return online && ref!=unavailableReference;}
    bool readYXValue(const QString&,bool &v)const override{v=false;return online;}
    bool simulateYX(const QString&,bool,quint8,const QDateTime&)override{++writes;return sendOk;}
    bool simulateYC(const QString&,double,quint8,const QDateTime&)override{++writes;return sendOk;}
    bool sendRemoteControl(int,bool)override{++commands;return sendOk;}
    bool sendSetpoint(int,double)override{++commands;return sendOk;}
};
class MemoryData final : public StationRemoteCheckData
{
public:
    QVector<PointMappingRecord> points;
    QVector<PtmResult> results;
    PointMatchConfig parameters;
    bool saveOk=true;
    QVector<PointMappingRecord> mappings(int)const override{return points;}
    PointMatchConfig config(int)const override{return parameters;}
    bool save(const PtmResult&r,const PointAcceptanceMetadata&)override{results.append(r);return saveOk;}
};
class QmlSimulationTest final : public QObject
{
    Q_OBJECT
    static bool configure(ProjectFixture &f) {
        if(!f.init() || !f.importScd())return false;
        YxBatchStore batch;batch.setDatabase(f.db);if(!batch.createTables())return false;
        YxStrategyStore strategy;strategy.setDatabase(f.db);if(!strategy.createTables())return false;
        BackendVerificationStore backend;backend.setDatabase(f.db);backend.createTables();
        ChannelConfigStore channel;channel.setDatabase(f.db);channel.createTables();
        PointMatchConfigStore config;config.setDatabase(f.db);config.createTables();
        const auto p=EngineeringImportTask::prepare(f.directory.path(),f.rcd(),2);
        return p.isValid() && EngineeringImportTask::commit(p.prepared,{}, {0,0,0,0}).committed;
    }
    static bool selectOnlyPoint(SimulationPageState &page, int type, const QString &name) {
        page.filter(0, "ALL", "", false);
        for (int row = 0; row < page.table()->rowCount(); ++row) page.selectRow(row, false);
        page.filter(type, "ALL", name, false);
        if (page.table()->rowCount() != 1) return false;
        page.selectRow(0, true);
        return true;
    }
    static PointMappingRecord point(int id=1,int type=1) {
        PointMappingRecord m;m.id=id;m.rcdPointId=id;m.rcdPointNo=id;m.rcdPointType=type;m.scdPointType=type;m.scdPointId=id;
        m.scdReference="IED/LD0/GGIO1.Ind"+QString::number(id);m.rcdPointName="信号"+QString::number(id);m.iedName="IED";return m;
    }
private slots:
    void initTestCase(){QStandardPaths::setTestModeEnabled(true);QQuickStyle::setStyle("Basic");}
private:
    static QVariantList fourChannels() {
        QVariantList result;for(int i=0;i<4;++i)result.append(QVariantMap{{"channel",i},{"endpoint",QString("host%1").arg(i)},{"connected",true}});return result;
    }
    static QVariantMap autoSample(int channel,bool value,qint64 elapsed,const QDateTime& time={}) {
        return {{"channel",channel},{"value",value},{"quality",0},{"elapsedMs",elapsed},
            {"receivedAt",QString("rx-%1").arg(elapsed)},{"protocolTime",time.isValid()?time.toString(Qt::ISODateWithMs):QStringLiteral("无协议时标")}};
    }
    static QVariantMap compositeDefinition(const QString& expression="A|B") {
        return {{"root","DST1"},{"expressions",QVariantMap{{"DST1",expression}}},{"inputs",QVariantList{
            QVariantMap{{"alias","A"},{"reference","IED/LD0/GGIO1.Ind1"}},QVariantMap{{"alias","B"},{"reference","IED/LD0/GGIO1.Ind2"}}}}};
    }
    static QVariantMap compositeBasis() {auto b=strategyBasis();b["composite"]=compositeDefinition();return b;}
    static QVariantMap strategyBasis() {return {{"mappingId",1},{"type",1},{"ioa",1},{"reference","IED/LD0/GGIO1.Ind1"}};}
private slots:
    void sequenceAsyncSaveGatesDispatchAndStop() {
        FakeTransport transport;transport.channels=fourChannels();
        QVector<StationSequence::SaveFinished> completions;QVector<QVariantMap> writes;
        StationSequence engine(&transport,StationSequence::AsyncSave{[&](const QVariantMap& snapshot,StationSequence::SaveFinished done){writes.append(snapshot);completions.append(std::move(done));}});
        const QVariantList points{QVariantMap{{"mappingId",1},{"type",1},{"ioa",1},{"reference","IED/point"}}};
        QVERIFY(engine.start(points,transport.channels,{{"kind","YX"},{"holdMs",10},{"timeoutMs",2000},{"offset",0},{"tolerance",0}},"operator"));
        QCOMPARE(writes.size(),1);QVERIFY(transport.strategyValues.isEmpty());QVERIFY(engine.active());
        completions.takeFirst()({});QCOMPARE(writes.size(),2);QVERIFY(transport.strategyValues.isEmpty());
        QCOMPARE(writes.last().value("historyOffset").toInt(),1);QCOMPARE(writes.last().value("history").toList().size(),1);
        engine.stop();QVERIFY(engine.active());QVERIFY(transport.strategyValues.isEmpty());
        completions.takeFirst()({});QCOMPARE(writes.last().value("state").toString(),QString("INTERRUPTED"));
        QVERIFY(engine.active());QVERIFY(transport.strategyValues.isEmpty());completions.takeFirst()({});QVERIFY(!engine.active());
    }
    void sequenceAsyncFailureRetryClosesWithoutDispatch() {
        FakeTransport transport;transport.channels=fourChannels();QVector<StationSequence::SaveFinished> completions;QVector<QVariantMap> writes;
        StationSequence engine(&transport,StationSequence::AsyncSave{[&](const QVariantMap& snapshot,StationSequence::SaveFinished done){writes.append(snapshot);completions.append(std::move(done));}});
        const QVariantList points{QVariantMap{{"mappingId",1},{"type",1},{"ioa",1},{"reference","IED/point"}}};
        QVERIFY(engine.start(points,transport.channels,{{"kind","YX"},{"holdMs",10},{"timeoutMs",2000},{"offset",0},{"tolerance",0}},"operator"));
        const auto failed=writes.last();completions.takeFirst()("disk failure");QVERIFY(engine.failedSave());QVERIFY(engine.active());
        engine.retrySave();QCOMPARE(writes.last(),failed);QVERIFY(transport.strategyValues.isEmpty());
        completions.takeFirst()({});QCOMPARE(writes.last().value("state").toString(),QString("INTERRUPTED"));QVERIFY(engine.active());
        completions.takeFirst()({});QVERIFY(!engine.active());QVERIFY(!engine.failedSave());QVERIFY(transport.strategyValues.isEmpty());
    }
    void sequenceAsyncHoldingSaveDoesNotReuseGiTimeout() {
        FakeTransport transport;transport.channels=fourChannels();QVector<StationSequence::SaveFinished> completions;QStringList states;
        StationSequence engine(&transport,StationSequence::AsyncSave{[&](const QVariantMap& snapshot,StationSequence::SaveFinished done){states.append(snapshot.value("state").toString());completions.append(std::move(done));}});
        const QVariantList points{QVariantMap{{"mappingId",1},{"type",1},{"ioa",1},{"reference","IED/point"}}};
        QVERIFY(engine.start(points,transport.channels,{{"kind","YX"},{"holdMs",10},{"timeoutMs",50},{"offset",0},{"tolerance",0}},"operator"));
        completions.takeFirst()({});completions.takeFirst()({});QTRY_COMPARE(states.last(),QString("UPDATED"));
        completions.takeFirst()({});QCOMPARE(states.last(),QString("SETTLING"));completions.takeFirst()({});QTRY_COMPARE(states.last(),QString("WAITING"));
        completions.takeFirst()({});const auto requests=transport.gi;QCOMPARE(requests.size(),4);
        for(auto it=requests.cbegin();it!=requests.cend();++it){emit transport.interrogationYxReceived(it.key(),it.value(),1,false,0,{});emit transport.interrogationFinished(it.key(),it.value(),true,{});}
        QCOMPARE(states.last(),QString("HOLDING"));QTest::qWait(80);QCOMPARE(states.last(),QString("HOLDING"));QCOMPARE(completions.size(),1);
        engine.stop();completions.takeFirst()({});QCOMPARE(states.last(),QString("INTERRUPTED"));completions.takeFirst()({});QVERIFY(!engine.active());
    }
    void sequenceFourChannelLargeGiAndCapacity() {
        FakeTransport transport;transport.channels=fourChannels();QVariantList points;
        for(int i=1;i<=4097;++i)points.append(QVariantMap{{"mappingId",i},{"type",1},{"ioa",i},{"reference",QString("IED/point%1").arg(i)}});
        const QVariantMap settings{{"kind","YX"},{"holdMs",100},{"timeoutMs",5000},{"offset",0},{"tolerance",0}};
        StationSequence engine(&transport,[](const QVariantMap&){return QString();});QVERIFY(engine.start(points,transport.channels,settings,"operator"));
        QTRY_COMPARE_WITH_TIMEOUT(transport.gi.size(),4,10000);const auto requests=transport.gi;
        for(auto it=requests.cbegin();it!=requests.cend();++it){for(int i=1;i<=4097;++i)emit transport.interrogationYxReceived(it.key(),it.value(),i,false,0,{});emit transport.interrogationFinished(it.key(),it.value(),true,{});}
        QVERIFY(engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("HOLDING"));
        emit transport.channelYxReceived(0,1,false,0,{});QVERIFY(engine.active());engine.stop();QVERIFY(!engine.active());
        QVariantList maximum;for(int i=1;i<=10000;++i)maximum.append(QVariantMap{{"mappingId",i},{"type",1},{"ioa",i},{"reference",QString("IED/p%1").arg(i)}});
        QVERIFY(StationSequence::validate(maximum,transport.channels,settings).isEmpty());maximum.append(QVariantMap{});QVERIFY(!StationSequence::validate(maximum,transport.channels,settings).isEmpty());
    }
    void sequencePageDestructionSettlesPendingSave_data() {
        QTest::addColumn<int>("phase");QTest::newRow("pending-ready")<<0;QTest::newRow("pending-updated")<<1;QTest::newRow("pending-dispatch")<<2;
    }
    void sequenceTeardownPreservesImmediateAndLateReceipts_data() {
        QTest::addColumn<int>("result");QTest::newRow("late-cancelled")<<-1;
        QTest::newRow("immediate-updated")<<int(PointMatchTransport::UpdateResult::Updated);
        QTest::newRow("immediate-cancelled")<<int(PointMatchTransport::UpdateResult::Cancelled);
    }
    void sequenceTeardownPreservesImmediateAndLateReceipts() {
        QFETCH(int,result);FakeTransport transport;transport.channels=fourChannels();transport.autoAck=false;transport.asyncCancelAck=result<0;transport.syncCancelResult=result;
        QVariantMap saved;int saves=0;StationSequence engine(&transport,[&](const QVariantMap& snapshot){saved=snapshot;++saves;return QString();});
        const QVariantList points{QVariantMap{{"mappingId",1},{"type",1},{"ioa",1},{"reference","IED/point"}}};
        QVERIFY(engine.start(points,transport.channels,{{"kind","YX"},{"holdMs",10},{"timeoutMs",2000},{"offset",0},{"tolerance",0}},"operator"));QCOMPARE(transport.strategyValues.size(),1);
        engine.prepareForTeardown();QVERIFY(!engine.active());QCOMPARE(saved.value("state").toString(),QString("INTERRUPTED"));
        if(result<0)QCOMPARE(saved.value("unsettledUpdate").toMap().value("result").toString(),QString("UNKNOWN"));
        else{QVERIFY(!saved.contains("unsettledUpdate"));QVERIFY(engine.message().contains("已结算"));}
        const int written=saves;emit transport.updateFinished(1,PointMatchTransport::UpdateResult::Updated);QCoreApplication::processEvents();QCOMPARE(saves,written);
    }
    void sequencePageDestructionSettlesPendingSave() {
        QFETCH(int,phase);ProjectFixture fixture;QVERIFY(configure(fixture));ImportPageState imports;
        FakeTransport transport;transport.channels=fourChannels();transport.autoAck=false;transport.asyncCancelAck=true;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto page=std::make_unique<SimulationPageState>(&imports,nullptr,&transport);page->reload();QTRY_VERIFY(page->ready());
        QVERIFY(selectOnlyPoint(*page,1,"信号A"));
        if(phase){page->startSequence("YX",10,2000,0,0);QTRY_COMPARE(transport.strategyValues.size(),1);}
        QSemaphore locked;const auto directory=fixture.directory.path();
        auto contention=QtConcurrent::run([directory,&locked]{
            ProjectDatabase connection(directory,false);QSqlQuery query(connection.database());
            const bool held=query.exec("BEGIN IMMEDIATE");locked.release();
            if(!held)return QStringLiteral("failed to acquire test write lock");
            QThread::msleep(100);query.exec("ROLLBACK");return QString();
        });
        QVERIFY(locked.tryAcquire(1,1000));
        if(phase==1)emit transport.updateFinished(1,PointMatchTransport::UpdateResult::Updated);
        else if(!phase)page->startSequence("YX",10,2000,0,0);
        QVERIFY(page->running());page.reset();contention.waitForFinished();QVERIFY(contention.result().isEmpty());
        QString error;const auto saved=YxBatchStore::read(directory,{},&error);QVERIFY2(error.isEmpty(),qPrintable(error));QCOMPARE(saved.value("state").toString(),QString("INTERRUPTED"));
        QCOMPARE(transport.strategyValues.size(),phase?1:0);
        if(phase==1){bool found=false;for(const auto& value:saved.value("history").toList())found|=value.toMap().value("state")=="UPDATED";QVERIFY(found);}
        if(phase==2){QCOMPARE(saved.value("unsettledUpdate").toMap().value("result").toString(),QString("UNKNOWN"));QCOMPARE(saved.value("unsettledUpdate").toMap().value("requestId").toString(),QString("1"));}
        const auto revisions=fixture.scalar("SELECT COUNT(*) FROM station_yx_batch").toInt();QCoreApplication::processEvents();QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM station_yx_batch").toInt(),revisions);
    }
    void batchDeltaSnapshotsReconstructAuditAndRemainAppendOnly() {
        ProjectFixture fixture;QVERIFY(configure(fixture));
        QVariantList points;for(int i=1;i<=1000;++i)points.append(QVariantMap{{"mappingId",i},{"type",1},{"ioa",i},{"reference",QString("IED/p%1").arg(i)}});
        QVariantMap batch{{"runId","delta"},{"revision",1},{"state","WAITING"},{"points",points},{"channels",fourChannels()},{"holdMs",10},{"timeoutMs",2000},{"sequence",QVariantMap{{"kind","YX"}}},{"historyOffset",0}};
        QVariantList expected;
        for(int revision=1;revision<=50;++revision){
            QVariantMap entry{{"state","VERIFIED"},{"stage",revision},{"samples",QVariantList{QVariantMap{{"ioa",1},{"value",revision}}}}};
            expected.append(entry);batch["revision"]=revision;batch["historyOffset"]=revision-1;batch["history"]=QVariantList{entry};
            QVERIFY2(YxBatchStore::save(fixture.directory.path(),batch).isEmpty(),qPrintable(QString("revision %1").arg(revision)));
        }
        QString error;const auto full=YxBatchStore::read(fixture.directory.path(),"delta",&error);QVERIFY(error.isEmpty());QCOMPARE(full.value("points").toList(),points);QCOMPARE(full.value("history").toList(),expected);
        const auto compact=YxBatchStore::read(fixture.directory.path(),"delta",&error,false);QVERIFY(error.isEmpty());QVERIFY(compact.value("history").toList().isEmpty());QCOMPARE(compact.value("historyOffset").toInt(),50);
        // Later revisions contain no repeated basis or previous samples.
        const auto firstBytes=fixture.scalar("SELECT length(snapshot_json) FROM station_yx_batch WHERE run_id='delta' AND revision=1").toLongLong();
        const auto laterBytes=fixture.scalar("SELECT SUM(length(snapshot_json)) FROM station_yx_batch WHERE run_id='delta' AND revision>1").toLongLong();QVERIFY2(laterBytes<firstBytes,qPrintable(QString("first=%1 later=%2").arg(firstBytes).arg(laterBytes)));
        QVERIFY(YxBatchStore::save(fixture.directory.path(),full).isEmpty());QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM station_yx_batch WHERE run_id='delta'").toInt(),50);
        auto changed=full;auto history=changed.value("history").toList();auto first=history[0].toMap();first["stage"]=-1;history[0]=first;changed["history"]=history;changed["revision"]=51;
        QVERIFY(!YxBatchStore::save(fixture.directory.path(),changed).isEmpty());QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM station_yx_batch WHERE run_id='delta'").toInt(),50);
        auto next=compact;next["revision"]=51;next["history"]=QVariantList{QVariantMap{{"stage",51},{"state","VERIFIED"}}};
        next["historyOffset"]=51;QVERIFY(!YxBatchStore::save(fixture.directory.path(),next).isEmpty());
        next["historyOffset"]=50;auto changedBasis=next;changedBasis["points"]=QVariantList{};
        QVERIFY(!YxBatchStore::save(fixture.directory.path(),changedBasis).isEmpty());
        QVERIFY(YxBatchStore::save(fixture.directory.path(),next).isEmpty());
        const auto continued=YxBatchStore::read(fixture.directory.path(),"delta",&error);QVERIFY(error.isEmpty());QCOMPARE(continued.value("history").toList().size(),51);
        QCOMPARE(continued.value("history").toList().first(),expected.first());QCOMPARE(continued.value("points").toList(),points);
        QSqlQuery query(fixture.db);QVERIFY(!query.exec("UPDATE station_yx_batch SET revision=99 WHERE run_id='delta'"));QVERIFY(!query.exec("DELETE FROM station_yx_batch WHERE run_id='delta'"));
    }
    void preparedSoeFailureCanFinishAndRetry_data() {
        QTest::addColumn<bool>("sequence");QTest::newRow("sequence")<<true;QTest::newRow("legacy-yx-batch")<<false;
    }
    void preparedSoeFailureCanFinishAndRetry() {
        QFETCH(bool,sequence);ProjectFixture fixture;QVERIFY(configure(fixture));ImportPageState imports;FakeTransport transport;
        transport.channels=fourChannels();transport.autoAck=false;imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());QVERIFY(selectOnlyPoint(page,1,"信号A"));
        if(sequence)page.startSequence("YX",10,5000,0,0);else page.startStrategy(10,5000);
        QTRY_COMPARE(transport.strategyValues.size(),1);auto* backend=qobject_cast<BackendVerificationState*>(page.backend());QTRY_VERIFY(backend->strictSoe());
        PointMatchSoeSample sample;sample.channel=0;sample.ioa=7;sample.value=false;sample.typeId=30;sample.cause=3;sample.hasFullTimestamp=true;
        sample.sourceTime=QDateTime::currentDateTimeUtc();sample.receivedTime=sample.sourceTime;
        // The event loop is deliberately not run during this burst, exposing the bounded queue's
        // observable failure path without weakening persistence or dropping queued evidence.
        for(int i=0;i<16385;++i)emit transport.soeSampleReceived(sample);
        QVERIFY(backend->persistenceFailed());emit transport.updateFinished(1,PointMatchTransport::UpdateResult::Cancelled);
        QTRY_VERIFY(!page.running());QVERIFY(!page.strategySaveFailed());QVERIFY(page.busy());
        QLockFile lock(fixture.directory.filePath(".qmlimport.lock"));QVERIFY(!lock.tryLock(0));
        backend->retryCaptureSave();QTRY_VERIFY_WITH_TIMEOUT(!backend->executing(),10000);QVERIFY(lock.tryLock(0));lock.unlock();
        QCOMPARE(transport.strategyValues.size(),1);QVERIFY(!backend->persistenceFailed());
    }
    void sequenceMonitorsDuringGi_data() {
        QTest::addColumn<QString>("kind");QTest::addColumn<bool>("completed");QTest::addColumn<int>("fault");
        for(const auto& kind:{"YX","YC","COMM"})for(bool completed:{false,true})for(int fault:{0,1,2})
            QTest::newRow(qPrintable(QString("%1-%2-%3").arg(kind).arg(completed).arg(fault)))<<QString(kind)<<completed<<fault;
    }
    void sequenceMonitorsDuringGi() {
        QFETCH(QString,kind);QFETCH(bool,completed);QFETCH(int,fault);
        FakeTransport t;t.channels=fourChannels();QVariantMap saved;
        StationSequence engine(&t,[&](const QVariantMap& v){saved=v;return QString();});
        QVariantList points{QVariantMap{{"mappingId",1},{"type",kind=="YC"?2:1},{"ioa",1},{"pointNo",1},{"ratio",1.0},
            {"reference",kind=="COMM"?"Gate.LD0.IED.netAErr":"IED/point"}}};
        QVERIFY(engine.start(points,t.channels,{{"kind",kind},{"holdMs",10},{"timeoutMs",2000},{"offset",0.99},{"tolerance",0.01}},"operator"));
        QTRY_COMPARE(t.gi.size(),4);
        const double expected=kind=="COMM"?1:0;
        const auto event=[&](int channel,int ioa,double value,int quality){
            if(kind=="YC")emit t.channelYcReceived(channel,ioa,value,quality,{});
            else emit t.channelYxReceived(channel,ioa,value!=0,quality,{});
        };
        // Events without a current GI baseline cannot satisfy or replace the GI evidence.
        event(0,1,1-expected,0);QVERIFY(engine.active());
        if(kind=="YC")emit t.interrogationYcReceived(0,t.gi[0],1,expected,0,{});
        else emit t.interrogationYxReceived(0,t.gi[0],1,expected!=0,0,{});
        if(completed)emit t.interrogationFinished(0,t.gi[0],true,{});
        event(9,1,1-expected,0);event(0,999,1-expected,0);QVERIFY(engine.active());
        event(0,1,fault==1?1-expected:expected,fault==2?0x80:0);
        if(fault){QVERIFY(!engine.active());QCOMPARE(saved.value("state").toString(),QString("INTERRUPTED"));}
        else {QVERIFY(engine.active());QCOMPARE(saved.value("state").toString(),QString("WAITING"));engine.stop();}
    }
    void reportIncludesUnexecutedSpecialPoints() {
        auto composite=point(1);composite.scdPointId=0;composite.scdReference.clear();composite.rcdReference="DST1";composite.rcdComposite=true;composite.checkStatus="UNTESTED";
        auto comm=composite;comm.id=2;comm.rcdPointId=2;comm.rcdPointNo=2;comm.rcdComposite=false;comm.rcdReference="Gate.LD0.IED.netAErr";
        auto ordinary=composite;ordinary.id=3;ordinary.rcdComposite=false;ordinary.rcdReference="IED/unmapped";
        auto invalid=composite;invalid.id=0;
        ReportData data;
        // Use the canonical mode identifier to preserve other report modes' existing scope.
        data.mode=QString::fromLatin1(ProjectMode::kStationRemoteCheck);
        auto report=PointMatchReportBuilder::buildSnapshot(data,{composite,comm,ordinary,invalid},{});
        QCOMPARE(report.total,2);QCOMPARE(report.unexecuted,2);QCOMPARE(report.executed,0);
        composite.checkStatus="PASS";composite.lastTestTime="2026-10-08 10:00:00";composite.testValueSent="合成逻辑";
        report=PointMatchReportBuilder::buildSnapshot(data,{composite,comm},{});
        QCOMPARE(report.total,2);QCOMPARE(report.unexecuted,1);QCOMPARE(report.pass,1);QCOMPARE(report.executed,1);
    }
    void wholeYxInitialAndFinal() {
        FakeTransport t;t.channels=fourChannels();QVariantMap saved;
        QVariantList points;for(int i=0;i<2;++i)points.append(QVariantMap{{"mappingId",i+1},{"type",1},{"ioa",i+1},{"reference",QString("IED/Ind%1").arg(i)},{"inverted",i==1}});
        StationSequence engine(&t,[&](const QVariantMap& v){saved=v;return QString();});
        QVERIFY(engine.start(points,t.channels,{{"kind","YX"},{"holdMs",10},{"timeoutMs",2000},{"offset",0},{"tolerance",0}},"操作员"));
        for(int stage=0;stage<6;++stage){QTRY_COMPARE(t.gi.size(),4);QCOMPARE(engine.snapshot().value("stage").toInt(),stage);const auto requests=t.gi;
            for(auto it=requests.cbegin();it!=requests.cend();++it){for(int i=0;i<2;++i)emit t.interrogationYxReceived(it.key(),it.value(),i+1,(stage==2*i+1)!=(i==1),0,{});emit t.interrogationFinished(it.key(),it.value(),true,{});}}
        QTRY_VERIFY(!engine.active());QCOMPARE(saved.value("state").toString(),QString("COMPLETED"));QCOMPARE(t.strategyValues,QVector<bool>({false,false,true,false,true,false}));
        auto invalid=points;auto point=invalid[0].toMap();point["inverted"]="wrong";invalid[0]=point;
        QVERIFY(!StationSequence::validate(invalid,t.channels,{{"kind","YX"},{"holdMs",10},{"timeoutMs",2000}}).isEmpty());
    }
    void fullSequence_data() {
        QTest::addColumn<QString>("kind");QTest::newRow("communication")<<QString("COMM");QTest::newRow("measurement")<<QString("YC");
    }
    void fullSequence() {
        QFETCH(QString,kind);FakeTransport t;t.channels=fourChannels();t.receiverConnected=kind!="COMM";
        QVariantList points;for(int i=1;i<=2;++i)points.append(QVariantMap{{"mappingId",i},{"type",kind=="COMM"?1:2},{"ioa",i},{"pointNo",i},{"ratio",2.0},{"reference",kind=="COMM"?QString("Gate.LD0.IED%1.netAErr").arg(i):QString("IED%1/measurement").arg(i)}});
        QVariantMap saved;StationSequence engine(&t,[&](const QVariantMap& v){saved=v;return QString();});
        const QVariantMap settings{{"kind",kind},{"holdMs",10},{"timeoutMs",2000},{"offset",0.99},{"tolerance",0.01}};
        QVERIFY(engine.start(points,t.channels,settings,"操作员"));
        for(int stage=0;stage<4;++stage){
            QTRY_COMPARE(t.gi.size(),4);QCOMPARE(engine.snapshot().value("stage").toInt(),stage);
            const auto requests=t.gi;
            for(auto it=requests.cbegin();it!=requests.cend();++it){
                for(int i=1;i<=2;++i){const double value=kind=="COMM"?(i>stage?1:0):(i<=stage?i+0.99:0);
                    if(kind=="COMM")emit t.interrogationYxReceived(it.key(),it.value(),i,value!=0,0,{});
                    else emit t.interrogationYcReceived(it.key(),it.value(),i,value,0,{});
                }
                emit t.interrogationFinished(it.key(),it.value(),true,{});
            }
        }
        QTRY_VERIFY(!engine.active());QCOMPARE(saved.value("state").toString(),QString("COMPLETED"));
        QCOMPARE(t.numericValues.size(),4);
        if(kind=="COMM")QCOMPARE(t.strategyValues,QVector<bool>({true,true,false,false}));
        else {QCOMPARE(t.numericValues[0].toDouble(),0.0);QCOMPARE(t.numericValues[2].toDouble(),1.99/2);QCOMPARE(t.numericValues[3].toDouble(),2.99/2);}
        QVERIFY(!engine.start(points,t.channels,settings,"操作员",saved));
    }
    void sequenceRejects_data() {
        QTest::addColumn<QString>("failure");for(const auto& name:{"missing","quality","wrong","nan","failedGi","oldRequest","disconnect","holding","timeout","save","stop"})QTest::newRow(name)<<QString(name);
    }
    void sequenceRejects() {
        QFETCH(QString,failure);FakeTransport t;t.channels=fourChannels();bool failSave=false;QVariantMap saved;
        const QVariantList points{QVariantMap{{"mappingId",1},{"type",2},{"ioa",1},{"pointNo",1},{"ratio",1.0},{"reference","IED/measurement"}}};
        const QVariantMap settings{{"kind","YC"},{"holdMs",30},{"timeoutMs",100},{"offset",0.99},{"tolerance",0.01}};
        StationSequence engine(&t,[&](const QVariantMap& v){if(failSave)return QString("disk failure");saved=v;return QString();});
        QVERIFY(engine.start(points,t.channels,settings,"操作员"));QTRY_COMPARE(t.gi.size(),4);const auto requests=t.gi;
        if(failure=="disconnect"){t.serverRunning=false;emit t.channelStateChanged();}
        else if(failure=="stop")engine.stop();
        else if(failure=="timeout"){}
        else if(failure=="save"){failSave=true;engine.stop();QVERIFY(engine.active());QVERIFY(engine.failedSave());failSave=false;engine.retrySave();}
        else {
            for(auto it=requests.cbegin();it!=requests.cend() && engine.active();++it){
                if(failure!="missing")emit t.interrogationYcReceived(it.key(),failure=="oldRequest"?it.value()+100:it.value(),1,
                    failure=="wrong"?1:failure=="nan"?std::numeric_limits<double>::quiet_NaN():0,failure=="quality"?0x80:0,{});
                emit t.interrogationFinished(it.key(),it.value(),failure!="failedGi",{});
            }
            if(failure=="holding")emit t.channelYcReceived(0,1,5,0,{});
        }
        QTRY_VERIFY(!engine.active());QCOMPARE(saved.value("state").toString(),QString("INTERRUPTED"));QCOMPARE(t.numericValues.size(),1);
    }
    void sequenceResumeAndValidation() {
        FakeTransport t;t.channels=fourChannels();QVariantMap saved;
        const QVariantList points{QVariantMap{{"mappingId",1},{"type",2},{"ioa",1},{"pointNo",1},{"ratio",1.0},{"reference","IED/measurement"}}};
        const QVariantMap settings{{"kind","YC"},{"holdMs",10},{"timeoutMs",2000},{"offset",0.99},{"tolerance",0.01}};
        StationSequence engine(&t,[&](const QVariantMap& v){saved=v;return QString();});
        QVERIFY(engine.start(points,t.channels,settings,"操作员"));
        for(int stage=0;stage<2;++stage){QTRY_COMPARE(t.gi.size(),4);const auto requests=t.gi;for(auto it=requests.cbegin();it!=requests.cend();++it){emit t.interrogationYcReceived(it.key(),it.value(),1,stage?1.99:0,0,{});emit t.interrogationFinished(it.key(),it.value(),true,{});}}
        QTRY_COMPARE(engine.snapshot().value("stage").toInt(),2);engine.stop();QVERIFY(!engine.active());const auto previous=saved;
        auto altered=settings;altered["offset"]=2;QVERIFY(!engine.start(points,t.channels,altered,"操作员",previous));
        QVERIFY(engine.start(points,t.channels,settings,"操作员",previous));QTRY_COMPARE(t.numericValues.size(),3);QCOMPARE(t.numericValues.last().toDouble(),1.99);
        QTRY_COMPARE(t.gi.size(),4);QCOMPARE(engine.snapshot().value("stage").toInt(),1);engine.stop();
        auto duplicate=points;duplicate.append(points.first());QVERIFY(!StationSequence::validate(duplicate,t.channels,settings).isEmpty());
        auto bad=points;auto p=bad[0].toMap();p["ratio"]=0;bad[0]=p;QVERIFY(!StationSequence::validate(bad,t.channels,settings).isEmpty());
        altered=settings;altered["offset"]=std::numeric_limits<double>::infinity();QVERIFY(!StationSequence::validate(points,t.channels,altered).isEmpty());
        altered=settings;altered["kind"]="COMM";QVERIFY(!StationSequence::validate(points,t.channels,altered).isEmpty());
    }
    void sequenceStopSettlesActualUpdate() {
        FakeTransport t;t.channels=fourChannels();t.autoAck=false;QVariantMap saved;
        const QVariantList points{QVariantMap{{"mappingId",1},{"type",1},{"ioa",1},{"pointNo",1},{"ratio",1.0},{"reference","Gate.LD0.IED.netAErr"}}};
        const QVariantMap settings{{"kind","COMM"},{"holdMs",10},{"timeoutMs",2000},{"offset",0},{"tolerance",0}};
        StationSequence engine(&t,[&](const QVariantMap& v){saved=v;return QString();});
        QVERIFY(engine.start(points,t.channels,settings,"操作员"));engine.stop();QVERIFY(engine.active());QCOMPARE(t.cancelled,1);
        emit t.updateFinished(1,PointMatchTransport::UpdateResult::Updated);QVERIFY(!engine.active());QCOMPARE(saved.value("state").toString(),QString("INTERRUPTED"));QVERIFY(t.gi.isEmpty());
    }
    void sequencePageStoreAndReport_data() {
        QTest::addColumn<QString>("kind");QTest::newRow("communication")<<QString("COMM");QTest::newRow("measurement")<<QString("YC");
    }
    void sequenceSoeCapturesSpontaneousAcrossAllChannels(){
        ProjectFixture f;QVERIFY(configure(f));auto source=StationRemoteCheckRepository::read(f.directory.path());
        PointMappingRecord target;for(const auto &p:source.rows)if(source.ordinaryYxMappingIds.contains(p.id)){target=p;break;}QVERIFY(target.id>0);
        QSqlQuery q(f.db);QVERIFY(q.exec(QString("INSERT INTO master_point(project_id,master_point_no,name,point_type,ioa) VALUES(1,1,'断路器1',1,%1)").arg(target.rcdPointNo)));
        q.prepare("UPDATE point_mapping SET master_point_id=(SELECT id FROM master_point LIMIT 1) WHERE id=?");q.addBindValue(target.id);QVERIFY(q.exec());
        FakeTransport transport;transport.channels=fourChannels();ImportPageState imports;imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());QVERIFY(selectOnlyPoint(page,1,target.rcdPointName));
        page.startSequence("YX",10,2000,0,0);QVERIFY2(page.running(),qPrintable(page.message()));
        auto *backend=qobject_cast<BackendVerificationState*>(page.backend());QTRY_VERIFY(backend->strictSoe());QTRY_VERIFY(backend->capturing());
        const quint32 ioa=StationRemoteCheckPolicy::protocolIoa(target);
        for(int stage=0;stage<4;++stage){
            QTRY_COMPARE(transport.gi.size(),4);const auto gi=transport.gi;
            for(auto it=gi.cbegin();it!=gi.cend();++it){
                PointMatchSoeSample raw;raw.channel=it.key();raw.ioa=ioa;raw.value=stage==1;raw.typeId=30;raw.cause=20;
                raw.hasFullTimestamp=true;raw.sourceTime=QDateTime::currentDateTime();raw.receivedTime=raw.sourceTime;
                emit transport.soeSampleReceived(raw);
                if(stage==1 || stage==2){raw.cause=3;emit transport.soeSampleReceived(raw);}
                emit transport.interrogationYxReceived(it.key(),it.value(),ioa,stage==1,0,{});
                emit transport.interrogationFinished(it.key(),it.value(),true,{});
            }
        }
        QTRY_VERIFY(!page.busy());QVERIFY(!backend->capturing());QVERIFY(!backend->persistenceFailed());
        QString error;const auto batch=YxBatchStore::read(f.directory.path(),{},&error);QVERIFY(error.isEmpty());QCOMPARE(batch.value("state").toString(),QString("COMPLETED"));
        const auto capture=BackendVerificationRepository::readSoe(f.directory.path(),"STATION_SEQUENCE",batch.value("runId").toString());
        QVERIFY2(capture.error.isEmpty(),qPrintable(capture.error));QCOMPARE(capture.state,QString("CAPTURED"));QCOMPARE(capture.master.size(),8);
        QSet<int> channels;for(const auto &event:capture.master){channels.insert(event.channel);QCOMPARE(event.cause,3);QVERIFY(event.hasFullTimestamp);QVERIFY(event.captureStartedAt.isValid());}
        QCOMPARE(channels.size(),4);
    }
    void sequencePageStoreAndReport() {
        QFETCH(QString,kind);ProjectFixture f;QVERIFY(configure(f));QSqlQuery q(f.db);
        if(kind=="COMM")QVERIFY(q.exec("UPDATE rcd_point SET reference='Gate.LD0.IED1.netAErr' WHERE point_type=1 AND point_no=(SELECT MIN(point_no) FROM rcd_point WHERE point_type=1)"));
        if(kind=="YC") {
            QVERIFY(q.exec("INSERT INTO scd_point(project_id,ied_id,point_type,fc,reference,ied_name) SELECT 1,id,2,'MX','IED1LD0/MMXU1.A.mag.f','IED1' FROM ied WHERE name='IED1'"));
            QVERIFY(q.exec("UPDATE point_mapping SET scd_point_id=(SELECT MAX(id) FROM scd_point),mapping_status='AUTO' WHERE rcd_point_id=(SELECT id FROM rcd_point WHERE point_type=2)"));
        }
        auto source=StationRemoteCheckRepository::read(f.directory.path());QVERIFY(source.error.isEmpty());PointMappingRecord target;
        for(const auto& p:source.rows)if(kind=="COMM"?source.communicationMappingIds.contains(p.id):(p.rcdPointType==2 && p.scdPointId>0)){target=p;break;}QVERIFY(target.id>0);
        if(kind=="COMM"){q.prepare("UPDATE point_mapping SET scd_point_id=NULL WHERE id=?");q.addBindValue(target.id);QVERIFY(q.exec());}
        FakeTransport t;t.channels=fourChannels();t.receiverConnected=kind!="COMM";ImportPageState imports;imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        SimulationPageState page(&imports,nullptr,&t);page.reload();QTRY_VERIFY(page.ready());page.filter(kind=="COMM"?1:2,"ALL","",false);
        page.startSequence(kind,10,2000,0.99,0.01);QVERIFY2(page.running(),qPrintable(page.message()));
        const auto ioa=StationRemoteCheckPolicy::protocolIoa(target);
        for(int stage=0;stage<3;++stage){QTRY_COMPARE(t.gi.size(),4);const auto requests=t.gi;
            for(auto it=requests.cbegin();it!=requests.cend();++it){
                if(kind=="COMM")emit t.interrogationYxReceived(it.key(),it.value(),ioa,stage==0,0,{});
                else emit t.interrogationYcReceived(it.key(),it.value(),ioa,stage?target.rcdPointNo+0.99:0,0,{});
                emit t.interrogationFinished(it.key(),it.value(),true,{});
            }
        }
        QTRY_VERIFY(!page.busy());QVERIFY2(!page.strategySaveFailed(),qPrintable(page.message()));
        QString error;const auto saved=YxBatchStore::read(f.directory.path(),{},&error);QVERIFY(error.isEmpty());QCOMPARE(saved.value("state").toString(),QString("COMPLETED"));
        const int count=f.scalar("SELECT COUNT(*) FROM station_yx_batch").toInt();QVERIFY(YxBatchStore::save(f.directory.path(),saved).isEmpty());QCOMPARE(f.scalar("SELECT COUNT(*) FROM station_yx_batch").toInt(),count);
        auto next=saved;next["revision"]=saved.value("revision").toInt()+1;auto changed=next;auto settings=next.value("sequence").toMap();settings["offset"]=2;changed["sequence"]=settings;
        QVERIFY(!YxBatchStore::save(f.directory.path(),changed).isEmpty());
        QVERIFY(q.exec("CREATE TRIGGER reject_sequence BEFORE INSERT ON point_acceptance_record BEGIN SELECT RAISE(ABORT,'injected'); END"));
        next["state"]="INTERRUPTED";QVERIFY(!YxBatchStore::save(f.directory.path(),next).isEmpty());QCOMPARE(f.scalar("SELECT COUNT(*) FROM station_yx_batch").toInt(),count);
        const auto report=PointMatchReportReader::read(f.directory.path());QVERIFY2(report.error.isEmpty(),qPrintable(report.error));bool found=false;
        for(const auto& row:report.data.rows)if(row.sent==(kind=="COMM"?QStringLiteral("通讯中断"):QStringLiteral("遥测自动"))){found=true;QCOMPARE(row.status,QString("PASS"));QVERIFY(row.channelResults.contains(saved.value("runId").toString()));QVERIFY(row.channelResults.contains("requestId"));}QVERIFY(found);
        const auto xlsx=f.source.filePath("sequence.xlsx");QVERIFY(ReportExcelWriter::write(report.data,xlsx,&error));QVERIFY(ReportPdfWriter::write(report.data,f.source.filePath("sequence.pdf"),&error));QXlsx::Document book(xlsx);QVERIFY(book.load());QVERIFY(book.selectSheet("自动策略过程"));QVERIFY(book.dimension().lastRow()>3);
    }
    void sequenceAtomicWholeSetRollback() {
        ProjectFixture f;QVERIFY(configure(f));const auto source=StationRemoteCheckRepository::read(f.directory.path());QVariantList points;
        for(const auto& p:source.rows)if(source.ordinaryYxMappingIds.contains(p.id))points.append(QVariantMap{{"mappingId",p.id},{"type",1},{"ioa",p.rcdPointNo},{"pointNo",p.rcdPointNo},{"ratio",1.0},{"reference",QString("Gate.LD0.IED%1.netAErr").arg(p.id)}});
        QCOMPARE(points.size(),2);QSqlQuery q(f.db);QVERIFY(q.exec(QString("CREATE TRIGGER reject_second BEFORE INSERT ON point_acceptance_record WHEN NEW.mapping_id=%1 BEGIN SELECT RAISE(ABORT,'second point'); END").arg(points[1].toMap().value("mappingId").toInt())));
        FakeTransport t;t.channels=fourChannels();StationSequence engine(&t,[&](const QVariantMap& v){return YxBatchStore::save(f.directory.path(),v);});
        QVERIFY(engine.start(points,t.channels,{{"kind","COMM"},{"holdMs",10},{"timeoutMs",2000},{"offset",0},{"tolerance",0}},"操作员"));
        QVERIFY(engine.failedSave());QVERIFY(engine.active());QVERIFY(t.numericValues.isEmpty());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM station_yx_batch").toInt(),0);QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt(),0);
        QVERIFY(q.exec("DROP TRIGGER reject_second"));engine.retrySave();QVERIFY(!engine.active());QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt(),4);
    }
    void sequenceFinalDetectsRegression() {
        FakeTransport t;t.channels=fourChannels();QVariantMap saved;
        const QVariantList points{QVariantMap{{"mappingId",1},{"type",2},{"ioa",1},{"pointNo",1},{"ratio",1.0},{"reference","IED/measurement"}}};
        const QVariantMap settings{{"kind","YC"},{"holdMs",10},{"timeoutMs",2000},{"offset",0.99},{"tolerance",0.01}};
        StationSequence engine(&t,[&](const QVariantMap& v){saved=v;return QString();});QVERIFY(engine.start(points,t.channels,settings,"操作员"));
        for(int stage=0;stage<2;++stage){QTRY_COMPARE(t.gi.size(),4);const auto requests=t.gi;for(auto it=requests.cbegin();it!=requests.cend();++it){emit t.interrogationYcReceived(it.key(),it.value(),1,stage?1.99:0,0,{});emit t.interrogationFinished(it.key(),it.value(),true,{});}}
        QTRY_COMPARE(engine.snapshot().value("stage").toInt(),2);QTRY_COMPARE(t.gi.size(),4);
        emit t.interrogationYcReceived(3,t.gi.value(3),1,0,0,{});QVERIFY(!engine.active());QCOMPARE(saved.value("state").toString(),QString("INTERRUPTED"));
    }
    void rcdPolarityImport_data() {
        QTest::addColumn<QString>("token");QTest::addColumn<int>("expected");
        QTest::newRow("positive")<<QString("Positive")<<0;QTest::newRow("negative")<<QString("Negative")<<1;
        QTest::newRow("zero")<<QString("0")<<0;QTest::newRow("one")<<QString("1")<<1;
        QTest::newRow("case")<<QString("negative")<<1;
        for(const auto& bad:{"NULL","2","-1","bad"})QTest::newRow(bad)<<QString(bad)<<-1;
    }
    void rcdPolarityImport() {
        QFETCH(QString,token);QFETCH(int,expected);ProjectFixture f;QVERIFY(configure(f));
        QFile source(f.rcd());QVERIFY(source.open(QIODevice::ReadOnly));auto data=source.readAll();source.close();data.replace("Positive",token.toUtf8());
        const auto path=f.write("polarity.rcd",data);const auto prepared=EngineeringImportTask::prepare(f.directory.path(),path,2);
        if(expected<0){QVERIFY(!prepared.isValid());QCOMPARE(f.scalar("SELECT SUM(negative) FROM rcd_point WHERE point_type=1").toInt(),0);return;}
        QVERIFY(prepared.isValid());QVERIFY(EngineeringImportTask::commit(prepared.prepared,{}, {0,0,0,0}).committed);
        QCOMPARE(f.scalar("SELECT SUM(negative) FROM rcd_point WHERE point_type=1").toInt(),2*expected);
        const auto snapshot=StationRemoteCheckRepository::read(f.directory.path());QVERIFY(snapshot.error.isEmpty());
        QCOMPARE(snapshot.invertedYxMappingIds.size(),expected?2:0);QCOMPARE(snapshot.ordinaryYxMappingIds.size(),2);
    }
    void invertedSequenceAndGuards() {
        FakeTransport transport;transport.channels=fourChannels();auto basis=strategyBasis();basis["inverted"]=true;
        YxStrategy engine(&transport,[](const QVariantMap&){return QString();});
        QVERIFY(engine.start(basis,transport.channels,10,2000,"操作员"));
        for(int stage=0;stage<3;++stage) {
            QTRY_COMPARE(transport.strategyValues.size(),stage+1);QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
            QCOMPARE(transport.strategyValues[stage],stage==1);
            for(int c=0;c<4;++c)emit transport.channelYxReceived(c,1,stage==1,0,{});
            QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
            for(int c=0;c<3;++c)emit transport.channelYxReceived(c,1,stage!=1,0,{});
            QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
            emit transport.channelYxReceived(3,1,stage!=1,0,{});
        }
        QTRY_VERIFY(!engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("PASS"));
        QVERIFY(engine.snapshot().value("actionTime").toString().isEmpty());QVERIFY(engine.snapshot().value("resetTime").toString().isEmpty());
        QVERIFY(YxStrategyStore::evidence(engine.snapshot()).contains("104 期望输出 1→0→1"));
        basis["inverted"]="invalid";QVERIFY(!YxStrategy::validate(basis,transport.channels,10,2000).isEmpty());
        basis=compositeBasis();basis["inverted"]=true;QVERIFY(!YxStrategy::validate(basis,transport.channels,10,2000).isEmpty());
        QCOMPARE(transport.strategyValues.size(),3);
    }
    void invertedHoldingRejectsRebound() {
        FakeTransport transport;transport.channels=fourChannels();auto basis=strategyBasis();basis["inverted"]=true;
        YxStrategy engine(&transport,[](const QVariantMap&){return QString();});QVERIFY(engine.start(basis,transport.channels,1000,2000,"操作员"));
        QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        for(int c=0;c<4;++c)emit transport.channelYxReceived(c,1,true,0,{});
        QCOMPARE(engine.snapshot().value("state").toString(),QString("HOLDING"));emit transport.channelYxReceived(0,1,false,0,{});
        QVERIFY(!engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("INTERRUPTED"));QCOMPARE(transport.strategyValues.size(),1);
    }
    void invertedPageResumeAndReport() {
        ProjectFixture f;QVERIFY(configure(f));QSqlQuery q(f.db);QVERIFY(q.exec("UPDATE rcd_point SET negative=1 WHERE point_type=1 AND point_no=7"));
        FakeTransport transport;transport.channels=fourChannels();ImportPageState imports;imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());page.filter(1,"ALL","",false);QCOMPARE(page.table()->rowCount(),2);QVERIFY(page.canStart());
        page.startStrategy(10,2000);QVERIFY2(page.running(),qPrintable(page.message()));QTRY_COMPARE(transport.strategyValues.size(),1);QTest::qWait(10);page.stop();QTRY_VERIFY(!page.busy());
        const auto runId=page.strategyBatches()[0].toMap().value("runId").toString();QVERIFY(!runId.isEmpty());
        QVERIFY(q.exec("UPDATE rcd_point SET negative=0 WHERE point_type=1"));page.reload();QTRY_VERIFY(page.ready());
        page.resumeStrategyBatch(runId);QVERIFY(!page.running());QCOMPARE(transport.strategyValues.size(),1);
        QVERIFY(q.exec("UPDATE rcd_point SET negative=1 WHERE point_type=1 AND point_no=7"));page.reload();QTRY_VERIFY(page.ready());page.resumeStrategyBatch(runId);QVERIFY(page.running());
        int writes=1;for(int ioa:{3,7})for(int stage=0;stage<3;++stage) {
            ++writes;QTRY_COMPARE(transport.strategyValues.size(),writes);QTest::qWait(10);
            for(int c=0;c<4;++c)emit transport.channelYxReceived(c,ioa,(stage==1)!=(ioa==7),0,{});
        }
        QTRY_VERIFY(!page.busy());QVERIFY(!page.strategySaveFailed());
        const auto report=PointMatchReportReader::read(f.directory.path());QVERIFY(report.error.isEmpty());QCOMPARE(report.data.rows.size(),2);
        for(const auto& row:report.data.rows){
            QCOMPARE(row.status,QString("PASS"));QCOMPARE(row.channelResults.contains("RCD 极性：取反"),row.ioa==7);
            QCOMPARE(row.actionTime.isEmpty(),row.ioa==7);QCOMPARE(row.resetTime.isEmpty(),row.ioa==7);
        }
        QString error;QVERIFY(ReportExcelWriter::write(report.data,f.source.filePath("inverted.xlsx"),&error));
        QVERIFY(ReportPdfWriter::write(report.data,f.source.filePath("inverted.pdf"),&error));
    }
    void compositeTruthTables_data() {
        QTest::addColumn<QString>("expression");QTest::addColumn<QString>("expected");
        QTest::newRow("or")<<QString("A|B")<<QString("01110");
        QTest::newRow("and")<<QString("A&&B")<<QString("00100");
        QTest::newRow("not")<<QString("!A&B")<<QString("00010");
        QTest::newRow("equal")<<QString("(A=0)||(B!=1)")<<QString("11011");
    }
    void compositeTruthTables() {
        QFETCH(QString,expression);QFETCH(QString,expected);QString error;
        const auto plan=YxCompositePolicy::stages(compositeDefinition(expression),&error);QVERIFY2(error.isEmpty(),qPrintable(error));QCOMPARE(plan.size(),5);
        for(int i=0;i<plan.size();++i){QCOMPARE(plan[i].toMap().value("expected").toBool(),expected[i]=='1');QCOMPARE(plan[i].toMap().value("writes").toList().size(),i==0?2:1);}
        QCOMPARE(plan.last().toMap().value("values").toList(),QVariantList({false,false}));
    }
    void compositeOutputPolarity() {
        QString error;
        for(const auto& expression:{"A|B","A&B","!A&B","(A=0)||(B!=1)"}) {
            auto definition=compositeDefinition(expression);const auto positive=YxCompositePolicy::stages(definition,&error);QVERIFY(error.isEmpty());
            definition["inverted"]=true;const auto negative=YxCompositePolicy::stages(definition,&error);QVERIFY(error.isEmpty());
            QCOMPARE(positive.size(),negative.size());
            for(int i=0;i<positive.size();++i) {
                const auto p=positive[i].toMap(),n=negative[i].toMap();
                QCOMPARE(n.value("expected").toBool(),!p.value("expected").toBool());
                QCOMPARE(n.value("formulaValue"),p.value("formulaValue"));QCOMPARE(n.value("writes"),p.value("writes"));QCOMPARE(n.value("values"),p.value("values"));
            }
        }
        auto bad=compositeDefinition();bad["inverted"]="false";QVERIFY(YxCompositePolicy::stages(bad,&error).isEmpty());QVERIFY(!error.isEmpty());
        auto nested=compositeDefinition();nested["expressions"]=QVariantMap{{"DST1","DST2|B"},{"DST2","!A"}};nested["inverted"]=true;
        const auto plan=YxCompositePolicy::stages(nested,&error);QVERIFY(error.isEmpty());
        const QList<bool> expected{false,true,false,false,false};
        for(int i=0;i<expected.size();++i)QCOMPARE(plan[i].toMap().value("expected").toBool(),expected[i]);
    }
    void invertedCompositeRejectsUninvertedFeedback() {
        FakeTransport transport;transport.channels=fourChannels();auto basis=compositeBasis();auto definition=basis.value("composite").toMap();definition["inverted"]=true;basis["composite"]=definition;
        YxStrategy engine(&transport,[](const QVariantMap&){return QString();});QVERIFY(engine.start(basis,transport.channels,10,2000,"操作员"));
        QTRY_COMPARE(transport.gi.size(),4);transport.giFeedback(0,false);
        QVERIFY(!engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("INTERRUPTED"));QCOMPARE(transport.strategyValues.size(),2);
    }
    void compositeRejectsUnsupportedAndBounds() {
        QString error;
        for(const auto& expression:{"A+B","A>0","A^B","A|MISSING","A||","A(B)","A=2","~A","A=B=1",""}) {
            QVERIFY(YxCompositePolicy::stages(compositeDefinition(expression),&error).isEmpty());QVERIFY(!error.isEmpty());
        }
        auto def=compositeDefinition();def["expressions"]=QVariantMap{{"DST1","DST2|B"},{"DST2","A&!B"}};
        const auto nested=YxCompositePolicy::stages(def,&error);QVERIFY(error.isEmpty());QCOMPARE(nested.size(),5);
        def["expressions"]=QVariantMap{{"DST1","DST2"},{"DST2","DST1"}};QVERIFY(YxCompositePolicy::stages(def,&error).isEmpty());
        def=compositeDefinition();QVariantList inputs;QStringList aliases;
        for(int i=0;i<7;++i){const auto a=QString("X%1").arg(i);aliases<<a;inputs.append(QVariantMap{{"alias",a},{"reference",QString("IED/input%1").arg(i)}});}
        def["inputs"]=inputs;def["expressions"]=QVariantMap{{"DST1",aliases.join('|')}};QVERIFY(YxCompositePolicy::stages(def,&error).isEmpty());
        inputs.removeLast();aliases.removeLast();def["inputs"]=inputs;def["expressions"]=QVariantMap{{"DST1",aliases.join('|')}};
        const auto all=YxCompositePolicy::stages(def,&error);QVERIFY(error.isEmpty());QCOMPARE(all.size(),65);
        QSet<QString> seen;for(int i=0;i<64;++i){QString bits;for(const auto& v:all[i].toMap().value("values").toList())bits+=v.toBool()?'1':'0';seen.insert(bits);}QCOMPARE(seen.size(),64);
        inputs[1]=inputs[0];def["inputs"]=inputs;QVERIFY(YxCompositePolicy::stages(def,&error).isEmpty());
    }
    void compositeFourChannelExecution() {
        FakeTransport transport;transport.channels=fourChannels();YxStrategy engine(&transport,[](const QVariantMap&){return QString();});
        const auto basis=compositeBasis();QString error;const auto plan=YxCompositePolicy::stages(basis.value("composite").toMap(),&error);
        QVERIFY(engine.start(basis,transport.channels,10,2000,"操作员"));int writes=0;
        for(int i=0;i<plan.size();++i) {
            writes+=plan[i].toMap().value("writes").toList().size();QTRY_COMPARE(transport.strategyValues.size(),writes);
            QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));QCOMPARE(engine.snapshot().value("stage").toInt(),i);
            const bool expected=plan[i].toMap().value("expected").toBool();
            for(int c=0;c<3;++c)transport.giFeedback(c,expected);
            QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));transport.giFeedback(3,expected);
        }
        QTRY_VERIFY(!engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("PASS"));QCOMPARE(writes,6);
        QVERIFY(engine.snapshot().value("actionTime").toString().isEmpty());QVERIFY(engine.snapshot().value("resetTime").toString().isEmpty());
        const auto evidence=YxStrategyStore::evidence(engine.snapshot());QVERIFY(evidence.contains("合成根"));QVERIFY(evidence.contains("期望输出"));
        QCOMPARE(YxStrategyStore::strategyName(engine.snapshot()),QString("合成逻辑"));
    }
    void compositeMonitorsDuringGi_data() {
        QTest::addColumn<bool>("completed");QTest::addColumn<int>("fault");
        for(bool completed:{false,true})for(int fault:{0,1,2})
            QTest::newRow(qPrintable(QString("%1-%2").arg(completed).arg(fault)))<<completed<<fault;
    }
    void compositeMonitorsDuringGi() {
        QFETCH(bool,completed);QFETCH(int,fault);
        FakeTransport t;t.channels=fourChannels();YxStrategy engine(&t,[](const QVariantMap&){return QString();});
        QVERIFY(engine.start(compositeBasis(),t.channels,10,2000,"operator"));
        QTRY_COMPARE(t.gi.size(),4);
        emit t.channelYxReceived(0,1,true,0,{});QVERIFY(engine.active());
        emit t.interrogationYxReceived(0,t.gi[0],1,false,0,{});
        if(completed)emit t.interrogationFinished(0,t.gi[0],true,{});
        emit t.channelYxReceived(0,1,fault==1,fault==2?0x80:0,{});
        if(fault){QVERIFY(!engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("INTERRUPTED"));}
        else {
            QVERIFY(engine.active());
            if(!completed)emit t.interrogationFinished(0,t.gi[0],true,{});
            for(int c=1;c<4;++c)t.giFeedback(c,false);
            QCOMPARE(engine.snapshot().value("state").toString(),QString("HOLDING"));engine.stop();
        }
    }
    void compositeInterrogationFailures_data() {
        QTest::addColumn<QString>("failure");
        for(const auto &v:{"missing","rejected","protocol","quality","wrong","timeout","stop","save"})QTest::newRow(v)<<QString(v);
    }
    void compositeInterrogationFailures() {
        QFETCH(QString,failure);FakeTransport transport;transport.channels=fourChannels();bool failSave=false;
        YxStrategy engine(&transport,[&](const QVariantMap&){return failSave?QString("save failed"):QString();});
        if(failure=="rejected")transport.rejectedGi=2;
        QVERIFY(engine.start(compositeBasis(),transport.channels,10,failure=="timeout"?50:1000,"操作员"));
        QTRY_COMPARE(transport.strategyValues.size(),2);
        if(failure!="rejected")QTRY_COMPARE(transport.gi.size(),4);
        if(failure=="missing")emit transport.interrogationFinished(0,transport.gi[0],true,{});
        if(failure=="protocol")emit transport.interrogationFinished(0,transport.gi[0],false,"negative confirmation");
        if(failure=="quality")transport.giFeedback(0,false,0x80);
        if(failure=="wrong")transport.giFeedback(0,true);
        if(failure=="stop")engine.stop();
        if(failure=="save") {
            failSave=true;transport.giFeedback(0,false);QVERIFY(engine.failedSave());QVERIFY(transport.gi.isEmpty());
            failSave=false;engine.retrySave();
        }
        QTRY_VERIFY(!engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("INTERRUPTED"));
        QVERIFY(transport.gi.isEmpty());QCOMPARE(transport.strategyValues.size(),2);
    }
    void compositeRequiresRequestAndCompletion() {
        FakeTransport transport;transport.channels=fourChannels();YxStrategy engine(&transport,[](const QVariantMap&){return QString();});
        QVERIFY(engine.start(compositeBasis(),transport.channels,10,2000,"操作员"));QTRY_COMPARE(transport.gi.size(),4);
        for(int c=0;c<4;++c) {
            emit transport.channelYxReceived(c,1,false,0,{});
            emit transport.interrogationYxReceived(c,9999,1,false,0,{});
            emit transport.interrogationFinished(c,9999,true,{});
        }
        QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        for(int c=0;c<4;++c)emit transport.interrogationYxReceived(c,transport.gi[c],1,false,0,{});
        QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        const auto old=transport.gi;
        for(int c=0;c<4;++c)emit transport.interrogationFinished(c,old[c],true,{});
        QCOMPARE(engine.snapshot().value("state").toString(),QString("HOLDING"));
        QTRY_COMPARE(engine.snapshot().value("stage").toInt(),1);QTRY_COMPARE(transport.gi.size(),4);
        for(int c=0;c<4;++c){emit transport.interrogationYxReceived(c,old[c],1,true,0,{});emit transport.interrogationFinished(c,old[c],true,{});}
        QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));engine.stop();
    }
    void compositePartialWritesAndFreshOutput() {
        FakeTransport transport;transport.channels=fourChannels();transport.autoAck=false;
        YxStrategy engine(&transport,[](const QVariantMap&){return QString();});const auto basis=compositeBasis();
        transport.unavailableReference="IED/LD0/GGIO1.Ind2";QVERIFY(!engine.start(basis,transport.channels,10,1000,"操作员"));QCOMPARE(transport.strategyValues.size(),0);
        transport.unavailableReference.clear();QVERIFY(engine.start(basis,transport.channels,10,1000,"操作员"));
        for(int c=0;c<4;++c)emit transport.channelYxReceived(c,1,false,0,{});
        emit transport.updateFinished(1,PointMatchTransport::UpdateResult::Updated);QCOMPARE(transport.strategyValues.size(),2);
        for(int c=0;c<4;++c)emit transport.channelYxReceived(c,1,false,0,{});
        emit transport.updateFinished(2,PointMatchTransport::UpdateResult::Updated);
        QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING")); // 初始化中收到的旧反馈不能作为组合证据
        engine.stop();QVERIFY(!engine.active());QCOMPARE(transport.strategyValues.size(),2);
        QVERIFY(engine.start(basis,transport.channels,10,1000,"操作员",engine.snapshot()));
        emit transport.updateFinished(3,PointMatchTransport::UpdateResult::Updated);engine.stop();QVERIFY(engine.active());
        emit transport.updateFinished(4,PointMatchTransport::UpdateResult::Cancelled);QVERIFY(!engine.active());QCOMPARE(transport.strategyValues.size(),4);
        QVERIFY(!engine.start(basis,transport.channels,10,1000,"操作员",{},{{"delayMs",100},{"toleranceMs",10},{"skewMs",20}}));
    }
    void compositeImportPageResumeAndReport_data() {
        QTest::addColumn<bool>("inverted");QTest::newRow("positive")<<false;QTest::newRow("negative")<<true;
    }
    void compositeImportPageResumeAndReport() {
        QFETCH(bool,inverted);
        ProjectFixture f;QVERIFY(configure(f));
        const auto path=f.write("composite.rcd",QStringLiteral("<!Entity=RCD>\n<合并计算参与量信息>\n@ sn reference des alias\n"
            "# 1 IED1LD0/GGIO1$ST$Ind$stVal 信号A A\n# 2 IED2LD0/GGIO1$ST$Ind$stVal 信号B B\n</合并计算参与量信息>\n"
            "<合并计算生成量>\n@ sn merge_des data_id alias expression type private\n# 1 合成 DST1 NULL A|B YX NULL\n</合并计算生成量>\n"
            "<遥信转发信息>\n@ sn yxNo reference des alias type negative timeTag priv\n# 1 1 DST1 合成 NULL SinglePoint %1 true NULL\n</遥信转发信息>\n").arg(inverted?"Negative":"Positive").toUtf8());
        const auto prepared=EngineeringImportTask::prepare(f.directory.path(),path,2);QVERIFY(prepared.isValid());
        QVERIFY(EngineeringImportTask::commit(prepared.prepared,{}, {0,0,0,0}).committed);
        const auto snapshot=StationRemoteCheckRepository::read(f.directory.path());QVERIFY2(snapshot.error.isEmpty(),qPrintable(snapshot.error));QCOMPARE(snapshot.composites.size(),1);
        const int id=snapshot.composites.firstKey();QVERIFY(id>0);QCOMPARE(snapshot.composites.value(id).value("inputs").toList().size(),2);
        QCOMPARE(f.scalar("SELECT expression FROM rcd_logic_expression WHERE alias='DST1'").toString(),QString("A|B"));
        QCOMPARE(snapshot.composites.value(id).value("inverted").toBool(),inverted);
        const auto before=PointMatchReportReader::read(f.directory.path());
        QVERIFY2(before.error.isEmpty(),qPrintable(before.error));QCOMPARE(before.data.total,1);QCOMPARE(before.data.unexecuted,1);
        FakeTransport transport;transport.channels=fourChannels();ImportPageState imports;imports.openProject(QUrl::fromLocalFile(f.directory.path()));QString runId;
        {
            SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());QCOMPARE(page.compositePoints().size(),1);
            page.startComposite(id,10,2000);QVERIFY2(page.running(),qPrintable(page.message()));QTRY_COMPARE(transport.strategyValues.size(),2);QTest::qWait(10);page.stop();QTRY_VERIFY(!page.busy());
            runId=page.strategyBatches()[0].toMap().value("runId").toString();
        }
        {
            QSqlQuery q(f.db);QVERIFY(q.exec(QString("UPDATE rcd_point SET negative=%1 WHERE point_type=1").arg(inverted?0:1)));
            SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());
            page.resumeStrategyBatch(runId);QVERIFY(!page.running());QCOMPARE(transport.strategyValues.size(),2);
            QVERIFY(q.exec(QString("UPDATE rcd_point SET negative=%1 WHERE point_type=1").arg(inverted?1:0)));
        }
        {
            QSqlQuery q(f.db);QVERIFY(q.exec("UPDATE rcd_logic_expression SET expression='A&B' WHERE alias='DST1'"));
            SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());
            page.resumeStrategyBatch(runId);QVERIFY(!page.running());QCOMPARE(transport.strategyValues.size(),2);
            QVERIFY(q.exec("UPDATE rcd_logic_expression SET expression='A|B' WHERE alias='DST1'"));
        }
        {
            SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());page.resumeStrategyBatch(runId);QVERIFY2(page.running(),qPrintable(page.message()));
            QString error;const auto plan=YxCompositePolicy::stages(snapshot.composites.value(id),&error);QVERIFY2(error.isEmpty(),qPrintable(error));int writes=2;
            for(const auto& v:plan){writes+=v.toMap().value("writes").toList().size();QTRY_COMPARE(transport.strategyValues.size(),writes);QTest::qWait(10);
                for(int c=0;c<4;++c)transport.giFeedback(c,v.toMap().value("expected").toBool());
            }
            QTRY_VERIFY(!page.busy());QVERIFY2(!page.strategySaveFailed(),qPrintable(page.message()));
        }
        QString error;const auto batch=YxBatchStore::read(f.directory.path(),runId,&error);QVERIFY(error.isEmpty());QCOMPARE(batch.value("state").toString(),QString("COMPLETED"));
        const auto report=PointMatchReportReader::read(f.directory.path());QVERIFY(report.error.isEmpty());QCOMPARE(report.data.rows.size(),1);
        QCOMPARE(report.data.rows[0].sent,QString("合成逻辑"));QVERIFY(report.data.rows[0].channelResults.contains("A|B"));
        QCOMPARE(report.data.rows[0].channelResults.contains("合成输出极性：取反"),inverted);
        QVERIFY(report.data.rows[0].channelResults.contains("公式原值="));
        const auto xlsx=f.source.filePath("composite.xlsx");QVERIFY(ReportExcelWriter::write(report.data,xlsx,&error));QXlsx::Document book(xlsx);QVERIFY(book.load());QVERIFY(book.selectSheet("自动策略过程"));
        QVERIFY(ReportPdfWriter::write(report.data,f.source.filePath("composite.pdf"),&error));
        QSqlQuery q(f.db);QVERIFY(q.exec("UPDATE rcd_logic_expression SET expression='A&B' WHERE alias='DST1'"));
        const auto altered=StationRemoteCheckRepository::read(f.directory.path());QVERIFY(altered.error.isEmpty());QVERIFY(altered.composites.value(id)!=snapshot.composites.value(id));
    }
    void batchSortResumeAndFrozenBasis() {
        FakeTransport transport;transport.channels=fourChannels();QVariantMap saved;
        auto second=strategyBasis();second["mappingId"]=2;second["ioa"]=2;second["reference"]="IED/LD0/GGIO1.Ind2";
        const QVariantList points{second,strategyBasis()};
        auto save=[&](const QVariantMap& b,const QVariantMap&){saved=b;return QString();};
        {
            YxBatch batch(&transport,save);QVERIFY(batch.start(points,transport.channels,10,2000,"首验员"));
            for(int stage=0;stage<3;++stage) {
                QTRY_COMPARE(transport.strategyValues.size(),stage+1);
                QTRY_COMPARE(batch.snapshot().value("current").toMap().value("state").toString(),QString("WAITING"));
                QCOMPARE(transport.strategyReferences.last(),strategyBasis().value("reference").toString());
                for(int c=0;c<4;++c)emit transport.channelYxReceived(c,1,stage==1,0,{});
            }
            QTRY_COMPARE(transport.strategyValues.size(),4);
            QTRY_COMPARE(batch.snapshot().value("current").toMap().value("state").toString(),QString("WAITING"));
            batch.stop();QVERIFY(!batch.active());QCOMPARE(saved.value("state").toString(),QString("INTERRUPTED"));
            QCOMPARE(saved.value("results").toList()[0].toMap().value("state").toString(),QString("PASS"));
        }
        const auto original=saved;YxBatch resumed(&transport,save);
        auto corrupt=original;auto results=corrupt.value("results").toList();auto bad=results[0].toMap();bad["mappingId"]=999;results[0]=bad;corrupt["results"]=results;
        QVERIFY(!resumed.start(points,transport.channels,10,2000,"继验员",corrupt));
        QVERIFY(!resumed.start(points,transport.channels,11,2000,"继验员",original));
        auto altered=points;auto p=altered[0].toMap();p["reference"]="changed";altered[0]=p;
        QVERIFY(!resumed.start(altered,transport.channels,10,2000,"继验员",original));
        auto channels=transport.channels;p=channels[0].toMap();p["endpoint"]="changed";channels[0]=p;
        QVERIFY(!resumed.start(points,channels,10,2000,"继验员",original));QCOMPARE(transport.strategyValues.size(),4);
        QVERIFY(resumed.start(points,transport.channels,10,2000,"继验员",original));
        QCOMPARE(saved.value("runId"),original.value("runId"));
        for(int stage=0;stage<3;++stage) {
            QTRY_COMPARE(transport.strategyValues.size(),stage+5);
            QTRY_COMPARE(resumed.snapshot().value("current").toMap().value("state").toString(),QString("WAITING"));
            QCOMPARE(transport.strategyReferences.last(),second.value("reference").toString());
            for(int c=0;c<4;++c)emit transport.channelYxReceived(c,2,stage==1,0,{});
        }
        QTRY_VERIFY(!resumed.active());QCOMPARE(saved.value("state").toString(),QString("COMPLETED"));
        QCOMPARE(transport.strategyValues.size(),7);QVERIFY(!resumed.start(points,transport.channels,10,2000,"继验员",saved));
    }
    void batchInvalidAndPendingCancellation() {
        FakeTransport transport;transport.channels=fourChannels();transport.autoAck=false;
        YxBatch batch(&transport,[](const QVariantMap&,const QVariantMap&){return QString();});
        QVERIFY(!batch.start({},transport.channels,10,1000,"操作员"));
        QVERIFY(!batch.start({strategyBasis(),strategyBasis()},transport.channels,10,1000,"操作员"));
        auto second=strategyBasis();second["mappingId"]=2;second["ioa"]=2;
        QVERIFY(!batch.start({strategyBasis(),second},transport.channels,10,1000,"操作员")); // 同一模拟输入不能重复验收
        second["reference"]="IED/LD0/GGIO1.Ind2";
        QVERIFY(batch.start({strategyBasis(),second},transport.channels,10,1000,"操作员"));
        batch.stop();QVERIFY(batch.active());QCOMPARE(transport.cancelled,1);QCOMPARE(transport.strategyValues.size(),1);
        emit transport.updateFinished(1,PointMatchTransport::UpdateResult::Updated);
        QVERIFY(!batch.active());QTest::qWait(20);QCOMPARE(transport.strategyValues.size(),1);
        QCOMPARE(batch.snapshot().value("results").toList()[1].toMap().value("state").toString(),QString("PENDING"));
    }
    void batchAutoResetTwoPoints_data() {
        QTest::addColumn<bool>("mixed");QTest::newRow("positive")<<false;QTest::newRow("mixed")<<true;
    }
    void batchAutoResetTwoPoints() {
        QFETCH(bool,mixed);
        FakeTransport transport;transport.channels=fourChannels();
        auto second=strategyBasis();second["mappingId"]=2;second["ioa"]=2;second["reference"]="IED/LD0/GGIO1.Ind2";if(mixed)second["inverted"]=true;
        YxBatch batch(&transport,[](const QVariantMap&,const QVariantMap&){return QString();});
        QVERIFY(batch.start({second,strategyBasis()},transport.channels,10,1000,"操作员",{},{{"delayMs",80},{"toleranceMs",10},{"skewMs",50}}));
        for(int point=0;point<2;++point) {
            const bool inverted=mixed && point==1;
            QTRY_COMPARE(transport.strategyValues.size(),point*3+1);
            QTRY_COMPARE(batch.snapshot().value("current").toMap().value("state").toString(),QString("WAITING"));
            for(int c=0;c<4;++c)emit transport.channelYxReceived(c,point+1,inverted,0,{});
            QTRY_COMPARE(transport.strategyValues.size(),point*3+2);
            QTRY_COMPARE(batch.snapshot().value("current").toMap().value("state").toString(),QString("WAITING"));
            const auto stamp=QDateTime::currentDateTimeUtc();
            for(int c=0;c<4;++c){emit transport.channelYxReceived(c,point+1,!inverted,0,stamp);emit transport.channelYxReceived(c,point+1,inverted,0,stamp.addMSecs(80));}
        }
        QTRY_VERIFY(!batch.active());QCOMPARE(batch.snapshot().value("state").toString(),QString("COMPLETED"));
        QCOMPARE(transport.strategyValues,QVector<bool>({false,true,false,false,true,false}));
    }
    void batchCompletionSaveFailureAndResume() {
        FakeTransport transport;transport.channels=fourChannels();bool fail=true;QVariantMap saved;
        YxBatch batch(&transport,[&](const QVariantMap& b,const QVariantMap&){
            if(fail && b.value("state")=="COMPLETED")return QString("注入完成保存失败");saved=b;return QString();});
        QVERIFY(batch.start({strategyBasis()},transport.channels,10,2000,"操作员"));
        for(int stage=0;stage<3;++stage) {
            QTRY_COMPARE(transport.strategyValues.size(),stage+1);
            QTRY_COMPARE(batch.snapshot().value("current").toMap().value("state").toString(),QString("WAITING"));
            for(int c=0;c<4;++c)emit transport.channelYxReceived(c,1,stage==1,0,{});
        }
        QTRY_VERIFY(batch.failedSave());QVERIFY(batch.active());QCOMPARE(saved.value("state").toString(),QString("RUNNING"));
        fail=false;batch.retrySave();QVERIFY(!batch.active());QCOMPARE(saved.value("state").toString(),QString("INTERRUPTED"));
        const auto previous=saved;
        QVERIFY(batch.start({strategyBasis()},transport.channels,10,2000,"继验员",previous));QVERIFY(!batch.active());
        QCOMPARE(saved.value("state").toString(),QString("COMPLETED"));QCOMPARE(transport.strategyValues.size(),3);
    }
    void batchRecoversRunningCheckpointOnlyOnExplicitStart() {
        FakeTransport transport;transport.channels=fourChannels();QVariantMap saved;
        auto save=[&](const QVariantMap& b,const QVariantMap&){saved=b;return QString();};
        {
            YxBatch batch(&transport,save);QVERIFY(batch.start({strategyBasis()},transport.channels,10,2000,"首验员"));
            QTRY_COMPARE(batch.snapshot().value("current").toMap().value("state").toString(),QString("WAITING"));
            // 模拟进程退出：不调用 stop，不产生结束检查点。
        }
        QCOMPARE(saved.value("state").toString(),QString("RUNNING"));const auto previous=saved;
        YxBatch resumed(&transport,save);QTest::qWait(20);QCOMPARE(transport.strategyValues.size(),1);
        QVERIFY(resumed.start({strategyBasis()},transport.channels,10,2000,"继验员",previous));
        QTRY_COMPARE(resumed.snapshot().value("current").toMap().value("state").toString(),QString("WAITING"));
        QCOMPARE(transport.strategyValues,QVector<bool>({false,false}));QCOMPARE(saved.value("runId"),previous.value("runId"));
        QCOMPARE(saved.value("current").toMap().value("runId"),previous.value("current").toMap().value("runId"));
        resumed.stop();QVERIFY(!resumed.active());
    }
    void batchStopBeforeFirstDispatch() {
        FakeTransport transport;transport.channels=fourChannels();
        YxBatch batch(&transport,[](const QVariantMap&,const QVariantMap&){return QString();});
        connect(&batch,&YxBatch::pointStarted,&batch,&YxBatch::stop);
        QVERIFY(batch.start({strategyBasis()},transport.channels,10,2000,"操作员"));
        QVERIFY(!batch.active());QCOMPARE(transport.strategyValues.size(),0);
        QCOMPARE(batch.snapshot().value("state").toString(),QString("INTERRUPTED"));
    }
    void batchStoreAtomicSaveFailure() {
        ProjectFixture f;QVERIFY(configure(f));const auto snapshot=StationRemoteCheckRepository::read(f.directory.path());
        PointMappingRecord target;for(const auto& p:snapshot.rows)if(snapshot.ordinaryYxMappingIds.contains(p.id)){target=p;break;}QVERIFY(target.id>0);
        auto basis=strategyBasis();basis["mappingId"]=target.id;
        FakeTransport transport;transport.channels=fourChannels();
        QSqlQuery q(f.db);
        QVERIFY(q.exec("CREATE TRIGGER reject_batch BEFORE INSERT ON station_yx_batch WHEN NEW.revision>1 BEGIN SELECT RAISE(ABORT,'injected'); END"));
        YxBatch batch(&transport,[&](const QVariantMap& b,const QVariantMap& p){return YxBatchStore::save(f.directory.path(),b,p);});
        QVERIFY(batch.start({basis},transport.channels,10,2000,"操作员"));QVERIFY(batch.failedSave());QVERIFY(batch.active());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM station_yx_strategy").toInt(),0);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM station_yx_batch").toInt(),1);
        QCOMPARE(transport.strategyValues.size(),0);
        QVERIFY(q.exec("DROP TRIGGER reject_batch"));batch.retrySave();QVERIFY(!batch.active());QVERIFY(!batch.failedSave());
        QString error;const auto saved=YxBatchStore::read(f.directory.path(),batch.snapshot().value("runId").toString(),&error);
        QVERIFY2(error.isEmpty(),qPrintable(error));QCOMPARE(saved.value("state").toString(),QString("INTERRUPTED"));
        QCOMPARE(YxBatchStore::list(f.directory.path()).size(),1);QCOMPARE(transport.strategyValues.size(),0);
        const auto count=f.scalar("SELECT COUNT(*) FROM station_yx_batch").toInt();
        QVERIFY(YxBatchStore::save(f.directory.path(),saved).isEmpty());QCOMPARE(f.scalar("SELECT COUNT(*) FROM station_yx_batch").toInt(),count);
        auto changed=saved;changed["revision"]=saved.value("revision").toInt()+1;changed["holdMs"]=11;
        QVERIFY(!YxBatchStore::save(f.directory.path(),changed).isEmpty());
        QVERIFY(!q.exec("UPDATE station_yx_batch SET revision=99"));QVERIFY(!q.exec("DELETE FROM station_yx_batch"));
        const auto point=YxStrategyStore::latest(f.directory.path(),target.id,&error);QVERIFY(error.isEmpty());
        QVERIFY(YxStrategyStore::evidence(point).contains(saved.value("runId").toString()));
    }
    void batchPageReopenResumesOriginalSelection() {
        ProjectFixture f;QVERIFY(configure(f));const auto snapshot=StationRemoteCheckRepository::read(f.directory.path());
        QVector<PointMappingRecord> targets;for(const auto& p:snapshot.rows)if(snapshot.ordinaryYxMappingIds.contains(p.id) && p.scdPointId>0)targets.append(p);
        QCOMPARE(targets.size(),2);
        std::sort(targets.begin(),targets.end(),[](const auto& a,const auto& b){return StationRemoteCheckPolicy::protocolIoa(a)<StationRemoteCheckPolicy::protocolIoa(b);});
        FakeTransport transport;transport.channels=fourChannels();ImportPageState imports;imports.openProject(QUrl::fromLocalFile(f.directory.path()));QString runId;
        {
            SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());page.filter(1,"ALL","",false);
            page.startStrategy(10,2000);QVERIFY(page.strategyActive());
            for(int stage=0;stage<3;++stage) {
                QTRY_COMPARE(transport.strategyValues.size(),stage+1);QTest::qWait(10);
                for(int c=0;c<4;++c)emit transport.channelYxReceived(c,StationRemoteCheckPolicy::protocolIoa(targets[0]),stage==1,0,{});
            }
            QTRY_COMPARE(transport.strategyValues.size(),4);QTest::qWait(10);page.stop();QTRY_VERIFY(!page.busy());
            QCOMPARE(page.strategyBatches().size(),1);runId=page.strategyBatches()[0].toMap().value("runId").toString();
        }
        {
            SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());
            page.filter(1,"ALL","不存在的信号",false);QCOMPARE(page.table()->rowCount(),0);
            page.resumeStrategyBatch(runId);QVERIFY2(page.strategyActive(),qPrintable(page.message()));
            QLockFile lock(f.directory.filePath(".qmlimport.lock"));QVERIFY(!lock.tryLock(0));
            for(int stage=0;stage<3;++stage) {
                QTRY_COMPARE(transport.strategyValues.size(),stage+5);QTest::qWait(10);
                QCOMPARE(transport.strategyReferences.last(),targets[1].scdReference);
                for(int c=0;c<4;++c)emit transport.channelYxReceived(c,StationRemoteCheckPolicy::protocolIoa(targets[1]),stage==1,0,{});
            }
            QTRY_VERIFY(!page.busy());QVERIFY(lock.tryLock(0));lock.unlock();
        }
        QString error;const auto saved=YxBatchStore::read(f.directory.path(),runId,&error);QVERIFY(error.isEmpty());
        QCOMPARE(saved.value("state").toString(),QString("COMPLETED"));QCOMPARE(transport.strategyValues.size(),7);
        const auto report=PointMatchReportReader::read(f.directory.path());QVERIFY(report.error.isEmpty());int found=0;
        for(const auto& row:report.data.rows)if(row.sent=="0→1→0"){++found;QVERIFY(row.channelResults.contains(runId));QCOMPARE(row.status,QString("PASS"));}
        QCOMPARE(found,2);
    }
    void strategyThreeStagesFourChannels() {
        FakeTransport transport;transport.channels=fourChannels();QVector<QVariantMap> saved;
        YxStrategy engine(&transport,[&](const QVariantMap& s){saved.append(s);return QString();});
        QVERIFY(engine.start(strategyBasis(),transport.channels,10,2000,"测试员"));
        for(int stage=0;stage<3;++stage) {
            QTRY_COMPARE(transport.strategyValues.size(),stage+1);
            QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
            QCOMPARE(transport.strategyValues[stage],stage==1);
            emit transport.channelYxReceived(3,99,stage==1,0,{});
            for(int i=0;i<3;++i)emit transport.channelYxReceived(i,1,stage==1,0,{});
            QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
            emit transport.channelYxReceived(3,1,stage==1,0x80,{});
            QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
            emit transport.channelYxReceived(3,1,stage==1,0,{});
        }
        QTRY_VERIFY(!engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("PASS"));
        const auto evidence=YxStrategyStore::evidence(engine.snapshot());
        QVERIFY(evidence.contains("阶段 0"));QVERIFY(evidence.contains("阶段 1"));QVERIFY(evidence.contains("阶段 2"));QVERIFY(evidence.contains("通道 4"));
        QVERIFY(!engine.start(strategyBasis(),transport.channels,10,2000,"测试员",engine.snapshot()));
        QCOMPARE(transport.commands,0);
        QVERIFY(YxStrategy::validate(strategyBasis(),transport.channels,300000,300000).isEmpty());
        auto duplicate=transport.channels;duplicate.append(duplicate[0]);
        QVERIFY(!YxStrategy::validate(strategyBasis(),duplicate,10,10).isEmpty());
    }
    void strategyHoldingRejectsAbnormalFeedback_data() {
        QTest::addColumn<int>("stage");QTest::addColumn<QString>("fault");
        for(int stage=0;stage<3;++stage)for(const auto& fault:{"value","quality","stale","future","reverse"})
            QTest::newRow(qPrintable(QString("stage%1-%2").arg(stage).arg(fault)))<<stage<<QString(fault);
    }
    void strategyHoldingRejectsAbnormalFeedback() {
        QFETCH(int,stage);QFETCH(QString,fault);
        FakeTransport transport;transport.channels=fourChannels();
        YxStrategy engine(&transport,[](const QVariantMap&){return QString();});
        QVERIFY(engine.start(strategyBasis(),transport.channels,80,2000,"测试员"));
        QDateTime stamp;
        for(int current=0;current<=stage;++current) {
            QTRY_COMPARE(transport.strategyValues.size(),current+1);
            QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
            stamp=QDateTime::currentDateTimeUtc().addMSecs(5);
            for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,current==1,0,stamp);
        }
        QCOMPARE(engine.snapshot().value("state").toString(),QString("HOLDING"));
        const bool value=fault=="value"?stage!=1:stage==1;
        const quint8 quality=fault=="quality"?0x80:0;
        const auto ts=fault=="stale"?stamp.addSecs(-60):fault=="future"?stamp.addSecs(60):fault=="reverse"?stamp.addMSecs(-1):stamp;
        emit transport.channelYxReceived(3,1,value,quality,ts);
        QVERIFY(!engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("INTERRUPTED"));
        QCOMPARE(transport.strategyValues.size(),stage+1);
        QVERIFY(engine.message().contains("保持期间"));
        const auto evidence=YxStrategyStore::evidence(engine.snapshot());
        QVERIFY(evidence.contains("HOLD_SAMPLE"));QVERIFY(evidence.contains("通道 4"));
        // 后到的正确反馈不能抹去异常，也不能触发下一阶段。
        emit transport.channelYxReceived(3,1,stage==1,0,{});
        QTest::qWait(100);QCOMPARE(transport.strategyValues.size(),stage+1);
        QCOMPARE(engine.snapshot().value("state").toString(),QString("INTERRUPTED"));
    }
    void strategyFinalHoldingAndDuplicates() {
        FakeTransport transport;transport.channels=fourChannels();
        YxStrategy engine(&transport,[](const QVariantMap&){return QString();});
        QVERIFY(engine.start(strategyBasis(),transport.channels,80,2000,"测试员"));
        for(int stage=0;stage<3;++stage) {
            QTRY_COMPARE(transport.strategyValues.size(),stage+1);
            QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
            for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,stage==1,0,{});
            QCOMPARE(engine.snapshot().value("state").toString(),QString("HOLDING"));QVERIFY(engine.active());
            emit transport.channelYxReceived(3,99,stage!=1,0x80,{});
            emit transport.channelYxReceived(4,1,stage!=1,0x80,{});
            for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,stage==1,0,{});
            QTest::qWait(20);QVERIFY(engine.active());QCOMPARE(transport.strategyValues.size(),stage+1);
        }
        QTRY_VERIFY(!engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("PASS"));
        int held=0;for(const auto& v:engine.snapshot().value("history").toList())if(v.toMap().value("state")=="HELD")++held;
        QCOMPARE(held,3);QCOMPARE(transport.strategyValues.size(),3);
    }
    void autoResetInitialHoldingFailureAndSaveRetry() {
        FakeTransport transport;transport.channels=fourChannels();bool fail=false;
        YxStrategy engine(&transport,[&](const QVariantMap&){return fail?QString("注入保存失败"):QString();});
        QVERIFY(engine.start(strategyBasis(),transport.channels,80,2000,"测试员",{},{{"delayMs",100},{"toleranceMs",10},{"skewMs",20}}));
        QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,false,0,{});
        fail=true;emit transport.channelYxReceived(3,1,true,0,{});
        QVERIFY(engine.failedSave());QVERIFY(engine.active());
        QTest::qWait(100);QCOMPARE(transport.strategyValues.size(),1);
        fail=false;engine.retrySave();QVERIFY(!engine.active());
        QCOMPARE(engine.snapshot().value("state").toString(),QString("INTERRUPTED"));
        QVERIFY(YxStrategyStore::evidence(engine.snapshot()).contains("HOLD_SAMPLE"));
        QCOMPARE(transport.strategyValues.size(),1);
    }
    void strategyTimeoutStopAndSaveFailure() {
        FakeTransport transport;transport.channels=fourChannels();bool fail=false;
        YxStrategy engine(&transport,[&](const QVariantMap&){return fail?QString("注入保存错误"):QString();});
        QVERIFY(engine.start(strategyBasis(),transport.channels,10,30,"测试员"));
        QTRY_VERIFY(!engine.active());QCOMPARE(transport.strategyValues.size(),1);
        auto prior=engine.snapshot();
        QVERIFY(!engine.start(strategyBasis(),transport.channels,11,30,"测试员",prior));
        transport.autoAck=false;
        QVERIFY(engine.start(strategyBasis(),transport.channels,10,30,"继验员",prior));
        QTRY_COMPARE(transport.cancelled,1);QVERIFY(engine.active()); // 等待取消结算，不能释放工程
        emit transport.updateFinished(999,PointMatchTransport::UpdateResult::Updated);QVERIFY(engine.active());
        emit transport.updateFinished(2,PointMatchTransport::UpdateResult::Updated);QVERIFY(!engine.active());
        QVERIFY(engine.message().contains("实际执行"));QCOMPARE(transport.strategyValues.size(),2);
        fail=true;
        QVERIFY(engine.start(strategyBasis(),transport.channels,10,30,"测试员"));QVERIFY(engine.failedSave());QVERIFY(engine.active());
        QCOMPARE(transport.strategyValues.size(),2);fail=false;engine.retrySave();QVERIFY(!engine.active());
        QCOMPARE(transport.strategyValues.size(),2);
        auto invalid=strategyBasis();invalid["type"]=3;
        QVERIFY(!engine.start(invalid,transport.channels,10,30,"测试员"));
        QVERIFY(!engine.start(strategyBasis(),transport.channels,9,30,"测试员"));
        QVERIFY(!engine.start(strategyBasis(),transport.channels,10,300001,"测试员"));
        transport.sendOk=false;
        QVERIFY(engine.start(strategyBasis(),transport.channels,10,30,"测试员"));
        QVERIFY(!engine.active());QVERIFY(engine.message().contains("未提交"));
    }
    void strategyFreshSamplesAndNoncurrentDisconnect() {
        FakeTransport transport;transport.channels=fourChannels();
        YxStrategy engine(&transport,[](const QVariantMap&){return QString();});
        QVERIFY(engine.start(strategyBasis(),transport.channels,10,2000,"测试员"));
        QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,false,0,QDateTime::currentDateTimeUtc().addSecs(-60));
        QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,false,0,{});
        QTRY_COMPARE(transport.strategyValues.size(),2);
        QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        auto offline=transport.channels[3].toMap();offline["connected"]=false;transport.channels[3]=offline;
        emit transport.channelStateChanged();QVERIFY(!engine.active());
        auto prior=engine.snapshot();offline["connected"]=true;transport.channels[3]=offline;
        QVERIFY(engine.start(strategyBasis(),transport.channels,10,2000,"继验员",prior));
        QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        emit transport.channelYxReceived(0,1,false,0,{});
        QCOMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        engine.stop();QVERIFY(!engine.active());QCOMPARE(transport.strategyValues.size(),3);
    }
    void strategyStoreAtomicityAndReport() {
        ProjectFixture f;QVERIFY(configure(f));
        const auto basisRows=StationRemoteCheckRepository::read(f.directory.path());QVERIFY(basisRows.error.isEmpty());
        PointMappingRecord p;for(const auto& row:basisRows.rows)if(row.rcdPointType==1 && row.scdPointId>0){p=row;break;}
        QVERIFY(p.id>0);auto basis=strategyBasis();basis["mappingId"]=p.id;basis["ioa"]=StationRemoteCheckPolicy::protocolIoa(p);basis["reference"]=p.scdReference;
        FakeTransport transport;transport.channels=fourChannels();
        YxStrategy engine(&transport,[&](const QVariantMap& snap){return YxStrategyStore::save(f.directory.path(),snap);});
        QVERIFY(engine.start(basis,transport.channels,10,2000,"测试员"));
        for(int stage=0;stage<3;++stage){QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
            for(int i=0;i<4;++i)emit transport.channelYxReceived(i,basis["ioa"].toUInt(),stage==1,0,{});
            if(stage<2)QTRY_COMPARE(transport.strategyValues.size(),stage+2);
        }
        QTRY_VERIFY(!engine.active());QVERIFY(!engine.failedSave());
        QString error;const auto saved=YxStrategyStore::latest(f.directory.path(),p.id,&error);QVERIFY(error.isEmpty());QCOMPARE(saved.value("state").toString(),QString("PASS"));
        const auto count=f.scalar("SELECT COUNT(*) FROM station_yx_strategy").toInt();
        QVERIFY(YxStrategyStore::save(f.directory.path(),engine.snapshot()).isEmpty());QCOMPARE(f.scalar("SELECT COUNT(*) FROM station_yx_strategy").toInt(),count);
        QSqlQuery q(f.db);QVERIFY(!q.exec("DELETE FROM station_yx_strategy"));
        QVERIFY(q.exec("CREATE TRIGGER reject_acceptance BEFORE INSERT ON point_acceptance_record BEGIN SELECT RAISE(ABORT,'injected'); END"));
        auto next=engine.snapshot();next["revision"]=next.value("revision").toInt()+1;
        auto altered=next;altered["holdMs"]=20;
        QVERIFY(!YxStrategyStore::save(f.directory.path(),altered).isEmpty());
        QVERIFY(!YxStrategyStore::save(f.directory.path(),next).isEmpty());QCOMPARE(f.scalar("SELECT COUNT(*) FROM station_yx_strategy").toInt(),count);
        QVERIFY(q.exec("DROP TRIGGER reject_acceptance"));
        const auto report=PointMatchReportReader::read(f.directory.path());QVERIFY2(report.error.isEmpty(),qPrintable(report.error));
        bool found=false;for(const auto& row:report.data.rows)if(row.sent=="0→1→0"){found=true;QVERIFY(row.channelResults.contains("阶段 2"));}QVERIFY(found);
        const auto xlsx=f.source.filePath("strategy.xlsx"),pdf=f.source.filePath("strategy.pdf");
        QVERIFY(ReportExcelWriter::write(report.data,xlsx,&error));QVERIFY(ReportPdfWriter::write(report.data,pdf,&error));
        const auto artifact=qEnvironmentVariable("PMG_STRATEGY_REPORT");
        if(!artifact.isEmpty()){QFile::remove(artifact+".pdf");QFile::remove(artifact+".xlsx");QVERIFY(QFile::copy(pdf,artifact+".pdf"));QVERIFY(QFile::copy(xlsx,artifact+".xlsx"));}
        QXlsx::Document book(xlsx);QVERIFY(book.load());QVERIFY(book.selectSheet("自动策略过程"));QVERIFY(book.dimension().lastRow()>12);
    }
    void strategyPageResumeContract() {
        ProjectFixture f;QVERIFY(configure(f));
        const auto snapshot=StationRemoteCheckRepository::read(f.directory.path());
        PointMappingRecord target;for(const auto& p:snapshot.rows)if(snapshot.ordinaryYxMappingIds.contains(p.id)){target=p;break;}QVERIFY(target.id>0);
        FakeTransport transport;transport.channels=fourChannels();ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        {
            SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());
            QVERIFY(selectOnlyPoint(page,1,target.rcdPointName));QCOMPARE(page.table()->rowCount(),1);
            page.startStrategy(10,2000);QVERIFY(page.strategyActive());QVERIFY(page.busy());
            QLockFile lock(f.directory.filePath(".qmlimport.lock"));QVERIFY(!lock.tryLock(0));
            QTRY_COMPARE(transport.strategyValues.size(),1);QTest::qWait(10);
            page.stop();QTRY_VERIFY(!page.busy());QVERIFY(lock.tryLock(0));lock.unlock();
        }
        {
            SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());
            QVERIFY(selectOnlyPoint(page,1,target.rcdPointName));
            page.startStrategy(11,2000,true);QVERIFY(!page.running());QVERIFY(page.message().contains("变化"));
            page.startStrategy(10,2000,true);QVERIFY2(page.strategyActive(),qPrintable(page.message()));
            QTRY_COMPARE(transport.strategyValues.size(),2);QTest::qWait(10);
            page.pause();QVERIFY(!page.paused());
            page.stop();QTRY_VERIFY(!page.busy());
        }
    }
    void autoResetTimingBoundaries_data() {
        QTest::addColumn<int>("duration");QTest::addColumn<bool>("protocol");QTest::addColumn<bool>("pass");QTest::addColumn<bool>("inverted");
        for(bool inverted:{false,true})for(bool protocol:{false,true})for(int duration:{-1,89,90,100,110,111})
            QTest::newRow(qPrintable(QString("%1-%2-%3").arg(protocol?"protocol":"monotonic").arg(duration).arg(inverted)))
                <<duration<<protocol<<(duration>=90 && duration<=110)<<inverted;
    }
    void autoResetTimingBoundaries() {
        QFETCH(int,duration);QFETCH(bool,protocol);QFETCH(bool,pass);QFETCH(bool,inverted);
        YxAutoResetPolicy policy;const auto trigger=QDateTime::fromMSecsSinceEpoch(1700000000000,Qt::UTC);
        policy.begin(fourChannels(),trigger,100,10,20,10,500,!inverted);
        for(int channel=0;channel<4;++channel) {
            policy.receive(autoSample(channel,!inverted,10,protocol?trigger.addMSecs(10):QDateTime{}));
            policy.receive(autoSample(channel,inverted,10+duration,protocol?trigger.addMSecs(10+duration):QDateTime{}));
        }
        const auto result=policy.assess(200);
        QCOMPARE(result.value("status").toString(),pass?QString("PASS"):QString("FAIL"));
        if(pass)for(const auto& v:result.value("channels").toList()) {
            const auto row=v.toMap();QCOMPARE(row.value("durationMs").toInt(),duration);
            QCOMPARE(row.value("action").toMap().value("value").toBool(),!inverted);
            QCOMPARE(row.value("reset").toMap().value("value").toBool(),inverted);
            QCOMPARE(row.value("timingBasis").toString(),protocol?QString("PROTOCOL"):QString("RECEIVE_MONOTONIC"));
        }
    }
    void autoResetMissingRepeatSkewAndQuality() {
        const auto trigger=QDateTime::fromMSecsSinceEpoch(1700000000000,Qt::UTC);
        auto channels=fourChannels();YxAutoResetPolicy policy;
        auto begin=[&]{policy.begin(channels,trigger,100,10,20,10,500);};
        begin();policy.receive(autoSample(0,true,10));QCOMPARE(policy.assess(501).value("status").toString(),QString("FAIL"));
        begin();policy.receive(autoSample(0,false,10));QVERIFY(policy.assess(10).value("reason").toString().contains("未观察到动作"));
        begin();auto bad=autoSample(0,true,10);bad["quality"]=128;policy.receive(bad);QVERIFY(policy.assess(10).value("reason").toString().contains("品质"));
        begin();policy.receive(autoSample(0,true,10,trigger.addMSecs(-1)));QVERIFY(policy.assess(10).value("reason").toString().contains("时标"));
        begin();
        for(int i=0;i<4;++i){policy.receive(autoSample(i,true,10));policy.receive(autoSample(i,true,15));policy.receive(autoSample(i,false,110));}
        QCOMPARE(policy.assess(119).value("status").toString(),QString("PENDING"));
        policy.receive(autoSample(0,true,119));QVERIFY(policy.assess(119).value("reason").toString().contains("重复变位"));
        begin();
        for(int i=0;i<4;++i){policy.receive(autoSample(i,true,10+i*30,trigger.addMSecs(10+i*30)));policy.receive(autoSample(i,false,110+i*30,trigger.addMSecs(110+i*30)));}
        auto result=policy.assess(250);QVERIFY(result.value("reason").toString().contains("时差"));QCOMPARE(result.value("actionSkewMs").toInt(),90);
        begin();
        for(int i=0;i<4;++i){auto a=autoSample(i,true,10);a["receivedAt"]="2030-01-01";auto z=autoSample(i,false,110);z["receivedAt"]="2020-01-01";policy.receive(a);policy.receive(z);}
        QCOMPARE(policy.assess(120).value("status").toString(),QString("PASS")); // 墙钟跳变不改变接收计时
        QVERIFY(YxAutoResetPolicy::validate(100,10,20,10,120).isEmpty());
        QVERIFY(!YxAutoResetPolicy::validate(100,10,20,10,119).isEmpty());
        QVERIFY(!YxAutoResetPolicy::validate(100,100,20,10,500).isEmpty());
        QVERIFY(!YxAutoResetPolicy::validate(100,-1,20,10,500).isEmpty());
    }
    void autoResetObservesBeforeCleanup_data() {
        QTest::addColumn<bool>("inverted");QTest::newRow("positive")<<false;QTest::newRow("negative")<<true;
    }
    void autoResetObservesBeforeCleanup() {
        QFETCH(bool,inverted);auto basis=strategyBasis();if(inverted)basis["inverted"]=true;
        FakeTransport transport;transport.channels=fourChannels();QVector<QVariantMap> saved;
        YxStrategy engine(&transport,[&](const QVariantMap& snapshot){saved.append(snapshot);return QString();});
        const QVariantMap settings{{"delayMs",80},{"toleranceMs",10},{"skewMs",50}};
        QVERIFY(engine.start(basis,transport.channels,20,1000,"测试员",{},settings));
        QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,inverted,0,{});
        QTRY_COMPARE(transport.strategyValues.size(),2);QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        const auto action=QDateTime::currentDateTimeUtc();
        for(int i=0;i<4;++i){emit transport.channelYxReceived(i,1,!inverted,0,action);emit transport.channelYxReceived(i,1,inverted,0,action.addMSecs(80));}
        QCOMPARE(transport.strategyValues.size(),2);QVERIFY(engine.active()); // 稳定期内不主动清零
        QTRY_VERIFY(!engine.active());QCOMPARE(transport.strategyValues,QVector<bool>({false,true,false}));
        QCOMPARE(engine.snapshot().value("autoResetResult").toMap().value("status").toString(),QString("PASS"));
        QCOMPARE(engine.snapshot().value("cleanup").toMap().value("status").toString(),QString("UPDATED"));
        bool frozenBeforeCleanup=false;
        for(const auto& snap:saved)if(snap.value("state")=="OBSERVED") {
            frozenBeforeCleanup=true;QVERIFY(snap.value("cleanup").toMap().isEmpty());
            QCOMPARE(snap.value("autoResetResult").toMap().value("channels").toList().size(),4);
        }
        QVERIFY(frozenBeforeCleanup);QVERIFY(engine.snapshot().value("resetTime").toString().isEmpty());
    }
    void autoResetFailureCannotBeRepairedByCleanup_data() {
        QTest::addColumn<bool>("inverted");QTest::newRow("positive")<<false;QTest::newRow("negative")<<true;
    }
    void autoResetFailureCannotBeRepairedByCleanup() {
        QFETCH(bool,inverted);auto basis=strategyBasis();if(inverted)basis["inverted"]=true;
        FakeTransport transport;transport.channels=fourChannels();
        YxStrategy engine(&transport,[](const QVariantMap&){return QString();});
        const QVariantMap settings{{"delayMs",80},{"toleranceMs",10},{"skewMs",50}};
        QVERIFY(engine.start(basis,transport.channels,10,120,"测试员",{},settings));
        QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,inverted,0,{});
        QTRY_COMPARE(transport.strategyValues.size(),2);QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,!inverted,0,{});
        transport.autoAck=false;
        QTRY_COMPARE(transport.strategyValues.size(),3);
        const auto frozen=engine.snapshot().value("autoResetResult").toMap();QCOMPARE(frozen.value("status").toString(),QString("FAIL"));
        for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,inverted,0,{});
        QCOMPARE(engine.snapshot().value("autoResetResult").toMap(),frozen);
        emit transport.updateFinished(3,PointMatchTransport::UpdateResult::Updated);
        QVERIFY(!engine.active());QCOMPARE(engine.snapshot().value("state").toString(),QString("FAIL"));
        auto changed=settings;changed["delayMs"]=81;
        QVERIFY(!engine.start(basis,transport.channels,10,120,"测试员",engine.snapshot(),changed));
    }
    void autoResetBeforeAckAndCleanupFailure_data() {
        QTest::addColumn<bool>("inverted");QTest::newRow("positive")<<false;QTest::newRow("negative")<<true;
    }
    void autoResetBeforeAckAndCleanupFailure() {
        QFETCH(bool,inverted);auto basis=strategyBasis();if(inverted)basis["inverted"]=true;
        FakeTransport transport;transport.channels=fourChannels();
        YxStrategy engine(&transport,[](const QVariantMap&){return QString();});
        const QVariantMap settings{{"delayMs",80},{"toleranceMs",10},{"skewMs",50}};
        QVERIFY(engine.start(basis,transport.channels,10,1000,"测试员",{},settings));
        QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));transport.autoAck=false;
        for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,inverted,0,{});
        QTRY_COMPARE(transport.strategyValues.size(),2);
        const auto action=QDateTime::currentDateTimeUtc();
        for(int i=0;i<4;++i){emit transport.channelYxReceived(i,1,!inverted,0,action);emit transport.channelYxReceived(i,1,inverted,0,action.addMSecs(80));}
        QCOMPARE(transport.strategyValues.size(),2);
        emit transport.updateFinished(2,PointMatchTransport::UpdateResult::Updated);
        QTRY_COMPARE(transport.strategyValues.size(),3);emit transport.updateFinished(3,PointMatchTransport::UpdateResult::Rejected);
        QCOMPARE(engine.snapshot().value("autoResetResult").toMap().value("status").toString(),QString("PASS"));
        QCOMPARE(engine.snapshot().value("state").toString(),QString("INTERRUPTED"));
        QVERIFY(engine.snapshot().value("cleanup").toMap().contains("requestedAt"));
    }
    void autoResetSaveFailureStopsCleanup_data() {
        QTest::addColumn<bool>("inverted");QTest::newRow("positive")<<false;QTest::newRow("negative")<<true;
    }
    void autoResetSaveFailureStopsCleanup() {
        QFETCH(bool,inverted);auto basis=strategyBasis();if(inverted)basis["inverted"]=true;
        FakeTransport transport;transport.channels=fourChannels();bool fail=true;
        YxStrategy engine(&transport,[&](const QVariantMap& s){return fail && s.value("state")=="OBSERVED"?QString("注入保存失败"):QString();});
        const QVariantMap settings{{"delayMs",80},{"toleranceMs",10},{"skewMs",50}};
        QVERIFY(engine.start(basis,transport.channels,10,120,"测试员",{},settings));
        QTRY_COMPARE(engine.snapshot().value("state").toString(),QString("WAITING"));
        for(int i=0;i<4;++i)emit transport.channelYxReceived(i,1,inverted,0,{});
        QTRY_COMPARE(transport.strategyValues.size(),2);QTRY_VERIFY(engine.failedSave());
        QCOMPARE(transport.strategyValues.size(),2);fail=false;engine.retrySave();QVERIFY(!engine.active());
        QCOMPARE(transport.strategyValues.size(),2);QCOMPARE(engine.snapshot().value("autoResetResult").toMap().value("status").toString(),QString("FAIL"));
    }
    void autoResetStoreReportAndPageResume_data() {
        QTest::addColumn<bool>("inverted");QTest::newRow("positive")<<false;QTest::newRow("negative")<<true;
    }
    void autoResetStoreReportAndPageResume() {
        QFETCH(bool,inverted);
        ProjectFixture f;QVERIFY(configure(f));
        if(inverted){QSqlQuery q(f.db);QVERIFY(q.exec("UPDATE rcd_point SET negative=1 WHERE point_type=1"));}
        const auto snapshot=StationRemoteCheckRepository::read(f.directory.path());
        PointMappingRecord target;for(const auto& p:snapshot.rows)if(snapshot.ordinaryYxMappingIds.contains(p.id)){target=p;break;}QVERIFY(target.id>0);
        FakeTransport transport;transport.channels=fourChannels();ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        {
            SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());
            QVERIFY(selectOnlyPoint(page,1,target.rcdPointName));
            page.startAutoReset(10,90,80,10,50);QVERIFY(!page.running()); // 观察预算不足
            page.startAutoReset(10,1000,80,10,50);QVERIFY2(page.strategyActive(),qPrintable(page.message()));
            QTRY_COMPARE(transport.strategyValues.size(),1);QTest::qWait(10);page.stop();QTRY_VERIFY(!page.busy());
        }
        {
            SimulationPageState page(&imports,nullptr,&transport);page.reload();QTRY_VERIFY(page.ready());QVERIFY(selectOnlyPoint(page,1,target.rcdPointName));
            page.startAutoReset(10,1000,81,10,50,true);QVERIFY(!page.running());QVERIFY(page.message().contains("变化"));
            page.startAutoReset(10,1000,80,10,50,true);QVERIFY2(page.strategyActive(),qPrintable(page.message()));
            QTest::qWait(10);const auto ioa=quint32(StationRemoteCheckPolicy::protocolIoa(target));
            for(int i=0;i<4;++i)emit transport.channelYxReceived(i,ioa,inverted,0,{});
            QTRY_COMPARE(transport.strategyValues.size(),3);QTest::qWait(10);
            const auto action=QDateTime::currentDateTimeUtc();
            for(int i=0;i<4;++i){emit transport.channelYxReceived(i,ioa,!inverted,0,action);emit transport.channelYxReceived(i,ioa,inverted,0,action.addMSecs(80));}
            QTRY_VERIFY(!page.busy());QVERIFY2(!page.strategySaveFailed(),qPrintable(page.message()));
        }
        QString error;const auto saved=YxStrategyStore::latest(f.directory.path(),target.id,&error);QVERIFY2(error.isEmpty(),qPrintable(error));
        QCOMPARE(saved.value("state").toString(),QString("PASS"));QCOMPARE(saved.value("autoResetResult").toMap().value("status").toString(),QString("PASS"));
        auto altered=saved;altered["revision"]=saved.value("revision").toInt()+1;altered["autoReset"]=QVariantMap{{"delayMs",81},{"toleranceMs",10},{"skewMs",50}};
        QVERIFY(!YxStrategyStore::save(f.directory.path(),altered).isEmpty());
        const auto report=PointMatchReportReader::read(f.directory.path());QVERIFY2(report.error.isEmpty(),qPrintable(report.error));
        bool found=false;for(const auto& row:report.data.rows)if(row.sent=="延时自动复归") {
            found=true;QVERIFY(row.channelResults.contains("持续=80 ms"));QVERIFY(row.channelResults.contains("独立输入清理：UPDATED"));
            QVERIFY(row.resetTime.isEmpty());QCOMPARE(row.actionTime.isEmpty(),inverted);
            QCOMPARE(row.channelResults.contains("输出动作 0→自然复归 1"),inverted);
        }QVERIFY(found);
        const auto pdf=f.source.filePath("autoreset.pdf"),xlsx=f.source.filePath("autoreset.xlsx");
        QVERIFY2(ReportPdfWriter::write(report.data,pdf,&error),qPrintable(error));QVERIFY2(ReportExcelWriter::write(report.data,xlsx,&error),qPrintable(error));
        QXlsx::Document book(xlsx);QVERIFY(book.load());QVERIFY(book.selectSheet("自动策略过程"));QVERIFY(book.dimension().lastRow()>12);
        const auto artifact=qEnvironmentVariable("PMG_AUTORESET_REPORT");
        if(!artifact.isEmpty()){QFile::remove(artifact+".pdf");QFile::remove(artifact+".xlsx");QVERIFY(QFile::copy(pdf,artifact+".pdf"));QVERIFY(QFile::copy(xlsx,artifact+".xlsx"));}
    }
    void modelSelectionAndLargeSnapshot() {
        StationRemoteTableModel model;StationRemoteFilter proxy;proxy.setSourceModel(&model);
        QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);
        QVector<PointMappingRecord> rows;for(int i=1;i<=10000;++i)rows.append(point(i));
        rows[2].scdPointId=0;model.load(rows);QCOMPARE(proxy.rowCount(),10000);
        QVERIFY(!model.selected(2));model.selectRow(2,true);QVERIFY(!model.selected(2));
        model.selectRow(0,false);QVERIFY(!model.selected(0));
        proxy.filter(1,"UNMAPPED","",false);QCOMPARE(proxy.rowCount(),1);
        proxy.filter(1,"ALL","信号9999",false);QCOMPARE(proxy.rowCount(),1);
        PtmResult r;r.mappingId=9999;r.status="FAIL";r.reason="测试失败";model.apply(r);
        proxy.filter(1,"FAILED","",false);QCOMPARE(proxy.rowCount(),1);
        QCOMPARE(proxy.data(proxy.index(0,5)).toString(),QStringLiteral("失败"));
        model.load({});QCOMPARE(proxy.rowCount(),0);
    }
    void columnFiltersComposeAndTrackResults() {
        StationRemoteTableModel model;
        StationRemoteFilter proxy;
        proxy.setSourceModel(&model);
        auto first = point(1);
        auto second = point(2);
        auto measurement = point(3, 2);
        first.rcdReference = QStringLiteral("RTU/LD0/Alarm");
        second.rcdReference = QStringLiteral("RTU/LD0/Other");
        model.load({first, second, measurement});
        proxy.filter(1, "ALL", "", false);
        proxy.setColumnFilter(8, QStringLiteral("  alarm  "));
        QCOMPARE(proxy.rowCount(), 1);
        QCOMPARE(proxy.columnFilter(8), QStringLiteral("alarm"));
        QCOMPARE(proxy.data(proxy.index(0, 1)).toInt(), 1);
        proxy.setColumnFilter(2, QStringLiteral("信号2"));
        QCOMPARE(proxy.rowCount(), 0);
        proxy.setColumnFilter(2, QString());
        QCOMPARE(proxy.rowCount(), 1);
        for (int column : {-1, 0, model.columnCount(), 999})
            proxy.setColumnFilter(column, QStringLiteral("no match"));
        QCOMPARE(proxy.rowCount(), 1);
        proxy.setColumnFilter(8, QStringLiteral("  "));
        QCOMPARE(proxy.rowCount(), 2);
        proxy.setColumnFilter(5, QStringLiteral("失败"));
        QCOMPARE(proxy.rowCount(), 0);
        PtmResult result;
        result.mappingId = 2; result.status = "FAIL"; result.reason = QStringLiteral("超出误差");
        model.apply(result);
        QCOMPARE(proxy.rowCount(), 1);
        proxy.setColumnFilter(7, QStringLiteral("误差"));
        QCOMPARE(proxy.rowCount(), 1);
        proxy.filter(1, "ALL", QStringLiteral("信号1"), false);
        QCOMPARE(proxy.rowCount(), 0);
        proxy.filter(1, "ALL", "", false);
        result.status = "PASS";
        model.apply(result);
        QCOMPARE(proxy.rowCount(), 0);
        model.load({});
        QCOMPARE(proxy.rowCount(), 0);
    }
    void sessionResultsDistinguishHistoryAndInterruptedPoints() {
        StationRemoteTableModel model;
        QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);
        auto historical = point(1); historical.checkStatus = "PASS";
        auto outside = point(3); outside.checkStatus = "FAIL";
        model.load({historical, point(2), outside});
        const auto session = [&](int row) { return model.data(model.index(row,5),Qt::UserRole+2).toString(); };
        QCOMPARE(session(0), QStringLiteral("历史结果"));
        QCOMPARE(session(1), QStringLiteral("尚未执行"));
        model.beginSession({1,2}); model.setCurrentMapping(1);
        QCOMPARE(session(0), QStringLiteral("本轮执行中"));
        QCOMPARE(model.data(model.index(0,5)).toString(), QStringLiteral("通过"));
        QCOMPARE(session(1), QStringLiteral("本轮待执行"));
        QCOMPARE(session(2), QStringLiteral("未参与本轮"));
        QVERIFY(model.data(model.index(0,5),Qt::UserRole+3).toBool());
        PtmResult result; result.mappingId=1; result.status="FAIL"; result.reason="测试失败";
        model.apply(result);
        QCOMPARE(session(0), QStringLiteral("本轮已完成"));
        QVERIFY(!model.data(model.index(0,5),Qt::UserRole+3).toBool());
        model.setCurrentMapping(2); model.endSession();
        QCOMPARE(session(1), QStringLiteral("本轮未完成"));
        QVERIFY(!model.data(model.index(1,5),Qt::UserRole+3).toBool());
        model.beginSession({2});
        QCOMPARE(session(0), QStringLiteral("未参与本轮"));
        QCOMPARE(model.data(model.index(0,5)).toString(), QStringLiteral("失败"));
        model.load({historical}); QCOMPARE(session(0), QStringLiteral("历史结果"));
    }
    void typeStatisticsAndNameSearchIgnoreDisplayFilters() {
        StationRemoteTableModel model; StationRemoteFilter proxy;
        proxy.setSourceModel(&model);
        auto alarm = point(1); alarm.rcdPointNo = 987654;
        alarm.rcdPointName = "保护告警"; alarm.rcdReference = "RTU/Alarm"; alarm.checkStatus = "FAIL";
        auto ok = point(2); ok.rcdPointName = "正常信号"; ok.checkStatus = "PASS";
        auto measurement = point(3, 2); measurement.checkStatus = "TIMEOUT";
        model.load({alarm, ok, measurement});
        QCOMPARE(model.statistics(1).value("total").toInt(), 2);
        QCOMPARE(model.statistics(1).value("selected").toInt(), 2);
        QCOMPARE(model.statistics(1).value("tested").toInt(), 2);
        QCOMPARE(model.statistics(1).value("passed").toInt(), 1);
        QCOMPARE(model.statistics(1).value("exceptions").toInt(), 1);
        proxy.filter(1, "ALL", "987654", false); QCOMPARE(proxy.rowCount(), 0);
        proxy.filter(1, "ALL", "  alarm  ", false); QCOMPARE(proxy.rowCount(), 1);
        proxy.filter(1, "ALL", "不存在", true); QCOMPARE(proxy.rowCount(), 0);
        QCOMPARE(model.statistics(1).value("exceptions").toInt(), 1);
        QCOMPARE(model.statistics(2).value("total").toInt(), 1);
        QCOMPARE(model.statistics(2).value("exceptions").toInt(), 1);
        model.selectRow(0, false);
        QCOMPARE(model.statistics(1).value("selected").toInt(), 1);
        QCOMPARE(model.statistics(2).value("selected").toInt(), 1);
        model.load({}); QCOMPARE(model.statistics(1).value("total").toInt(), 0);
    }
    void displayFiltersDoNotChangeExecutionAndClearPreservesHistory() {
        ProjectFixture f; QVERIFY(configure(f));
        const auto snapshot = StationRemoteCheckRepository::read(f.directory.path());
        QVERIFY(snapshot.error.isEmpty());
        QVector<PointMappingRecord> targets;
        for (const auto &row : snapshot.rows)
            if (row.rcdPointType == 1 && StationRemoteCheckPolicy::hasRcdScdMapping(row)) targets.append(row);
        QCOMPARE(targets.size(), 2);
        QSqlQuery query(f.db);
        QVERIFY(query.exec(QString("UPDATE point_mapping SET check_status='FAIL' WHERE id=%1").arg(targets[0].id)));
        ImportPageState imports; FakeTransport transport; SimulationPageState page(&imports, nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(page.ready());
        page.filter(1, "ALL", "不存在", true);
        page.setColumnFilter(2, "同样不存在");
        QCOMPARE(page.table()->rowCount(), 0);
        QCOMPARE(page.statistics().value("total").toInt(), 2);
        QCOMPARE(page.statistics().value("selected").toInt(), 2);
        QCOMPARE(page.statistics().value("exceptions").toInt(), 1);
        QSignalSpy starts(&page, &SimulationPageState::pointStarted);
        QVERIFY(page.canStart()); page.start("", 10); QVERIFY(page.running());
        QCOMPARE(starts.size(), 1);
        QCOMPARE(starts.first().first().toInt(), targets[0].id);
        QCOMPARE(page.visibleRowForMapping(targets[0].id), -1);
        // Display updates remain usable, but cannot change a running task's type or scope.
        page.filter(2, "FAILED", "", false);
        QCOMPARE(page.statistics().value("total").toInt(), 2);
        QVERIFY(!page.failuresOnly());
        page.clearColumnFilters(); QCOMPARE(page.table()->rowCount(), 2);
        QVERIFY(page.visibleRowForMapping(targets[0].id) >= 0);
        page.clearResults(); QVERIFY(page.running());
        for (int i = 0; i < targets.size(); ++i) {
            QTRY_COMPARE(transport.writes, i + 1);
            emit transport.yxReceived(StationRemoteCheckPolicy::protocolIoa(targets[i]), true, 0, {});
        }
        QTRY_VERIFY(!page.busy());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt(), 2);
        QCOMPARE(page.statistics().value("passed").toInt(), 2);
        QCOMPARE(starts.size(), 2);
        QCOMPARE(page.currentRow(), -1);
        QVERIFY(page.visibleRowForMapping(starts.last().first().toInt()) >= 0);
        QCOMPARE(page.visibleRowForMapping(-1), -1);
        page.clearResults();
        QCOMPARE(page.statistics().value("tested").toInt(), 0);
        QCOMPARE(page.statistics().value("selected").toInt(), 2);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt(), 2);
        page.reload(); QTRY_VERIFY(page.ready());
        QCOMPARE(page.statistics().value("passed").toInt(), 2);
        QVERIFY(query.exec(QString("UPDATE point_mapping SET check_status='FAIL' WHERE id=%1").arg(targets[0].id)));
        page.reload(); QTRY_VERIFY(page.ready());
        page.clearColumnFilters(); page.filter(1, "FAILED", "不存在", false);
        QVERIFY(page.canStart()); page.start("", 10); QVERIFY(page.running());
        QCOMPARE(transport.writes, 3);
        emit transport.yxReceived(StationRemoteCheckPolicy::protocolIoa(targets[0]), true, 0, {});
        QTRY_VERIFY(!page.busy());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt(), 3);
    }
    void readinessSelectionAndAllTypes() {
        ProjectFixture f; QVERIFY(configure(f));
        ImportPageState imports; FakeTransport transport; SimulationPageState page(&imports,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(page.ready());
        QVERIFY(page.canStart()); QVERIFY(!page.requiresTestValue());
        QSignalSpy changes(&page,&SimulationPageState::changed);
        transport.connected104=false; emit transport.channelStateChanged();
        QVERIFY(!changes.isEmpty()); QVERIFY(!page.canStart()); QVERIFY(page.startHint().contains("104"));
        QVERIFY(!page.progress().contains("就绪"));
        transport.connected104=true; transport.serverRunning=false; emit transport.channelStateChanged();
        QVERIFY(!page.canStart()); QVERIFY(page.startHint().contains("服务未启动"));
        transport.serverRunning=true; transport.receiverConnected=false; emit transport.channelStateChanged();
        QVERIFY(!page.canStart()); QVERIFY(page.startHint().contains("接收方接入"));
        transport.receiverConnected=true; emit transport.channelStateChanged(); QVERIFY(page.canStart());
        page.toggleVisible(); QVERIFY(!page.canStart()); QVERIFY(page.startHint().contains("勾选"));
        page.toggleVisible(); page.filter(0,"ALL","",false); QCOMPARE(page.table()->rowCount(),5);
        page.setColumnFilter(2,"不存在"); QCOMPARE(page.table()->rowCount(),0); QVERIFY(page.canStart());
        page.clearColumnFilters(); QCOMPARE(page.table()->rowCount(),5); QVERIFY(page.canStart());
        QVERIFY(selectOnlyPoint(page,1,"信号A")); QCOMPARE(page.table()->rowCount(),1);
        page.start("",100); QVERIFY(page.running()); QVERIFY(!page.canStart());
        const int ioa = page.table()->data(page.table()->index(0,1)).toInt();
        emit transport.yxReceived(ioa,true,0,{});
        QTRY_VERIFY(!page.busy()); QCOMPARE(transport.writes,1);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt(),1);
    }
    void typeAwareValueValidation_data() {
        QTest::addColumn<int>("type"); QTest::addColumn<QString>("value");
        QTest::addColumn<int>("interval"); QTest::addColumn<bool>("valid");
        for (int type=1; type<=4; ++type) {
            for (const QString &value : {QString(),QString("nan"),QString("inf"),QString("1e31"),QString("50"),QString("1e30"),QString("-1e30")})
                QTest::newRow(qPrintable(QString("type%1-%2").arg(type).arg(value.isEmpty()?"empty":value)))
                    << type << value << 100 << ((type==1 || type==3) || value=="50" || value=="1e30" || value=="-1e30");
            for (int interval : {9,10,99,10000,10001,300000,300001})
                QTest::newRow(qPrintable(QString("type%1-interval%2").arg(type).arg(interval)))
                    << type << QString("50") << interval << (interval>=10 && interval<=300000);
        }
    }
    void typeAwareValueValidation() {
        QFETCH(int,type); QFETCH(QString,value); QFETCH(int,interval); QFETCH(bool,valid);
        ProjectFixture f; QVERIFY(configure(f));
        auto snapshot=StationRemoteCheckRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        const auto target=snapshot.rows.first(); QVERIFY(StationRemoteCheckPolicy::hasRcdScdMapping(target));
        QSqlQuery query(f.db);
        QVERIFY2(query.exec(QString("UPDATE rcd_point SET point_type=%1, order_index=100 WHERE id=%2").arg(type).arg(target.rcdPointId)),qPrintable(query.lastError().text()));
        QVERIFY2(query.exec(QString("UPDATE scd_point SET point_type=%1 WHERE id=%2").arg(type).arg(target.scdPointId)),qPrintable(query.lastError().text()));
        ImportPageState imports; FakeTransport transport; SimulationPageState page(&imports,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(page.ready());
        QVERIFY(selectOnlyPoint(page,type,target.rcdPointName)); QCOMPARE(page.table()->rowCount(),1);
        QCOMPARE(page.requiresTestValue(),type==2 || type==4);
        page.start(value,interval); QCOMPARE(page.running(),valid);
        QCOMPARE(transport.writes+transport.commands,valid?1:0);
        if (!valid) QVERIFY(page.message().contains(interval<10 || interval>300000 ? "间隔" : "有效测试值"));
        page.stop();
    }
    void mixedTypesValidateOnlySelectedNumericPoints() {
        ProjectFixture f; QVERIFY(configure(f));
        const auto snapshot=StationRemoteCheckRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        const auto numeric=snapshot.rows.first();
        QSqlQuery query(f.db);
        QVERIFY(query.exec(QString("UPDATE rcd_point SET point_type=2, order_index=100 WHERE id=%1").arg(numeric.rcdPointId)));
        QVERIFY(query.exec(QString("UPDATE scd_point SET point_type=2 WHERE id=%1").arg(numeric.scdPointId)));
        ImportPageState imports; FakeTransport transport; SimulationPageState page(&imports,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(page.ready());
        page.filter(0,"ALL","",false); QCOMPARE(page.table()->rowCount(),5); QVERIFY(page.requiresTestValue());
        page.start("",100); QVERIFY(!page.running()); QCOMPARE(transport.writes,0);
        for (int row=0; row<page.table()->rowCount(); ++row)
            if (page.table()->data(page.table()->index(row,2)).toString()==numeric.rcdPointName) page.selectRow(row,false);
        QVERIFY(!page.requiresTestValue()); page.start("",100); QVERIFY(page.running()); QCOMPARE(transport.writes,1);
        page.stop();
    }
    void enginePauseTypeIsolationAndPersistence() {
        FakeTransport transport;auto data=std::make_shared<MemoryData>();data->points={point()};data->parameters.retryCount=0;data->parameters.timeoutMs=200;data->parameters.sendIntervalMs=0;
        StationRemoteCheckEngine engine(&transport,data,nullptr);QSignalSpy finished(&engine,&StationRemoteCheckEngine::finished);
        engine.startSelected(1,{1});QVERIFY(engine.isRunning());QCOMPARE(transport.writes,1);
        emit transport.ycReceived(1,1,0,{});QVERIFY(data->results.isEmpty());
        engine.pause();emit transport.yxReceived(1,true,0,{});QVERIFY(data->results.isEmpty());
        engine.resume();QCOMPARE(transport.writes,2);emit transport.yxReceived(99,true,0,{});QVERIFY(data->results.isEmpty()); // Foreign IOA cannot complete this point.
        emit transport.yxReceived(1,false,0,{});
        QTRY_COMPARE(finished.size(),1);QCOMPARE(data->results.size(),1);QCOMPARE(data->results.first().status,QString("PASS"));
    }
    void failures_data(){QTest::addColumn<QString>("mode");for(auto m:{"timeout","rejected","save","disconnect","downlink"})QTest::newRow(m)<<QString(m);}
    void failures(){
        QFETCH(QString,mode);FakeTransport transport;auto data=std::make_shared<MemoryData>();data->points={point(1,mode=="downlink"?3:1)};data->parameters.retryCount=mode=="downlink"?3:0;data->parameters.timeoutMs=25;data->parameters.sendIntervalMs=0;
        transport.sendOk=mode!="rejected";data->saveOk=mode!="save";
        StationRemoteCheckEngine engine(&transport,data,nullptr);QSignalSpy done(&engine,&StationRemoteCheckEngine::finished);QVector<PtmResult> results;
        connect(&engine,&StationRemoteCheckEngine::pointFinished,this,[&](const PtmResult&r){results.append(r);});
        engine.startSelected(1,{1});
        if(mode=="save")emit transport.yxReceived(1,true,0,{});
        if(mode=="disconnect"){transport.online=false;emit transport.channelStateChanged();}
        QTRY_COMPARE(done.size(),1);
        if(mode=="disconnect"){QVERIFY(results.isEmpty());QCOMPARE(qvariant_cast<PtmFinishReason>(done.first().at(3)),PtmFinishReason::ChannelDisconnected);}
        else {QCOMPARE(results.size(),1);QCOMPARE(results.first().status,mode=="timeout"||mode=="downlink"?QString("TIMEOUT"):QString("FAIL"));}
        if(mode=="save")QVERIFY(results.first().reason.contains("保存失败"));
        if(mode=="downlink")QCOMPARE(transport.commands,1);
    }
    void legacyControlReferenceNormalization() {
        ImportPageState imports; QmlPointMatchTransport transport(qobject_cast<NetworkPageState*>(imports.network()));
        auto m=point(1,3);m.iedName="IED";m.scdReference="IEDLD0/CSWI1$CO$Pos$";transport.setPoints({m});
        QSignalSpy writes(&transport,&PointMatchTransport::mmsWriteReceived);
        QVERIFY(QMetaObject::invokeMethod(&transport,"onMmsWrite",Q_ARG(QString,QString("LD0/CSWI1$CO$Pos$Oper")),Q_ARG(QVariant,QVariant(true))));
        QCOMPARE(writes.size(),1);QCOMPARE(writes.first().first().toString(),m.scdReference);
    }
    void mmsReferenceIndexReloadAndFallback() {
        ImportPageState imports;
        QmlPointMatchTransport transport(qobject_cast<NetworkPageState*>(imports.network()));
        auto mapping = point(1, PointType::YC);
        mapping.iedName = "IED";
        mapping.scdReference = "IEDLD0/MMXU1$MX$A$phsA$stVal";
        transport.setPoints({mapping});
        QSignalSpy writes(&transport, &PointMatchTransport::mmsWriteReceived);
        const auto write = [&](const QString &reference) {
            return QMetaObject::invokeMethod(&transport, "onMmsWrite",
                Q_ARG(QString, reference), Q_ARG(QVariant, QVariant(42.0)));
        };
        const QString p6Reference = "LD0/MMXU1$MX$A.phsA$mag$f";
        QVERIFY(write(p6Reference));
        QCOMPARE(writes.last().at(0).toString(), mapping.scdReference);
        QCOMPARE(writes.last().at(1).toDouble(), 42.0);
        QVERIFY(write("unknown"));
        QCOMPARE(writes.last().at(0).toString(), QString("unknown"));
        QVERIFY(write(""));
        QVERIFY(writes.last().at(0).toString().isEmpty());
        transport.setPoints({});
        QVERIFY(write(p6Reference));
        QCOMPARE(writes.last().at(0).toString(), p6Reference);
        transport.setPoints({mapping});
        QVERIFY(write(p6Reference));
        QCOMPARE(writes.last().at(0).toString(), mapping.scdReference);
        QCOMPARE(writes.size(), 5);
    }
    void repositoryAndPageExecution(){
        ProjectFixture f;QVERIFY(configure(f));auto snapshot=StationRemoteCheckRepository::read(f.directory.path());QVERIFY2(snapshot.error.isEmpty(),qPrintable(snapshot.error));QCOMPARE(snapshot.rows.size(),5);
        ImportPageState imports;FakeTransport transport;SimulationPageState page(&imports,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));QTRY_VERIFY(page.ready());QCOMPARE(page.table()->rowCount(),2);
        page.start("1",9);QVERIFY(!page.running());QVERIFY(!page.message().isEmpty());
        QLockFile lock(f.directory.filePath(".qmlimport.lock"));QVERIFY(lock.tryLock());page.start("1",100);QVERIFY(!page.running());lock.unlock();
        page.start("1",100);QVERIFY(page.running());
        page.setColumnFilter(2, QStringLiteral("不存在"));
        QCOMPARE(page.table()->rowCount(), 2);
        QVERIFY(page.columnFilters().value(QStringLiteral("2")).toString().isEmpty());
        page.pause();QVERIFY(page.paused());page.resume();
        const auto first = std::find_if(snapshot.rows.cbegin(), snapshot.rows.cend(), [](const auto &point) {
            return point.rcdPointType == 1 && StationRemoteCheckPolicy::hasRcdScdMapping(point);
        });
        QVERIFY(first != snapshot.rows.cend());
        emit transport.yxReceived(StationRemoteCheckPolicy::protocolIoa(*first), false, 0, {});
        QTRY_VERIFY(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt()==1);
        page.stop();QTRY_VERIFY(!page.busy());QVERIFY(page.progress().contains("停止"));
        QVERIFY(lock.tryLock());lock.unlock();
        auto saved=StationRemoteCheckRepository::read(f.directory.path());QVERIFY(saved.error.isEmpty());
        int pass=0;for(const auto&r:saved.rows)pass+=r.checkStatus=="PASS";QCOMPARE(pass,1);
        QCOMPARE(f.scalar("SELECT acceptor_name FROM point_acceptance_record LIMIT 1").toString(),QStringLiteral("本地操作员"));
        QSqlQuery q(f.db);QVERIFY(q.exec("DROP TABLE point_match_config"));QVERIFY(!StationRemoteCheckRepository::read(f.directory.path()).error.isEmpty());
    }
    void resultTransactionRollbackAndInvalidConfig() {
        ProjectFixture f;QVERIFY(configure(f));auto snapshot=StationRemoteCheckRepository::read(f.directory.path());QVERIFY(snapshot.error.isEmpty());
        StationRemoteCheckRepository repository(snapshot);PtmResult result;result.mappingId=snapshot.rows.first().id;result.status="PASS";
        PointAcceptanceMetadata metadata;metadata.acceptanceTime=QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
        const auto before=f.scalar("SELECT check_status FROM point_mapping WHERE id="+QString::number(result.mappingId));
        QSqlQuery q(f.db);QVERIFY(q.exec("CREATE TRIGGER reject_acceptance BEFORE INSERT ON point_acceptance_record BEGIN SELECT RAISE(ABORT,'injected'); END"));
        QVERIFY(!repository.save(result,metadata));QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt(),0);
        QCOMPARE(f.scalar("SELECT check_status FROM point_mapping WHERE id="+QString::number(result.mappingId)),before);
        PointMatchConfigStore config;config.setDatabase(f.db);auto parameters=config.load(1);parameters.timeoutMs=-1;QVERIFY(config.save(1,parameters));
        QVERIFY(!StationRemoteCheckRepository::read(f.directory.path()).error.isEmpty());
    }
    void qmlLayoutAndGuards(){
        ProjectFixture f;QVERIFY(configure(f));ImportPageState imports;WorkflowState workflow;
        const auto initial = StationRemoteCheckRepository::read(f.directory.path());
        QVERIFY(initial.error.isEmpty());
        int failedMapping = 0;
        for (const auto &point : initial.rows)
            if (point.rcdPointType == 1 && StationRemoteCheckPolicy::hasRcdScdMapping(point)) { failedMapping = point.id; break; }
        QVERIFY(failedMapping > 0);
        QSqlQuery seed(f.db);
        QVERIFY(seed.exec(QString("UPDATE point_mapping SET check_status='FAIL' WHERE id=%1").arg(failedMapping)));
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));auto *s=qobject_cast<SimulationPageState*>(imports.simulation());QTRY_VERIFY(s->ready());workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QList<QQmlError>warnings;connect(&engine,&QQmlApplicationEngine::warnings,this,[&](const QList<QQmlError>&w){warnings+=w;});
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1920,1000);QTest::qWait(150);
        s->start("50",400);QVERIFY(!s->running());QVERIFY(s->message().contains("连接当前"));
        s->toggleVisible();s->showDetails(0);QVERIFY(!s->details().isEmpty());s->filter(2,"ALL","",false);QCOMPARE(s->table()->rowCount(),1);s->filter(1,"ALL","",false);
        const auto findItem = [](auto &&self, QQuickItem *item, const QString &name) -> QQuickItem * {
            if (item->objectName() == name) return item;
            for (auto *child : item->childItems()) if (auto *found = self(self, child, name)) return found;
            return nullptr;
        };
        auto *startButton = findItem(findItem, window->contentItem(), "btn_simulation_start"); QVERIFY(startButton);
        auto *startTip = startButton->findChild<QObject *>("tip_btn_simulation_start"); QVERIFY(startTip);
        QVERIFY(!startButton->isEnabled());
        QCOMPARE(startTip->property("text").toString(), s->startHint());
        QVERIFY(startTip->property("text").toString().contains("104 通道未连接"));
        // The failed direct start adds a message above the toolbar; wait for its layout before targeting the button.
        QTest::qWait(50);
        QTest::mouseMove(window, startButton->mapToScene(QPointF(startButton->width()/2, startButton->height()/2)).toPoint());
        QTRY_VERIFY(startTip->property("visible").toBool());
        if (qEnvironmentVariableIsSet("PMG_QML_SIMULATION_HINT_CAPTURE")) {
            QTest::qWait(50);
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("PMG_QML_SIMULATION_HINT_CAPTURE")));
        }
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            startButton->mapToScene(QPointF(startButton->width()/2, startButton->height()/2)).toPoint());
        QVERIFY(!s->running());
        QTest::mouseMove(window, QPoint(1, 1));
        QTRY_VERIFY(!startTip->property("visible").toBool());
        QVERIFY(!findItem(findItem,window->contentItem(),"btn_simulation_exceptions"));
        auto *filterButton=findItem(findItem,window->contentItem(),"btn_simulation_filter"); QVERIFY(filterButton);
        auto *filterMenu=window->findChild<QObject *>("btn_simulation_filter_menu"); QVERIFY(filterMenu);
        auto *exceptions=qobject_cast<QQuickItem *>(filterMenu->findChild<QObject *>("act_simulation_filter_exceptions")); QVERIFY(exceptions);
        QCOMPARE(exceptions->property("text").toString(),QStringLiteral("异常"));
        QVERIFY(exceptions->property("checkable").toBool());
        QVERIFY(filterButton->isEnabled()); QVERIFY(exceptions->isEnabled()); QVERIFY(!s->failuresOnly());
        const auto openFilterMenu = [&] {
            QTest::qWait(50);
            if (!filterButton->isVisible() || !filterButton->isEnabled()) return false;
            filterButton->forceActiveFocus();
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,
                filterButton->mapToScene(QPointF(filterButton->width()/2,filterButton->height()/2)).toPoint());
            return QTest::qWaitFor([&]{return filterMenu->property("opened").toBool() && exceptions->isVisible();});
        };
        const auto clickExceptionCategory = [&] {
            if (!openFilterMenu()) return false;
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,
                exceptions->mapToScene(QPointF(exceptions->width()/2,exceptions->height()/2)).toPoint());
            return QTest::qWaitFor([&]{return !filterMenu->property("visible").toBool();});
        };
        QCOMPARE(s->statistics().value("exceptions").toInt(), 1);
        QVERIFY(clickExceptionCategory()); QVERIFY(s->failuresOnly());
        QVERIFY(exceptions->property("checked").toBool());
        QCOMPARE(s->table()->rowCount(), 1);
        filterButton->forceActiveFocus(); QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(filterMenu->property("opened").toBool());
        exceptions->forceActiveFocus(); QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(!s->failuresOnly()); QCOMPARE(s->table()->rowCount(), 2);
        QTRY_VERIFY(!filterMenu->property("visible").toBool());
        QVERIFY(!exceptions->property("checked").toBool());
        QTRY_VERIFY(filterButton->hasActiveFocus());
        auto *settings=findItem(findItem,window->contentItem(),"btn_simulation_settings"); QVERIFY(settings);
        auto *panelSettings=window->findChild<QObject *>("panel_simulation"); QVERIFY(panelSettings);
        auto *backendAction=findItem(findItem,window->contentItem(),"btn_simulation_backend"); QVERIFY(backendAction);
        QVERIFY(backendAction->isVisible()); QVERIFY(backendAction->isEnabled());
        auto *statusBar=findItem(findItem,window->contentItem(),"bar_workflow_status"); QVERIFY(statusBar);
        const auto inStatusBar = [&](QQuickItem *item) {
            while (item && item != statusBar) item=item->parentItem();
            return item == statusBar;
        };
        auto *counts=findItem(findItem,window->contentItem(),"lbl_simulation_counts"); QVERIFY(counts);
        QVERIFY(counts->isVisible()); QVERIFY(inStatusBar(counts));
        QVERIFY(counts->property("pointSummary").toString().startsWith(QStringLiteral("遥信总点数 2")));
        auto *connections=findItem(findItem,window->contentItem(),"grp_simulation_connections"); QVERIFY(connections);
        QVERIFY(connections->isVisible()); QVERIFY(inStatusBar(connections));
        auto *panelItem=qobject_cast<QQuickItem *>(panelSettings); QVERIFY(panelItem);
        QVERIFY(!findItem(findItem,panelItem,"grp_simulation_connections"));
        QVERIFY(!findItem(findItem,panelItem,"lbl_simulation_counts"));
        auto *backendParent=backendAction->parentItem();
        while (backendParent && backendParent != statusBar) backendParent=backendParent->parentItem();
        QCOMPARE(backendParent,statusBar);
        auto *backendImport=findItem(findItem,window->contentItem(),"btn_backend_import"); QVERIFY(backendImport);
        QVERIFY(!backendImport->isVisible());
        QVERIFY(!panelSettings->property("backendView").toBool());
        QVERIFY(QMetaObject::invokeMethod(backendAction,"clicked"));
        QTRY_VERIFY(panelSettings->property("backendView").toBool());
        QTRY_VERIFY(backendImport->isVisible());
        QCOMPARE(backendAction->property("text").toString(),QStringLiteral("返回远动校核"));
        QVERIFY(QMetaObject::invokeMethod(backendAction,"clicked"));
        QTRY_VERIFY(!panelSettings->property("backendView").toBool());
        QVERIFY(!backendImport->isVisible());
        QCOMPARE(backendAction->property("text").toString(),QStringLiteral("后台验证"));
        QCOMPARE(s->table()->rowCount(),2);
        // The bottom bar is reconstructed when returning from backend verification.
        QTRY_VERIFY((counts=findItem(findItem,window->contentItem(),"lbl_simulation_counts")) && counts->isVisible());
        QTRY_VERIFY((connections=findItem(findItem,window->contentItem(),"grp_simulation_connections")) && connections->isVisible());
        QVERIFY(inStatusBar(counts)); QVERIFY(inStatusBar(connections));
        QVERIFY(!panelSettings->property("settingsExpanded").toBool());
        QVERIFY(QMetaObject::invokeMethod(settings,"clicked"));
        QTRY_VERIFY(panelSettings->property("settingsExpanded").toBool());
        auto *channel=findItem(findItem,window->contentItem(),"btn_simulation_channel"); QVERIFY(channel);
        QVERIFY(QMetaObject::invokeMethod(channel,"clicked")); QCOMPARE(workflow.currentPage(),2);
        QTRY_VERIFY(!backendAction->isVisible());
        workflow.setCurrentPage(3); QTest::qWait(100);
        QVERIFY(backendAction->isVisible());
        QVERIFY(findItem(findItem,window->contentItem(),"btn_simulation_yxstrategy"));
        QVERIFY(findItem(findItem,window->contentItem(),"btn_simulation_yxresume"));
        auto *strategyKind=findItem(findItem,window->contentItem(),"cmb_simulation_strategy");QVERIFY(strategyKind);
        QCOMPARE(strategyKind->property("count").toInt(),5);
        QVERIFY(strategyKind->setProperty("currentIndex",4));
        auto *offset=findItem(findItem,window->contentItem(),"le_simulation_ycoffset");QVERIFY(offset);QTRY_VERIFY(offset->isVisible());
        QVERIFY(findItem(findItem,window->contentItem(),"le_simulation_yctolerance"));
        QVERIFY(strategyKind->setProperty("currentIndex",0));
        QVERIFY(QMetaObject::invokeMethod(settings,"clicked"));
        QTRY_VERIFY(!panelSettings->property("settingsExpanded").toBool());
        auto *start=findItem(findItem,window->contentItem(),"btn_simulation_start"); QVERIFY(start); QVERIFY(!start->isEnabled());
        auto *value=findItem(findItem,window->contentItem(),"le_simulation_testvalue"); QVERIFY(value); QVERIFY(!value->isVisible());
        auto *type=findItem(findItem,window->contentItem(),"tab_simulation_type"); QVERIFY(type);
        QCOMPARE(type->property("count").toInt(),2);
        QCOMPARE(type->property("currentIndex").toInt(),0);
        QCOMPARE(s->table()->rowCount(),2);
        QCOMPARE(s->table()->data(s->table()->index(0,1)).toInt(), 3);
        QCOMPARE(s->table()->data(s->table()->index(1,1)).toInt(), 7);
        QCOMPARE(s->table()->data(s->table()->index(0,10)).toString(),QStringLiteral("遥信"));
        const auto clickType = [&](int index) {
            auto *button=findItem(findItem,window->contentItem(),"tab_simulation_type_"+QString::number(index));
            if(!button)return false;
            QTest::qWait(100);
            if(!QTest::qWaitFor([&]{return button->isVisible() && button->isEnabled() && button->width()>0 && button->height()>0;}))return false;
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,
                button->mapToScene(QPointF(button->width()/2,button->height()/2)).toPoint());
            return true;
        };
        auto *search = findItem(findItem, window->contentItem(), "le_simulation_search"); QVERIFY(search);
        auto *clearDisplay=findItem(findItem,window->contentItem(),"btn_simulation_clear_results"); QVERIFY(clearDisplay);
        QCOMPARE(clearDisplay->property("text").toString(),QStringLiteral("清空显示"));
        const auto clearSearch = [&] {
            return search->setProperty("text",QString()) && QMetaObject::invokeMethod(search,"textEdited");
        };
        QVERIFY(clickType(1));
        QTRY_COMPARE(type->property("currentIndex").toInt(),1);
        QCOMPARE(s->table()->rowCount(),1);
        QCOMPARE(s->table()->data(s->table()->index(0,10)).toString(),QStringLiteral("遥测"));
        QCOMPARE(s->statistics().value("total").toInt(), 1);
        QCOMPARE(s->statistics().value("exceptions").toInt(), 0);
        counts=findItem(findItem,window->contentItem(),"lbl_simulation_counts"); QVERIFY(counts);
        QVERIFY(counts->property("pointSummary").toString().startsWith(QStringLiteral("遥测总点数 1")));
        QVERIFY(filterButton->isEnabled()); QVERIFY(exceptions->isEnabled());
        QVERIFY(clickExceptionCategory()); QVERIFY(s->failuresOnly());
        QVERIFY(exceptions->property("checked").toBool()); QCOMPARE(s->table()->rowCount(),0);
        QVERIFY(clickExceptionCategory()); QVERIFY(!s->failuresOnly());
        QVERIFY(!exceptions->property("checked").toBool()); QCOMPARE(s->table()->rowCount(),1);
        QVERIFY(search->setProperty("text",QStringLiteral("不存在的点")));
        QVERIFY(QMetaObject::invokeMethod(search,"textEdited"));
        QCOMPARE(s->table()->rowCount(),0);
        QVERIFY(clearSearch());
        QCOMPARE(search->property("text").toString(),QString());
        QCOMPARE(type->property("currentIndex").toInt(),1);
        QCOMPARE(s->table()->rowCount(),1);
        QVERIFY(clickType(0));
        QTRY_COMPARE(type->property("currentIndex").toInt(),0);
        QCOMPARE(s->table()->rowCount(),2);
        QCOMPARE(s->visibleSelectionState(), int(Qt::Unchecked));
        s->selectRow(0, true);
        QCOMPARE(s->visibleSelectionState(), int(Qt::PartiallyChecked));
        s->toggleVisible();
        QCOMPARE(s->visibleSelectionState(), int(Qt::Checked));
        QVERIFY(!findItem(findItem, window->contentItem(), "le_simulation_column_2"));
        QVERIFY(search->setProperty("text", QStringLiteral("信号A")));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QCOMPARE(s->table()->rowCount(), 1);
        QCOMPARE(s->visibleSelectionState(), int(Qt::Checked));
        QVERIFY(search->setProperty("text", QStringLiteral("不存在的点")));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QCOMPARE(s->table()->rowCount(), 0);
        QCOMPARE(s->visibleSelectionState(), int(Qt::Unchecked));
        QVERIFY(clearSearch()); QCOMPARE(s->table()->rowCount(),2);
        QCOMPARE(search->property("text").toString(), QString());
        QCOMPARE(type->property("currentIndex").toInt(),0);
        QTest::qWait(50);
        auto *pointTable=findItem(findItem,window->contentItem(),"tbv_simulation_points"); QVERIFY(pointTable);
        auto *frozenTable=findItem(findItem,window->contentItem(),"tbv_simulation_frozen_points"); QVERIFY(frozenTable);
        // TableView keeps pooled delegates alive; inspect the cell currently in the table.
        const auto nameCell = [&] {
            QQuickItem *item = nullptr;
            if (!QMetaObject::invokeMethod(frozenTable, "itemAtCell", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(QPoint, QPoint(2, 0))))
                QTest::qFail("TableView cell lookup failed", __FILE__, __LINE__);
            return item;
        };
        auto *cell=nameCell(); QVERIFY(cell);
        QVERIFY(pointTable->setProperty("contentX", 120));
        QTest::qWait(50);
        QVERIFY(nameCell() && nameCell()->isVisible());
        QCOMPARE(nameCell()->property("display").toString(), QStringLiteral("信号B"));
        QVERIFY(pointTable->setProperty("contentX", 0));
        const auto selectionBeforeCopy = s->visibleSelectionState();
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
            cell->mapToScene(QPointF(cell->width()/2, cell->height()/2)).toPoint());
        auto *copyMenu = window->findChild<QObject *>("menu_simulation_cell"); QVERIFY(copyMenu);
        QTRY_VERIFY(copyMenu->property("visible").toBool());
        auto *copyCell = copyMenu->findChild<QObject *>("menu_table_copy_cell"); QVERIFY(copyCell);
        QVERIFY(QMetaObject::invokeMethod(copyCell, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("信号B"));
        QCOMPARE(s->visibleSelectionState(), selectionBeforeCopy);
        QVERIFY(QMetaObject::invokeMethod(copyMenu, "close"));
        QQuickItem *selectionCell = nullptr;
        QVERIFY(QMetaObject::invokeMethod(frozenTable, "itemAtCell", Q_RETURN_ARG(QQuickItem *, selectionCell), Q_ARG(QPoint, QPoint(0, 0))));
        QVERIFY(selectionCell);
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
            selectionCell->mapToScene(QPointF(selectionCell->width()/2, selectionCell->height()/2)).toPoint());
        QTRY_VERIFY(copyMenu->property("visible").toBool());
        QVERIFY(!copyCell->property("enabled").toBool());
        QCOMPARE(s->visibleSelectionState(), selectionBeforeCopy);
        QVERIFY(QMetaObject::invokeMethod(copyMenu, "close"));
        cell->forceActiveFocus(); QTest::keyClick(window,Qt::Key_Return);
        auto *detail=window->findChild<QObject*>("dlg_simulation_details"); QVERIFY(detail); QTRY_VERIFY(detail->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(detail,"close"));
        QTRY_VERIFY(!detail->property("visible").toBool());
        auto *header=findItem(findItem,window->contentItem(),"header_simulation"); QVERIFY(header);
        auto *frozenHeader=findItem(findItem,window->contentItem(),"header_simulation_frozen"); QVERIFY(frozenHeader);
        const auto findGrip = [&](auto &&self, QQuickItem *item) -> QQuickItem * {
            if (item->objectName() == "drag_simulation_column_2" && item->isVisible()) return item;
            for (auto *child : item->childItems()) if (auto *found = self(self, child)) return found;
            return nullptr;
        };
        auto *grip=findGrip(findGrip,frozenHeader); QVERIFY(grip);
        const auto dragColumn = [&](int delta) {
            const QPoint start=grip->mapToScene(QPointF(grip->width()/2,grip->height()/2)).toPoint();
            QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,start);
            QTest::mouseMove(window,start+QPoint(delta,0),30);
            QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,start+QPoint(delta,0));
            // Resizing a frozen table may recycle its header delegates.
            QTest::qWait(50);
            grip = findGrip(findGrip, frozenHeader);
        };
        QVERIFY(nameCell()); const qreal originalWidth=nameCell()->width();
        dragColumn(60);
        QTRY_VERIFY(nameCell() && qAbs(nameCell()->width()-originalWidth-60)<2);
        QVERIFY(grip); QCOMPARE(grip->parentItem()->width(),nameCell()->width());
        dragColumn(-30);
        QTRY_VERIFY(nameCell() && qAbs(nameCell()->width()-originalWidth-30)<2);
        const qreal resizedWidth=nameCell()->width();
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, header->mapToScene(QPointF(120,20)).toPoint());
        auto *columnMenu=window->findChild<QObject *>("menu_simulation_columns"); QVERIFY(columnMenu);
        QTRY_VERIFY(columnMenu->property("visible").toBool());
        QTRY_VERIFY(columnMenu->property("opened").toBool());
        auto *panel=window->findChild<QObject *>("panel_simulation"); QVERIFY(panel);
        const auto hidden = [&] { return panel->property("hiddenColumns").value<QJSValue>().toVariant().toMap(); };
        auto *nameColumn=window->findChild<QObject *>("menu_simulation_column_2"); QVERIFY(nameColumn);
        QVERIFY(QMetaObject::invokeMethod(nameColumn,"triggered")); QVERIFY(hidden().value("2").toBool());
        QTRY_VERIFY(!nameCell() || !nameCell()->isVisible());
        QCOMPARE(s->table()->rowCount(),2);
        QVERIFY(search->setProperty("text", QStringLiteral("信号A")));
        QVERIFY(QMetaObject::invokeMethod(search,"textEdited")); QCOMPARE(s->table()->rowCount(),1);
        QVERIFY(clearSearch()); QCOMPARE(s->table()->rowCount(),2);
        QVERIFY(hidden().value("2").toBool()); // Editing search preserves column visibility.
        QVERIFY(QMetaObject::invokeMethod(nameColumn,"triggered")); QVERIFY(!hidden().value("2").toBool());
        QTRY_VERIFY(nameCell() && qAbs(nameCell()->width()-resizedWidth)<2);
        grip=findGrip(findGrip,frozenHeader); QVERIFY(grip);
        QTRY_VERIFY(grip->isVisible() && qAbs(grip->parentItem()->width()-resizedWidth)<2);
        QVERIFY(QMetaObject::invokeMethod(columnMenu,"close"));
        QTRY_VERIFY(!columnMenu->property("visible").toBool());
        dragColumn(-1000);
        QTRY_VERIFY(nameCell() && nameCell()->width()==64.0);
        QVERIFY(grip); QCOMPARE(grip->parentItem()->width(),nameCell()->width());
        const QPoint resetGrip=grip->mapToScene(QPointF(grip->width()/2,grip->height()/2)).toPoint();
        QTest::mouseDClick(window,Qt::LeftButton,Qt::NoModifier,resetGrip);
        QTRY_VERIFY(nameCell() && qAbs(nameCell()->width()-originalWidth)<2);
        auto *allColumns=window->findChild<QObject *>("menu_simulation_columns_all"); QVERIFY(allColumns);
        QVERIFY(QMetaObject::invokeMethod(allColumns,"triggered")); QVERIFY(hidden().isEmpty());
        for (int index=1; index<s->table()->columnCount(); ++index) {
            auto *item=window->findChild<QObject *>("menu_simulation_column_"+QString::number(index)); QVERIFY(item);
            QVERIFY(QMetaObject::invokeMethod(item,"triggered"));
        }
        auto *selectionColumn=window->findChild<QObject *>("menu_simulation_column_0"); QVERIFY(selectionColumn);
        QVERIFY(!selectionColumn->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(selectionColumn,"triggered"));
        QVERIFY(!hidden().value("0").toBool()); // Keep at least one column and a reachable header.
        QVERIFY(QMetaObject::invokeMethod(allColumns,"triggered")); QVERIFY(hidden().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(columnMenu,"close"));
        QVERIFY(clickType(1));
        QTRY_COMPARE(type->property("currentIndex").toInt(),1);
        s->reload(); QTRY_VERIFY(s->ready());
        QCOMPARE(type->property("currentIndex").toInt(),1);
        QCOMPARE(s->table()->rowCount(),1);
        QCOMPARE(s->table()->data(s->table()->index(0,10)).toString(),QStringLiteral("遥测"));
        workflow.setCurrentPage(3);
        QTRY_COMPARE(workflow.currentPage(),3);
        QTRY_VERIFY(type->isVisible());
        QCOMPARE(type->property("currentIndex").toInt(),1);
        QCOMPARE(s->table()->data(s->table()->index(0,10)).toString(),QStringLiteral("遥测"));
        QVERIFY(clickType(0));
        QTRY_COMPARE(type->property("currentIndex").toInt(),0);
        QCOMPARE(s->table()->rowCount(),2);
        QVERIFY(search->setProperty("text",QStringLiteral("信号")));
        QVERIFY(QMetaObject::invokeMethod(search,"textEdited"));
        QVERIFY(clickExceptionCategory()); QVERIFY(s->failuresOnly());
        QCOMPARE(s->table()->rowCount(),1);
        QVERIFY(clearDisplay->isEnabled());
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,
            clearDisplay->mapToScene(QPointF(clearDisplay->width()/2,clearDisplay->height()/2)).toPoint());
        QTRY_VERIFY(!s->failuresOnly());
        QVERIFY(!exceptions->property("checked").toBool());
        QCOMPARE(search->property("text").toString(),QStringLiteral("信号"));
        QCOMPARE(s->table()->rowCount(),2);
        QCOMPARE(s->statistics().value("tested").toInt(),0);
        QCOMPARE(s->statistics().value("exceptions").toInt(),0);
        QCOMPARE(f.scalar("SELECT check_status FROM point_mapping WHERE id="+QString::number(failedMapping)).toString(),QStringLiteral("FAIL"));
        s->reload(); QTRY_VERIFY(s->ready());
        QCOMPARE(s->statistics().value("tested").toInt(),1);
        QCOMPARE(s->statistics().value("exceptions").toInt(),1);
        QVERIFY(clearSearch()); QCOMPARE(s->table()->rowCount(),2);
        window->resize(820,650); QTest::qWait(50); window->resize(1420,900); QTest::qWait(50);
        workflow.setTheme(2);QTest::qWait(50);workflow.setTheme(0);QTest::qWait(50);
        const auto capture=qEnvironmentVariable("PMG_QML_SIMULATION_CAPTURE");
        if (!capture.isEmpty()) {
            QTRY_VERIFY(workflow.canEnter(3));
            workflow.setCurrentPage(3);
            QTRY_COMPARE(workflow.currentPage(),3);
            QTRY_VERIFY(type->isVisible());
            QVERIFY(panel->setProperty("hiddenColumns", QVariant::fromValue(engine.evaluate("({8: true, 9: true, 10: true})"))));
            workflow.setTheme(1);
            window->resize(1440, 900);
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(capture));
        }
        for(const auto&w:warnings)qWarning()<<w;QCOMPARE(warnings.size(),0);
        imports.closeProject();QTRY_VERIFY(!s->ready());QCOMPARE(s->table()->rowCount(),0);
    }
};
int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setAttribute(Qt::AA_Use96Dpi, true);
    QmlSimulationTest test;
    auto arguments = app.arguments();
    const bool workflow = arguments.removeOne(QStringLiteral("--workflow"));
    const bool persistence = arguments.removeOne(QStringLiteral("--persistence"));
    if (workflow && persistence) return 2;
    if (workflow || persistence) {
        // Keep all cases covered without extending the per-group timeout. New slots belong
        // to the workflow group unless explicitly assigned to the persistence stress group.
        const QSet<QString> persistenceCases{
            "sequenceAsyncSaveGatesDispatchAndStop", "sequenceAsyncFailureRetryClosesWithoutDispatch",
            "sequenceAsyncHoldingSaveDoesNotReuseGiTimeout", "sequenceFourChannelLargeGiAndCapacity",
            "sequencePageDestructionSettlesPendingSave", "sequenceTeardownPreservesImmediateAndLateReceipts",
            "batchDeltaSnapshotsReconstructAuditAndRemainAppendOnly", "preparedSoeFailureCanFinishAndRetry"};
        QSet<QString> foundPersistenceCases;
        int selected = 0;
        const auto *meta = test.metaObject();
        for (int i = meta->methodOffset(); i < meta->methodCount(); ++i) {
            const auto method = meta->method(i);
            const auto name = QString::fromLatin1(method.name());
            if (method.methodType() != QMetaMethod::Slot || method.parameterCount() != 0
                || name == "initTestCase" || name == "cleanupTestCase" || name.endsWith("_data")) continue;
            const bool isPersistence = persistenceCases.contains(name);
            if (isPersistence) foundPersistenceCases.insert(name);
            if (isPersistence == persistence) { arguments.append(name); ++selected; }
        }
        if (!selected || foundPersistenceCases != persistenceCases) {
            qCritical("Simulation test groups do not cover the registered persistence cases.");
            return 2;
        }
    }
    return QTest::qExec(&test, arguments);
}
#include "qmlsimulationtest.moc"
