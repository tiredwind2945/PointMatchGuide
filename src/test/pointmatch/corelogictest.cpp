// 核心纯逻辑回归测试：不依赖数据库、界面或外部网络。
// 覆盖对点值判定、IEC 61850 引用匹配及后台告警核对的关键边界。
#include "pointmatch/stationremotecheck/core/backendverifier.h"
#include "pointmatch/common/core/ptmverifier.h"
#include "projectdata/pointtypes.h"
#include "projectdata/matching/refmatcher.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QSet>
#include <QJsonArray>
#include <algorithm>

#include <cmath>
#include <cstdio>

namespace {

int g_failures = 0;

#define CHECK(condition, message)                                                    \
    do {                                                                             \
        if (condition)                                                               \
            std::printf("OK:   %s\n", message);                                    \
        else {                                                                       \
            std::printf("FAIL: %s (%s:%d)\n", message, __FILE__, __LINE__);         \
            ++g_failures;                                                            \
        }                                                                            \
    } while (false)

void testPtmVerifier()
{
    std::printf("--- 对点判定 ---\n");
    CHECK(PtmVerifier::verifyYX(true, true, 0, true), "遥信同值且品质 GOOD 通过");
    CHECK(!PtmVerifier::verifyYX(true, false, 0, true), "遥信值不一致失败");

    // IV/OV/BL/SB/NT 均应在要求好品质时阻断。
    for (const quint8 badQuality : {quint8(0x80), quint8(0x40), quint8(0x10),
                                    quint8(0x08), quint8(0x04)}) {
        CHECK(!PtmVerifier::verifyYX(true, true, badQuality, true),
              "遥信坏品质被拒绝");
        CHECK(PtmVerifier::verifyYX(true, true, badQuality, false),
              "关闭品质要求后只比较遥信值");
    }

    double error = -1.0;
    CHECK(PtmVerifier::verifyYC(100.0, 100.5, 0.5, 0, true, &error),
          "遥测误差等于阈值时通过");
    CHECK(std::fabs(error - 0.5) < 1e-9, "遥测相对误差计算正确");
    CHECK(!PtmVerifier::verifyYC(100.0, 100.51, 0.5, 0, true, &error),
          "遥测误差超过阈值时失败");
    CHECK(PtmVerifier::verifyYC(0.0, 0.005, 0.5, 0, true, &error),
          "发送零值时按最小基准计算误差");
    CHECK(!PtmVerifier::verifyYC(10.0, 10.0, 1.0, 0x80, true, &error),
          "遥测值一致但品质无效仍失败");
}

void testRefMatcher()
{
    std::printf("--- Reference 匹配 ---\n");
    const QString rcd = QStringLiteral("IED1/LD0$ST$Pos$stVal$q");
    CHECK(RefMatcher::normalizeRcdRef(rcd)
              == QStringLiteral("IED1/LD0$ST$Pos$stVal.q"),
          "第 3 个美元符后的分隔符归一化");
    CHECK(RefMatcher::extractLikePrefix(rcd)
              == QStringLiteral("IED1/LD0$ST$Pos.stVal"),
          "提取点引用前缀");

    QSet<QString> refs{QStringLiteral("IED1/LD0$ST$Pos$stVal.q"),
                       QStringLiteral("IED2/LD0$MX$A.phsA.cVal.mag.f")};
    CHECK(RefMatcher::scdContains(refs, rcd), "归一化后可匹配 SCD Reference");
    CHECK(RefMatcher::scdContains(
              refs, QStringLiteral("IED2/LD0$MX$A$phsA$cVal$mag$f")),
          "多层 RCD Reference 完整规范化匹配");
    CHECK(!RefMatcher::scdContains(refs, QStringLiteral("IED9/LD0$ST$Pos$stVal")),
          "不同 IED 的引用不能误匹配");
    CHECK(RefMatcher::extractLikePrefix(QStringLiteral("invalid")).isEmpty(),
          "非法引用不产生前缀");
    CHECK(RefMatcher::alternateStateLeafReference(
              QStringLiteral("IED1/LD0$ST$Op$general"))
              == QStringLiteral("IED1/LD0$ST$Op$stVal"),
          "兼容 RCD general 状态叶子与 SCD stVal 状态叶子");
    CHECK(RefMatcher::alternateStateLeafReference(
              QStringLiteral("IED1/LD0$ST$Op$stVal"))
              == QStringLiteral("IED1/LD0$ST$Op$general"),
          "兼容 SCD stVal 状态叶子与 RCD general 状态叶子");
    CHECK(RefMatcher::alternateStateLeafReference(
              QStringLiteral("IED1/LD0$MX$A$mag$f")).isEmpty(),
          "非状态叶子不得放宽匹配");

    // 对象和叶子必须区分；完整路径之前/之后的不同分隔符不改变层级。
    const QString value = QStringLiteral("C_B5011XMEAS/CBMMXU1$MX$A$phsA$cVal$mag$f");
    const QString ancestor = QStringLiteral("C_B5011XMEAS/CBMMXU1$MX$A$phsA");
    QVector<RefMatcher::Entry> entries{
        {value, "MX", "C_B5011X", "MEAS", 1},
        {"C_B5011XLD0/GGIO1$ST$Alm10$stVal", "ST", "C_B5011X", "LD0", 2}};
    RefMatcher::Index index(entries);
    CHECK(index.match(value).complete(), "唯一完整引用可自动匹配");
    const QString persistedState =
        QStringLiteral("ZY1002PROT/sysGGIO1$ST$Ind1$stVal");
    const RefMatcher::Index legacyMetadata({
        {persistedState, "ST", "ZY1002PROT", "", 3, false}});
    CHECK(legacyMetadata.match(persistedState).complete(),
          "完整stVal引用不因旧记录缺少da_name降级为部分匹配");
    CHECK(index.domainProblem(value).isEmpty(), "IED和LD拼接域不能误报IED不存在");
    CHECK(index.domainProblem("C_B5011XBAD/GGIO1$ST$Alm1$stVal").contains("逻辑设备"),
          "已知IED的未知逻辑设备单独报告");
    CHECK(index.match(ancestor).kind == RefMatcher::MatchKind::Partial,
          "仅命中一个后代也只能是部分匹配");
    const QString object = "C_B5011XLD0/GGIO1$ST$Alm10";
    CHECK(index.match(object).kind == RefMatcher::MatchKind::ObjectValue
              && index.match(object).complete(), "遥信对象唯一直接状态值可关联");
    CHECK(RefMatcher::Index({{object + "$general", "ST", "C_B5011X", "LD0", 3}})
              .match(object).complete(), "唯一general状态值可关联");
    CHECK(!RefMatcher::Index({{object + "$sub$stVal", "ST", "C_B5011X", "LD0", 3}})
              .match(object).complete(), "多层对象不能推测状态值");
    CHECK(!RefMatcher::Index({{object + "$q", "ST", "C_B5011X", "LD0", 3}})
              .match(object).complete(), "品质属性不能作为状态值");
    CHECK(RefMatcher::Index({{object + "$stVal", "ST", "C_B5011X", "LD0", 3},
                             {object + "$general", "ST", "C_B5011X", "LD0", 4}})
              .match(object).kind == RefMatcher::MatchKind::Ambiguous,
          "多个候选不能自动选择状态值");
    CHECK(!RefMatcher::Index({{object, "ST", "C_B5011X", "LD0", 3, false}})
              .match(object).complete(), "未展开对象不能自动关联");
    CHECK(!RefMatcher::Index({{ancestor.left(ancestor.lastIndexOf('$')), "MX", "C_B5011X", "MEAS", 9}})
              .match(ancestor.left(ancestor.lastIndexOf('$'))).complete(),
          "未展开的DO对象不能因字符串相等判为完整叶子");
    CHECK(!RefMatcher::Index({{ancestor, "MX", "C_B5011X", "MEAS", 10, false}})
              .match(ancestor).complete(),
          "缺少da_name的多层SDO仍不能冒充值叶子");
    CHECK(index.match("C_B5011XLD0/GGIO1$ST$Alm1$stVal").kind == RefMatcher::MatchKind::Missing,
          "Alm1不能匹配Alm10");
    CHECK(index.match("C_B5011XMEAS/CBMMXU1$MX$A$phsA$mag$f").kind == RefMatcher::MatchKind::Missing,
          "不能省略cVal伪造叶子等价");
    entries.append({"C_B5011XMEAS/CBMMXU1$MX$A.phsA.cVal.mag.f", "MX", "C_B5011X", "MEAS", 3});
    CHECK(RefMatcher::Index(entries).match(value).kind == RefMatcher::MatchKind::Ambiguous,
          "同一规范引用的多个记录不能自动选择第一条");
    CHECK(RefMatcher::signalKind("Gate.LD0.C_B5011X.netAErr") == RefMatcher::SignalKind::Gateway,
          "识别已支持的网关网络监视引用");
    CHECK(RefMatcher::signalKind("Gate.LD0.C_B5011X.netErr") == RefMatcher::SignalKind::Gateway,
          "识别未标网别的网关通信引用");
    CHECK(RefMatcher::signalKind("Gate.LD0.C_B5011X.unknown") == RefMatcher::SignalKind::Unknown,
          "未知网关引用不能免检");
    CHECK(RefMatcher::signalKind("DSTIEDLD0/GGIO1$ST$Alm1$stVal") == RefMatcher::SignalKind::Standard,
          "IED名称以DST开头不能误当合成点");
    CHECK(RefMatcher::signalKind("garbage IED/GGIO1$ST$Alm1$stVal") == RefMatcher::SignalKind::Unknown,
          "引用格式必须整串匹配");
    CHECK(!RefMatcher::scdContains({"garbage"}, "garbage"),
          "错误SCD记录中的非法引用也不能通过精确匹配");
}

PointMappingRecord testedMapping(int id, const QString &name, const QString &sent,
                                 const QString &time)
{
    PointMappingRecord mapping;
    mapping.id = id;
    mapping.rcdPointId = id;
    mapping.rcdPointNo = 100 + id;
    mapping.rcdPointType = PointType::YX;
    mapping.rcdPointName = name;
    mapping.masterPointName = name;
    mapping.masterPointId = id;
    mapping.masterIoa = 100 + id;
    mapping.checkStatus = QStringLiteral("PASS");
    mapping.testValueSent = sent;
    mapping.lastTestTime = time;
    return mapping;
}

HistoryEvent event(const QString &object, const QString &action, const QString &time)
{
    HistoryEvent value;
    value.object = object;
    value.action = action;
    value.time = QDateTime::fromString(time, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    return value;
}

MasterStationYxEvent masterEvent(int ioa, bool value, const QString &time)
{
    MasterStationYxEvent event;
    event.ioa = static_cast<quint32>(ioa);
    event.value = value;
    event.sourceTime = QDateTime::fromString(time, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    event.receivedTime = event.sourceTime.addMSecs(20);
    return event;
}

void testBackendVerifier()
{
    std::printf("--- 后台告警核对 ---\n");
    const QVector<PointMappingRecord> mappings{
        testedMapping(1, QStringLiteral("1号断路器"), QStringLiteral("合"),
                      QStringLiteral("2026-08-18 08:00:00")),
        testedMapping(2, QStringLiteral("2号断路器"), QStringLiteral("分"),
                      QStringLiteral("2026-08-18 08:01:00")),
        testedMapping(3, QStringLiteral("3号断路器"), QStringLiteral("合"),
                      QStringLiteral("2026-08-18 08:02:00"))};

    const QVector<MasterStationYxEvent> masterEvents{
        masterEvent(101, true, QStringLiteral("2026-08-18 08:00:00")),
        masterEvent(102, false, QStringLiteral("2026-08-18 08:01:00")),
        masterEvent(103, true, QStringLiteral("2026-08-18 08:02:00"))};

    const QVector<HistoryEvent> events{
        event(QStringLiteral("1号断路器"), QStringLiteral("SOE 由分到合"),
              QStringLiteral("2026-08-18 08:00:05")),
        event(QStringLiteral("2号断路器"), QStringLiteral("SOE 由分到合"),
              QStringLiteral("2026-08-18 08:01:05")),
        // 名称相同但超出 60 秒时间窗，不应命中第三个点。
        event(QStringLiteral("3号断路器"), QStringLiteral("SOE 合"),
              QStringLiteral("2026-08-18 08:04:00"))};

    // 使用完整相同点名，测试不依赖资源词典是否已加载。
    const auto results = BackendVerifier::verify(masterEvents, events, mappings, 0.8, 60);
    CHECK(results.size() == 3, "每条模拟主站实收遥信生成一条核对结果");
    CHECK(results.size() > 0 && results[0].status == QStringLiteral("PASS"),
          "由分到合按最终状态合判定通过");
    CHECK(results.size() > 1 && results[1].status == QStringLiteral("SUSPECT"),
          "由分到合不能误判为最终状态分");
    CHECK(results.size() > 2 && results[2].status == QStringLiteral("NOT_FOUND"),
          "只有时间窗外告警时标记未找到");

    const QVector<MasterStationYxEvent> repeatedMaster{
        masterEvent(101, true, QStringLiteral("2026-08-18 08:00:00")),
        masterEvent(101, true, QStringLiteral("2026-08-18 08:00:01"))};
    const QVector<HistoryEvent> singleBackend{
        event(QStringLiteral("1号断路器"), QStringLiteral("SOE 合"),
              QStringLiteral("2026-08-18 08:00:02"))};
    const auto oneToOne = BackendVerifier::verify(
        repeatedMaster, singleBackend, mappings, 0.8, 60);
    CHECK(oneToOne.size() == 2
              && oneToOne[0].status == QStringLiteral("PASS")
              && oneToOne[1].status == QStringLiteral("NOT_FOUND"),
          "一条后台日志不得被多条模拟主站事件重复使用");

    auto badQuality = masterEvent(101, true, QStringLiteral("2026-08-18 08:00:00"));
    badQuality.quality = 0x80;
    const auto qualityResult = BackendVerifier::verify(
        {badQuality}, singleBackend, mappings, 0.8, 60);
    CHECK(qualityResult.size() == 1
              && qualityResult.first().status == QStringLiteral("SUSPECT"),
          "模拟主站收到坏品质遥信时不得判为一致");

    auto noSourceTime = masterEvent(101, true, QStringLiteral("2026-08-18 08:00:00"));
    noSourceTime.sourceTime = {};
    const auto fallbackTime = BackendVerifier::verify(
        {noSourceTime}, singleBackend, mappings, 0.8, 60);
    CHECK(fallbackTime.size() == 1
              && fallbackTime.first().status == QStringLiteral("PASS"),
          "无源端时标时使用模拟主站本地接收时刻匹配");

    auto noMasterMapping = mappings;
    noMasterMapping[0].masterPointId = 0;
    noMasterMapping[0].masterPointName.clear();
    const auto unmapped = BackendVerifier::verify(
        {masterEvent(101, true, QStringLiteral("2026-08-18 08:00:00"))},
        singleBackend, noMasterMapping, 0.8, 60);
    CHECK(unmapped.size() == 1
              && unmapped.first().status == QStringLiteral("UNMAPPED")
              && unmapped.first().note.contains(QStringLiteral("主站点表")),
          "缺少主站关联时返回明确诊断");
}

void testStrictSoe()
{
    const auto t=QDateTime::fromString("2026-10-13T10:00:00.100",Qt::ISODateWithMs);
    auto point=testedMapping(1,QStringLiteral("1号断路器"),QStringLiteral("合"),QStringLiteral("2026-10-13 10:00:00"));
    BackendVerificationContext context;context.mappings={point};context.channels={0};context.expectedIoas={101};
    context.basis={{"points",QJsonArray{QJsonObject{{"ioa",101},{"inverted",false}}}}};
    MasterStationYxEvent action{101,true,0,t,t.addMSecs(10),0,30,3,true,QStringLiteral("动作")};
    auto reset=action;reset.value=false;reset.sourceTime=t.addMSecs(100);reset.receivedTime=reset.sourceTime.addMSecs(10);
    HistoryEvent first;first.object=point.masterPointName;first.action=QStringLiteral("SOE 合");first.time=t.addMSecs(5);
    auto second=first;second.action=QStringLiteral("SOE 分");second.time=reset.sourceTime.addMSecs(5);
    const auto normal=BackendVerifier::verifySoe({action,reset},{first,second},context,.5,60,5);
    CHECK(normal.size()==2 && normal[0].status=="PASS" && normal[1].status=="PASS","完整动作复归、毫秒差等于容差通过");
    CHECK(normal[0].hasDelta && normal[0].deltaMs==5,"保存后台减源端有符号毫秒差");
    auto spaced=first;spaced.object=QStringLiteral("  ")+point.masterPointName+QStringLiteral("  ");
    const auto exact=BackendVerifier::verifySoe({action,reset},{spaced,second},context,1.0,60,5);
    CHECK(exact.size()==2 && exact[0].status=="PASS" && exact[1].status=="PASS","严格阈值1.0允许完整相同名称及两端空白");
    auto different=first;different.object=QStringLiteral("另一号断路器");
    auto differentReset=second;differentReset.object=different.object;
    const auto unequal=BackendVerifier::verifySoe({action,reset},{different,differentReset},context,1.0,60,5);
    CHECK(unequal[0].status=="NOT_FOUND","严格阈值1.0不允许不同名称凭相似度通过");
    const auto over=BackendVerifier::verifySoe({action,reset},{first,second},context,.5,60,4);
    CHECK(over.size()==2 && over[0].status=="SUSPECT","SOE毫秒超差不被宽候选窗掩盖");
    auto noTime=action;noTime.hasFullTimestamp=false;
    const auto invalid=BackendVerifier::verifySoe({noTime,reset},{first,second},context,.5,60,100);
    CHECK(invalid[0].status=="SUSPECT" && !invalid[0].hasDelta,"完整时标缺失不得用接收时间通过SOE");
    context.basis["sourceTimeAllowanceMs"]=10;
    auto stale=action;stale.captureStartedAt=t.addMSecs(11);
    const auto staleResult=BackendVerifier::verifySoe({stale,reset},{first,second},context,.5,60,100);
    CHECK(staleResult[0].status=="SUSPECT" && staleResult[0].note.contains(QStringLiteral("会话窗口")),"迟到旧SOE不能冒充当前采集证据");
    stale.captureStartedAt=t.addMSecs(10);
    CHECK(BackendVerifier::verifySoe({stale,reset},{first,second},context,.5,60,100)[0].status=="PASS","采集源时标允许偏差的等值边界通过");
    auto future=action;future.captureStartedAt=t.addMSecs(-10);future.receivedTime=t.addMSecs(-11);
    CHECK(BackendVerifier::verifySoe({future,reset},{first,second},context,.5,60,100)[0].status=="SUSPECT","超过接收时刻允许偏差的未来源时标失败");
    auto bad=action;bad.quality=0x80;
    CHECK(BackendVerifier::verifySoe({bad,reset},{first,second},context,.5,60,100)[0].status=="SUSPECT","坏品质SOE不得通过");
    auto gi=action;gi.cause=20;
    CHECK(BackendVerifier::verifySoe({gi,reset},{first,second},context,.5,60,100)[0].status=="SUSPECT","总召不是SOE变位证据");
    const auto order=BackendVerifier::verifySoe({action,reset},{second,first},context,.5,60,100);
    CHECK(order.size()==2 && order[1].status=="SUSPECT" && order[1].note.contains(QStringLiteral("顺序")),"后台行逆序被明确核对");
    const auto incomplete=BackendVerifier::verifySoe({action},{first},context,.5,60,100);
    CHECK(incomplete.size()==2 && incomplete[1].status=="NOT_FOUND","只有动作不能证明复归完整性");
    const auto empty=BackendVerifier::verifySoe({}, {},context,.5,60,100);
    CHECK(!empty.isEmpty() && empty[0].status=="NOT_FOUND","空轮次包含冻结任务漏收结论");
    const auto extra=BackendVerifier::verifySoe({action,reset},{first,second,first},context,.5,60,100);
    CHECK(extra.size()==3 && extra.last().status=="EXTRA","后台同任务多报不会被静默丢弃");
    context.channels={0,1};auto actionB=action,resetB=reset;actionB.channel=1;resetB.channel=1;
    const auto channels=BackendVerifier::verifySoe({action,reset,actionB,resetB},{first,second},context,.5,60,100);
    CHECK(channels.size()==4 && channels[2].status=="PASS" && channels[3].status=="PASS","各远动通道独立一对一核对同份后台SOE");
    const auto missingChannel=BackendVerifier::verifySoe({action,reset},{first,second},context,.5,60,100);
    CHECK(std::any_of(missingChannel.cbegin(),missingChannel.cend(),[](const auto&r){return r.channel==1&&r.status=="NOT_FOUND";}),"缺参与通道不能专项通过");
    const auto ambiguous=BackendVerifier::verifySoe({action,reset},{first,second,first},context,.5,60,100);
    CHECK(ambiguous[0].status=="SUSPECT" && ambiguous[0].note.contains(QStringLiteral("无法唯一")),"同名等时日志歧义不能任意配对通过");
    context.channels={0};auto sameName=point;sameName.id=2;sameName.rcdPointNo=102;
    context.mappings.append(sameName);context.expectedIoas.append(102);
    const auto identities=BackendVerifier::verifySoe({action,reset},{first,second},context,.5,60,100);
    CHECK(identities[0].status=="SUSPECT" && identities[0].note.contains(QStringLiteral("多个同名点")),"冻结同名不同IOA不能猜测点身份");
    context.mappings={point};context.expectedIoas={101};context.channels={0};context.mappings[0].masterPointId=0;
    CHECK(BackendVerifier::verifySoe({action,reset},{first,second},context,.5,60,100)[0].status=="UNMAPPED","冻结缺主站映射时保持未核对诊断");
}

void testBackendYxEvidence()
{
    auto point=testedMapping(1,QStringLiteral("停用重合闸软压板"),QStringLiteral("分"),QStringLiteral("2026-10-19 10:00:00"));
    auto master=masterEvent(101,false,QStringLiteral("2026-10-19 10:00:00"));
    auto off=event(point.masterPointName,QStringLiteral("停用重合闸软压板 复归"),QStringLiteral("2026-10-19 10:00:00"));
    CHECK(BackendVerifier::verify({master},{off},{point},1.0,60).first().status=="PASS","点名中的重合闸不覆盖尾部复归状态，普通核对允许精确阈值1");
    off.action=QStringLiteral("停用重合闸软压板 分");
    CHECK(BackendVerifier::verify({master},{off},{point},1.0,60).first().status=="PASS","点名中的合闸不误判最终分状态");
    off.action=QStringLiteral("重合闸");master.value=true;
    CHECK(BackendVerifier::verify({master},{off},{point},1.0,60).first().status=="SUSPECT","孤立重合闸点名不是合闸动作");
    off.action=QStringLiteral("遥控：停用重合闸软压板 控分 拒动");
    CHECK(BackendVerifier::verify({master},{off},{point},1.0,60).first().status=="NOT_FOUND","遥控操作不得进入遥信比对候选");
    master.value=false;off.action=QStringLiteral("分");
    auto duplicate=off;
    CHECK(BackendVerifier::verify({master},{off,duplicate},{point},1.0,60).first().status=="SUSPECT","普通日志同名等时候选不得任意通过");
    auto other=point;other.id=2;other.rcdPointNo=102;
    CHECK(BackendVerifier::verify({master},{off},{point,other},1.0,60).first().status=="SUSPECT","普通核对同名不同IOA不得猜测点身份");
    master.sourceTime={};master.receivedTime={};
    CHECK(BackendVerifier::verify({master},{off},{point},1.0,60).first().status=="SUSPECT","无源端及接收时间不得使用当前核对时间补造证据");

    const auto t=off.time;master={101,false,0,t,t.addMSecs(10),0,30,3,true,"reset"};
    auto action=master;action.value=true;action.sourceTime=t.addMSecs(-100);action.receivedTime=action.sourceTime.addMSecs(10);
    off.evidence={{"format","DONGFANG"},{"stream","SOE"},{"state",0},{"timeSource","SOURCE"},{"objectGroup","g"},{"objectId","one"}};
    auto on=off;on.time=action.sourceTime;on.action=QStringLiteral("动作");on.evidence["state"]=1;
    BackendVerificationContext context;context.mappings={point};context.channels={0};context.expectedIoas={101};
    context.basis={{"points",QJsonArray{QJsonObject{{"ioa",101},{"inverted",false}}}}};
    auto status=off;status.evidence["stream"]="STATUS";status.time=t.addMSecs(1);
    auto old=off;old.time=t.addDays(-1);
    const auto strict=BackendVerifier::verifySoe({action,master},{off,status,on,old},context,1,60,0);
    CHECK(strict.size()==2 && strict[0].status=="PASS" && strict[1].status=="PASS","东方电子按源时标核对缓冲乱序SOE，普通变位及任务时间窗外记录不计多报");
    CHECK(BackendVerifier::verify({master},{off,status},{point},1,60).first().backendEventIndex==1,"普通日志优先普通变位，不混合RTUSOE镜像记录");
    auto missing=off;missing.evidence["timeSource"]="RECORDED";
    const auto noSource=BackendVerifier::verifySoe({action,master},{on,missing},context,1,60,0);
    CHECK(noSource[1].status=="SUSPECT" && noSource[1].timeQuality=="BACKEND_RECORDED" && !noSource[1].hasDelta,"后台记录时刻不能充当SOE源时标或生成源时差");
    auto id=off;id.evidence["objectId"]="two";id.time=t.addMSecs(2);
    CHECK(BackendVerifier::verifySoe({action,master},{on,off,id},context,1,60,5)[0].status=="SUSPECT","同名不同后台编码即使时差不同也不能猜测身份");
    off.evidence["test"]=true;
    CHECK(BackendVerifier::verify({master},{off},{point},1,60).first().status=="SUSPECT","后台实验标志不得作为正常遥信验收通过");
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    testPtmVerifier();
    testRefMatcher();
    testBackendVerifier();
    testStrictSoe();
    testBackendYxEvidence();
    std::printf("\n%s (%d 项失败)\n",
                g_failures == 0 ? "ALL PASS" : "HAS FAILURES", g_failures);
    return g_failures == 0 ? 0 : 1;
}
