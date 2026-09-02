# 由 src/CMakeLists.txt 在 BUILD_TESTING=ON 时 include。
# include 保持 src 目录上下文，以下源码路径和测试子目录仍相对 src 解析。

# 三种主题切换、色板和设置持久化，使用独立 Qt Widgets 回归测试。
add_subdirectory(test/themepreview)

# ====================================================================
# IEC 104 客户端冒烟测试（控制台程序，不依赖 GUI）
# 覆盖 TI 表/ASDU 校验/遥控遥调确认 P/N 位/24 位 IOA 等缺陷回归
# ====================================================================
add_executable(pmg_104_smoke
    test/iec104smoketest.cpp
    pointmatch/common/core/ptmverifier.cpp
)
target_include_directories(pmg_104_smoke PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/logging
)
target_link_libraries(pmg_104_smoke PRIVATE Qt5::Core Qt5::Network PowerComm::IEC104)
if(WIN32)
    target_link_libraries(pmg_104_smoke PRIVATE ws2_32)
endif()

# ====================================================================
# IEC 104 真实服务端总召冒烟测试（诊断用：直连 104 服务端发总召）
# 用法：pmg_104_gi_test [ip=172.18.87.60] [port=2404] [asdu=1] [waitMs=10000]
# ====================================================================
add_executable(pmg_104_gi_test
    test/iec104gitest.cpp
)
target_include_directories(pmg_104_gi_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_104_gi_test PRIVATE Qt5::Core Qt5::Network PowerComm::IEC104)
if(WIN32)
    target_link_libraries(pmg_104_gi_test PRIVATE ws2_32)
endif()

# ====================================================================
# 单元测试（控制台程序，接入 CTest；各 add_test 由 enable_testing 启用）
# ====================================================================

# 点类型常量/辅助函数单元测试（评审项4 点类型魔法值抽取的回归）
add_executable(pmg_pointtype_test
    test/pointtypetest.cpp
)
target_include_directories(pmg_pointtype_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_pointtype_test PRIVATE Qt5::Core)
add_test(NAME pointtype COMMAND pmg_pointtype_test)

# 对点模式能力策略单元测试（防止正式模式误加载主站侧功能）
add_executable(pmg_projectmode_test
    test/projectmodetest.cpp
    pointmatch/common/core/projectmode.cpp
)
target_include_directories(pmg_projectmode_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_projectmode_test PRIVATE Qt5::Core)
add_test(NAME projectmode COMMAND pmg_projectmode_test)

# RCD 顺序持久化测试：顺序按点类型隔离、读取稳定且拒绝非法或重复值。
add_executable(pmg_pointtablestore_test
    test/pointtablestoretest.cpp
    store/pointdata/pointtablestore.cpp
)
target_include_directories(pmg_pointtablestore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_pointtablestore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_pointtablestore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME pointtablestore COMMAND pmg_pointtablestore_test)

# 顺序转发按“领域/执行、存储、报告”组织测试源码；保留六个 CTest 分组。
add_executable(pmg_sequenceforwardingtable_test
    test/sequenceforwardingtabletest.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingtable.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    core/gatewaynetworkpolicy.cpp)
target_include_directories(pmg_sequenceforwardingtable_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_sequenceforwardingtable_test PRIVATE Qt5::Widgets)
set_target_properties(pmg_sequenceforwardingtable_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingtable COMMAND pmg_sequenceforwardingtable_test)
set_tests_properties(sequenceforwardingtable PROPERTIES TIMEOUT 30 LABELS "ui;sequenceforwarding")

# 不启动协议服务：模拟接入状态和报文突发，验证界面限流及点准入即时更新。
add_executable(pmg_iec61850uiburst_test
    test/iec61850uibursttest.cpp
    custom_widgets/framepreviewbuffer.cpp
    custom_widgets/framepreviewbuffer.h
    custom_widgets/communicationeventwidget.cpp
    custom_widgets/communicationeventwidget.h
    custom_widgets/framepreviewwidget.cpp
    custom_widgets/framepreviewwidget.h
    core/iec61850gisummary.cpp
    core/iec61850gisummary.h
    models/simu61850model.cpp
    models/simu61850model.h
    models/columnfilterproxymodel.cpp
    models/columnfilterproxymodel.h
    models/simu61850filterproxy.cpp
    models/simu61850filterproxy.h)
target_include_directories(pmg_iec61850uiburst_test PRIVATE
    ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/core ${PROJECT_SOURCE_DIR}/models)
target_link_libraries(pmg_iec61850uiburst_test PRIVATE Qt5::Widgets Qt5::Test PowerComm::Data)
set_target_properties(pmg_iec61850uiburst_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850uiburst COMMAND pmg_iec61850uiburst_test -o -,txt)
set_tests_properties(iec61850uiburst PROPERTIES TIMEOUT 30 LABELS "ui;integration;smoke")
if(WIN32)
    set_tests_properties(iec61850uiburst PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
else()
    set_tests_properties(iec61850uiburst PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(pmg_iec61850trafficbuffer_test
    test/iec61850trafficbuffertest.cpp
    ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850/servertrafficbuffer.cpp)
target_include_directories(pmg_iec61850trafficbuffer_test PRIVATE
    ${POWERCOMMCORE_SOURCE_DIR}/include
    ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850)
target_link_libraries(pmg_iec61850trafficbuffer_test PRIVATE Qt5::Core Qt5::Test)
set_target_properties(pmg_iec61850trafficbuffer_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850trafficbuffer
    COMMAND pmg_iec61850trafficbuffer_test -o -,txt)
set_tests_properties(iec61850trafficbuffer PROPERTIES
    TIMEOUT 10 LABELS "iec61850;performance;regression")

add_executable(pmg_iec61850dataupdaterequest_test
    ${POWERCOMMCORE_SOURCE_DIR}/tests/testiec61850dataupdaterequest.cpp
    ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850/dataupdaterequest.cpp)
target_include_directories(pmg_iec61850dataupdaterequest_test PRIVATE
    ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850)
target_link_libraries(pmg_iec61850dataupdaterequest_test PRIVATE Qt5::Core)
set_target_properties(pmg_iec61850dataupdaterequest_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850dataupdaterequest COMMAND pmg_iec61850dataupdaterequest_test)
set_tests_properties(iec61850dataupdaterequest PROPERTIES TIMEOUT 30 LABELS "unit;protocol")

add_executable(pmg_sequenceforwardingengine_test
    test/sequenceforwardingenginetest.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.h
    core/gatewaynetworkpolicy.cpp
    pointmatch/common/core/pointmatchtransport.h
)
target_include_directories(pmg_sequenceforwardingengine_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_sequenceforwardingengine_test PRIVATE Qt5::Core)
set_target_properties(pmg_sequenceforwardingengine_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingengine COMMAND pmg_sequenceforwardingengine_test --engine)
add_test(NAME sequenceforwardingpolicy COMMAND pmg_sequenceforwardingengine_test --policy)

# Store 单元回归与 Engine/Store 写入失败集成共用源码和目标。
add_executable(pmg_sequenceforwardingstore_test
    test/sequenceforwardingstoretest.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.h
    core/gatewaynetworkpolicy.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
    pointmatch/common/core/pointmatchtransport.h
    pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp
    pointmatch/sequenceforwarding/store/sequenceforwardingstore.h
)
target_include_directories(pmg_sequenceforwardingstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_sequenceforwardingstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_sequenceforwardingstore_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingstore COMMAND pmg_sequenceforwardingstore_test --store)
add_test(NAME sequenceforwardingpersistence COMMAND pmg_sequenceforwardingstore_test --persistence)

# 多 Client 报告就绪策略：角色识别、IED 隔离与 RptEna 断开。
add_executable(pmg_iec61850clientreadinesspolicy_test
    test/iec61850clientreadinesspolicytest.cpp
    core/iec61850clientreadinesspolicy.cpp
    core/iec61850clientreadinesspolicy.h
)
target_include_directories(pmg_iec61850clientreadinesspolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_iec61850clientreadinesspolicy_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_iec61850clientreadinesspolicy_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850clientreadinesspolicy COMMAND pmg_iec61850clientreadinesspolicy_test)

# Linux 双直连路由策略：输入校验必须阻断同网卡、同 IP 与不安全网卡名。
add_executable(pmg_linuxdirectlinkroutepolicy_test
    test/linuxdirectlinkroutepolicytest.cpp
    core/iec61850networkvalidation.cpp
    core/linuxdirectlinkroutepolicy.cpp
    core/linuxdirectlinkroutepolicy.h
)
target_include_directories(pmg_linuxdirectlinkroutepolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_linuxdirectlinkroutepolicy_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_linuxdirectlinkroutepolicy_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME linuxdirectlinkroutepolicy COMMAND pmg_linuxdirectlinkroutepolicy_test)

# 双直连事务故障注入：不触碰真实网卡，覆盖每个步骤失败后的完整状态恢复。
add_executable(pmg_linuxdirectlinkroutetransaction_test
    test/linuxdirectlinkroutetransactiontest.cpp
    core/linuxdirectlinkroutetransaction.cpp
    core/linuxdirectlinkroutepolicy.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_linuxdirectlinkroutetransaction_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_linuxdirectlinkroutetransaction_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_linuxdirectlinkroutetransaction_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME linuxdirectlinkroutetransaction COMMAND pmg_linuxdirectlinkroutetransaction_test)

# Excel/PDF 共用报告测试目标，各自独立执行并使用独立临时目录。
add_executable(pmg_sequenceforwardingreport_test
    test/sequenceforwardingreporttest.cpp
    report/excelreportwriter.cpp
    report/excelreportwriter.h
    core/reportpdfwriter.cpp
    core/reportpdfwriter.h
    core/reportbuilder.h
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.h
    core/gatewaynetworkpolicy.cpp
    pointmatch/common/core/projectmode.cpp
    pointmatch/common/core/projectmode.h
)
target_include_directories(pmg_sequenceforwardingreport_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_sequenceforwardingreport_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Sql QXlsx::QXlsx PowerComm::Data)
set_target_properties(pmg_sequenceforwardingreport_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingreport COMMAND pmg_sequenceforwardingreport_test --excel)
add_test(NAME sequenceforwardingpdfreport COMMAND pmg_sequenceforwardingreport_test --pdf)

# 主厂站自动对点核心链路：104 接收、唯一映射、转换与 61850 更新。
add_executable(pmg_masterstationpointmatchengine_test
    test/masterstationpointmatchenginetest.cpp
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
    pointmatch/common/core/pointmatchtransport.h
)
target_include_directories(pmg_masterstationpointmatchengine_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_masterstationpointmatchengine_test PRIVATE Qt5::Core)
set_target_properties(pmg_masterstationpointmatchengine_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationpointmatchengine COMMAND pmg_masterstationpointmatchengine_test)

# 104 被动初始化完成标志：严格校验 TI/COT/QOI/CA/IOA，不发送总召。
add_executable(pmg_iec104initializationmarker_test
    test/iec104initializationmarkertest.cpp
)
target_include_directories(pmg_iec104initializationmarker_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec104initializationmarker_test PRIVATE
    Qt5::Core Qt5::Network PowerComm::IEC104)
if(WIN32)
    target_link_libraries(pmg_iec104initializationmarker_test PRIVATE ws2_32)
endif()
set_target_properties(pmg_iec104initializationmarker_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec104initializationmarker COMMAND pmg_iec104initializationmarker_test)

# 主厂站自动对点运行和点级结果持久化回归。
add_executable(pmg_masterstationpointmatchstore_test
    test/masterstationpointmatchstoretest.cpp
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
    pointmatch/common/core/pointmatchtransport.h
)
target_include_directories(pmg_masterstationpointmatchstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_masterstationpointmatchstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_masterstationpointmatchstore_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationpointmatchstore COMMAND pmg_masterstationpointmatchstore_test)

# 主厂站自动对点报告纯逻辑：状态归类、暂停口径、运行摘要和专用明细字段。
add_executable(pmg_masterstationreportbuilder_test
    test/masterstationreportbuildertest.cpp
    pointmatch/masterstationpointmatch/core/masterstationreportbuilder.cpp
)
target_include_directories(pmg_masterstationreportbuilder_test PRIVATE ${PROJECT_SOURCE_DIR})
# reportbuilder.h 通过 dataparsers.h 使用 PowerCommCore 的公共数据类型；
# 显式链接 Data 目标以继承其跨平台一致的公共头文件搜索路径。
target_link_libraries(pmg_masterstationreportbuilder_test PRIVATE
    Qt5::Core
    Qt5::Sql
    PowerComm::Data
)
set_target_properties(pmg_masterstationreportbuilder_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationreportbuilder COMMAND pmg_masterstationreportbuilder_test)

# 核心业务纯逻辑测试：对点值/品质判定、Reference 匹配、后台告警核对。
add_executable(pmg_corelogic_test
    test/corelogictest.cpp
    pointmatch/common/core/ptmverifier.cpp
    projectdata/matching/refmatcher.cpp
    core/gatewaynetworkpolicy.cpp
    pointmatch/stationremotecheck/core/backendverifier.cpp
    projectdata/matching/powerdictmanager.cpp
    projectdata/matching/powerpointenginepro.cpp
)
target_include_directories(pmg_corelogic_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_corelogic_test PRIVATE Qt5::Core Qt5::Concurrent PowerComm::Data)
set_target_properties(pmg_corelogic_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME corelogic COMMAND pmg_corelogic_test)

# 监控后台 CSV 解析测试：临时文件覆盖表头、编码、时间及脏数据。
add_executable(pmg_historyeventparser_test
    test/historyeventparsertest.cpp
)
target_include_directories(pmg_historyeventparser_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_historyeventparser_test PRIVATE
    Qt5::Core QXlsx::QXlsx PowerComm::Data)
set_target_properties(pmg_historyeventparser_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME historyeventparser COMMAND pmg_historyeventparser_test)

# 自动对点参数存储测试：覆盖默认 200 ms 发送间隔及自定义值持久化。
add_executable(pmg_pointmatchconfigstore_test
    test/pointmatchconfigstoretest.cpp
    store/configuration/pointmatchconfigstore.cpp
)
target_include_directories(pmg_pointmatchconfigstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_pointmatchconfigstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_pointmatchconfigstore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME pointmatchconfigstore COMMAND pmg_pointmatchconfigstore_test)

# 勾选点任务选择回归：覆盖顺序、重复 ID、未知 ID 与空选择。
add_executable(pmg_pointmatchselection_test
    test/pointmatchselectiontest.cpp
)
target_include_directories(pmg_pointmatchselection_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_pointmatchselection_test PRIVATE Qt5::Core)
set_target_properties(pmg_pointmatchselection_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME pointmatchselection COMMAND pmg_pointmatchselection_test)

# 提权助手启动参数构造回归：sh 引号转义、pkexec /bin/sh -c 参数结构与错误文本截断。
# Linux（Ubuntu/麒麟）通道建立界面设置网络经该链路提权执行，转义错误会导致设置失败。
add_executable(pmg_privilegedlaunch_test
    test/privilegedlaunchtest.cpp
)
target_include_directories(pmg_privilegedlaunch_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
# networkhelper.h 依赖 Qt5Network（QHostAddress）
target_link_libraries(pmg_privilegedlaunch_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_privilegedlaunch_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME privilegedlaunch COMMAND pmg_privilegedlaunch_test)

# Linux 一次提权启动：Linux 验证 SCM_RIGHTS 正常/异常路径；其他平台执行兼容性编译。
add_executable(pmg_privilegedsockettransfer_test
    test/privilegedsockettransfertest.cpp
    platform/privilege/privilegedsockettransfer.cpp
)
target_include_directories(pmg_privilegedsockettransfer_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_privilegedsockettransfer_test PRIVATE Qt5::Core)
set_target_properties(pmg_privilegedsockettransfer_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME privilegedsockettransfer COMMAND pmg_privilegedsockettransfer_test)

# 104 通信事件策略：总召只显示起止，普通接收数据在总召外显示。
add_executable(pmg_simu104eventpolicy_test
    test/simu104eventpolicytest.cpp
)
target_include_directories(pmg_simu104eventpolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_simu104eventpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104eventpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104eventpolicy COMMAND pmg_simu104eventpolicy_test)

# IEC 104 报文分类：覆盖总召、四遥、对时、U 帧、总召窗口和异常输入。
add_executable(pmg_simu104framepolicy_test
    test/simu104framepolicytest.cpp
)
target_include_directories(pmg_simu104framepolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_simu104framepolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104framepolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104framepolicy COMMAND pmg_simu104framepolicy_test)

# IEC 61850 报文分类：覆盖变位、读写、RCB、控制、总召、关联和异常输入。
add_executable(pmg_simu61850framepolicy_test
    test/simu61850framepolicytest.cpp
)
target_include_directories(pmg_simu61850framepolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_simu61850framepolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu61850framepolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu61850framepolicy COMMAND pmg_simu61850framepolicy_test)

# 主站模拟 RCD 地址策略：覆盖四类点、未知类型和非法点号。
add_executable(pmg_simu104mappingpolicy_test
    test/simu104mappingpolicytest.cpp
)
target_include_directories(pmg_simu104mappingpolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_simu104mappingpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104mappingpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104mappingpolicy COMMAND pmg_simu104mappingpolicy_test)

# 主站模拟遥控/遥调命令策略：线上 IOA 换算与在途命令上下文匹配。
add_executable(pmg_simu104commandpolicy_test
    test/simu104commandpolicytest.cpp
)
target_include_directories(pmg_simu104commandpolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_simu104commandpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104commandpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104commandpolicy COMMAND pmg_simu104commandpolicy_test)

# 站内远动校核点位策略：通信地址以 RCD 点号为准，不依赖主站 IOA。
add_executable(pmg_stationremotecheckpolicy_test
    test/stationremotecheckpolicytest.cpp
)
target_include_directories(pmg_stationremotecheckpolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_stationremotecheckpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_stationremotecheckpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME stationremotecheckpolicy COMMAND pmg_stationremotecheckpolicy_test)

# 站内后台验证持久化：覆盖源时标/接收时刻、日志及同点重复事件结果。
add_executable(pmg_backendverificationstore_test
    test/backendverificationstoretest.cpp
    pointmatch/stationremotecheck/store/backendverificationstore.cpp
)
target_include_directories(pmg_backendverificationstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_backendverificationstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_backendverificationstore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME backendverificationstore COMMAND pmg_backendverificationstore_test)

# 主厂站自动对点行筛选口径：类型/状态下拉与界面文本匹配规则
# （异常口径排除待接收与暂停期间收到，与汇总统计一致）。
add_executable(pmg_masterstationrowfilter_test
    test/masterstationrowfiltertest.cpp
)
target_include_directories(pmg_masterstationrowfilter_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_masterstationrowfilter_test PRIVATE Qt5::Core)
set_target_properties(pmg_masterstationrowfilter_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationrowfilter COMMAND pmg_masterstationrowfilter_test)

# 自动对点分层编译回归：确保业务引擎只依赖通信抽象，UI 适配器接口保持可编译。
add_library(pmg_pointmatch_layer_compile_test OBJECT
    app/main.cpp
    platform/timesync/iec61850timesyncservice.cpp
    platform/timesync/iec61850timesyncservice.h
    platform/timesync/continuoussntprunner.cpp
    platform/timesync/continuoussntprunner.h
    platform/network/windowsnetworkbroker.cpp
    platform/network/windowsnetworkbroker.h
    projectdata/import/pendingfileimport.cpp
    models/importfilestatus.cpp
    ui/controllers/importfilecards.cpp
    ui/pages/import/importpagewidget.cpp
    ui/pages/import/importfilerow.cpp
    ${RECEIVER_NETWORK_SOURCES}
    app/mainwindow.cpp
    tools/launcher/applauncherdialog.cpp
    tools/launcher/applauncherdialog.h
    tools/launcher/applauncherdialog.ui
    tools/filediff/filediffdialog.cpp
    tools/filediff/filediffdialog.h
    tools/filediff/filediffdialog.ui
    pointmatch/masterstationsimulation/ui/masterstationsimulationcontroller.cpp
    pointmatch/masterstationsimulation/ui/masterstationsimulationcontroller.h
    ui/dialogs/logwindow.h
    ui/dialogs/logwindow.ui
    ui/dialogs/usermanagerdialog.h
    ui/dialogs/usermanagerdialog.ui
    ui/dialogs/projecteditdialog.h
    ui/dialogs/projecteditdialog.ui
    platform/network/linuxdirectlinkrouteexecutor.cpp
    core/linuxdirectlinkroutetransaction.cpp
    models/scdmodel.h
    projectdata/validate/filevalidationworker.h
    projectdata/import/scdworker.h
    projectdata/import/scdwriteworker.h
    projectdata/import/rcdimportworker.cpp
    projectdata/import/rcdimportworker.h
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h
    store/facade/dbmanager.cpp
    core/iec61850dualnetworkpolicy.cpp
    core/iec61850networkhealth.cpp
    core/iec61850clientreadinesspolicy.cpp
    core/iec61850clientreadinesspolicy.h
    core/linuxdirectlinkroutepolicy.cpp
    core/linuxdirectlinkroutepolicy.h
    pointmatch/stationremotecheck/core/stationremotecheckengine.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
    core/gatewaynetworkpolicy.cpp
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h
    pointmatch/common/core/pointmatchtransport.h
    core/reportbuilder.cpp
    pointmatch/masterstationpointmatch/core/masterstationreportbuilder.cpp
    core/reportbuilder.h
    core/reportpdfwriter.cpp
    core/reportpdfwriter.h
    report/excelreportwriter.cpp
    report/excelreportwriter.h
    pointmatch/common/ui/pointmatchtransportadapter.cpp
    pointmatch/common/ui/pointmatchtransportadapter.h
    ui/controllers/importcontroller.cpp
    ui/controllers/importcontroller.h
    ui/context/projectuicontext.h
    ui/controllers/validationcontroller.cpp
    ui/controllers/validationcontroller.h
    ui/dialogs/mappingmanagerdialog.cpp
    ui/dialogs/mappingmanagerdialog.h
    ui/dialogs/mappingmanagerdialog.ui
    ui/dialogs/filecontentdialog.cpp
    ui/dialogs/filecontentviewstate.cpp
    ui/dialogs/filecontentdialog.h
    ui/dialogs/filecontentdialog.ui
    ui/dialogs/masteroffsetdialog.cpp
    ui/dialogs/masteroffsetdialog.h
    ui/dialogs/masteroffsetdialog.ui
    ui/dialogs/importscddialog.h
    ui/dialogs/importscddialog.ui
    pointmatch/stationremotecheck/ui/stationremotecheckcontroller.cpp
    pointmatch/masterstationpointmatch/ui/masterstationpointmatchcontroller.cpp
    pointmatch/masterstationpointmatch/ui/masterstationpointmatchcontroller.h
    pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingtable.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingtable.h
    pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.h
    ui/controllers/reportpagecontroller.cpp
    ui/controllers/reportpagecontroller.h
    pointmatch/stationremotecheck/ui/backendverifycontroller.cpp
    pointmatch/stationremotecheck/ui/backendverifycontroller.h
    pointmatch/stationremotecheck/store/backendverificationstore.cpp
    pointmatch/stationremotecheck/store/backendverificationstore.h
ui/controllers/networkconfigcontroller.cpp
    ui/controllers/linuxdirectlinkroutecontroller.cpp
    ui/controllers/linuxdirectlinkroutecontroller.h
    ui/controllers/channelconfigcontroller.cpp
    ui/controllers/channelconfigcontroller.h
    ui/controllers/channelconfigreceivernetwork.cpp
    ui/controllers/networkreceiverapply.cpp
    ui/controllers/receivernetworkapplycontroller.cpp
    ui/controllers/receivernetworkapplycontroller.h
    ui/controllers/simu104controller.cpp
    ui/controllers/simu104controller.h
    ui/controllers/simu61850controller.cpp
    ui/controllers/simu61850controllerupdates.cpp
    ui/controllers/simu61850controllersessions.cpp
    custom_widgets/framepreviewbuffer.cpp
    custom_widgets/framepreviewbuffer.h
    custom_widgets/communicationeventwidget.cpp
    custom_widgets/communicationeventwidget.h
    custom_widgets/framepreviewwidget.cpp
    custom_widgets/framepreviewwidget.h
    tools/iec104client/iec104clientdialog.cpp
    tools/iec104client/iec104clientdialog.h
    tools/iec104client/iec104clientdialog.ui
    tools/iec104server/iec104serverdialog.cpp
    tools/iec104server/iec104serverdialog.h
    tools/iec104server/iec104serverdialog.ui
    ui/controllers/simu61850controller.h
    tools/iec61850server/iec61850serverdialog.cpp
    tools/iec61850server/iec61850serverdialog.h
    tools/iec61850server/iec61850serverdialog.ui
    tools/iec61850server/iec61850networkconfigdialog.cpp
    tools/iec61850server/iec61850networkconfigdialog.h
    tools/iec61850server/iec61850networkconfigdialog.ui
    custom_widgets/iec61850networkconfigwidget.cpp
    custom_widgets/iec61850networkconfigwidget.h
    custom_widgets/iec61850networkconfigwidget.ui
    core/iec61850networkvalidation.cpp
    core/iec61850networkvalidation.h
    core/iec61850networkrequestbuilder.cpp
    core/iec61850networkrequestbuilder.h
    core/iec61850networktypes.h
    models/columnfilterproxymodel.cpp
    custom_widgets/filterheaderview.cpp
    models/simu104model.cpp
    models/simu104model.h
    models/simu104filterproxy.cpp
    models/simu104filterproxy.h
    models/simu61850model.cpp
    models/simu61850modelload.cpp
    models/simu61850model.h
    models/simu61850pointloader.h
    models/simu61850filterproxy.cpp
    models/simu61850filterproxy.h
    core/iec61850receiverconfig.cpp
    core/iec61850timesyncconfig.cpp
    ui/pages/network/iec61850receiverconfigwidget.cpp
    ui/pages/network/iec61850receiverconfigwidget.h
    ui/pages/network/iec61850receiverconfigwidget.ui
    tools/filetransfer/core/remotefileinfo.cpp
    tools/filetransfer/core/remotefileinfo.h
    tools/filetransfer/core/fileformatutil.cpp
    tools/filetransfer/core/fileformatutil.h
    tools/filetransfer/core/filetransferstatemachine.cpp
    tools/filetransfer/core/filetransferstatemachine.h
    tools/filetransfer/protocol/ifiletransferclient.cpp
    tools/filetransfer/protocol/ifiletransferclient.h
    tools/filetransfer/protocol/filetransferfactory.cpp
    tools/filetransfer/protocol/filetransferfactory.h
    tools/filetransfer/protocol/iec104filetransferclient.cpp
    tools/filetransfer/protocol/iec104filetransferclient.h
    tools/filetransfer/protocol/iec61850filetransferclient.cpp
    tools/filetransfer/protocol/iec61850filetransferclient.h
    tools/filetransfer/ui/filetransfercontroller.cpp
    tools/filetransfer/ui/filetransfercontroller.h
    tools/filetransfer/ui/filetransferdialog.cpp
    tools/filetransfer/ui/filetransferdialog.h
    tools/filetransfer/ui/filetransferdialog.ui
    app/mainwindow.ui
)
target_include_directories(pmg_pointmatch_layer_compile_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/tools/filetransfer/core
    ${PROJECT_SOURCE_DIR}/app
    ${PROJECT_SOURCE_DIR}/ui/controllers
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/ui
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/custom_widgets
    ${PROJECT_SOURCE_DIR}/custom_widgets/modeslideshow
    ${PROJECT_SOURCE_DIR}/tools/filetransfer/protocol
    ${PROJECT_SOURCE_DIR}/tools/filetransfer/ui
)
target_link_libraries(pmg_pointmatch_layer_compile_test PRIVATE
    Qt5::Concurrent
    Qt5::Core Qt5::Widgets Qt5::Svg Qt5::Sql Qt5::Network QXlsx::QXlsx
    PowerComm::IEC104 PowerComm::IEC61850 PowerComm::Data
    PowerComm::TimeSync PowerComm::PlatformHelpers)

# RCD 解析回归：覆盖遥控、遥调、空区段及未知区段。
add_executable(pmg_rcdparser_test
    test/rcdparsertest.cpp
)
target_include_directories(pmg_rcdparser_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_rcdparser_test PRIVATE Qt5::Core PowerComm::Data)
set_target_properties(pmg_rcdparser_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME rcdparser COMMAND pmg_rcdparser_test)

# SCD 校验器规则级测试：直接构造解析结果，避免与 XML 解析职责耦合。
add_executable(pmg_scdvalidator_test
    test/scdvalidatortest.cpp
    projectdata/validate/scdvalidator.cpp
    projectdata/matching/refmatcher.cpp
    core/gatewaynetworkpolicy.cpp
)
target_include_directories(pmg_scdvalidator_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/projectdata/validate
)
target_link_libraries(pmg_scdvalidator_test PRIVATE
    Qt5::Core Qt5::Xml PowerComm::DataModel)
set_target_properties(pmg_scdvalidator_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME scdvalidator COMMAND pmg_scdvalidator_test)

# Store 层集成测试：临时 SQLite 库覆盖配置与工程文件流程。
add_executable(pmg_storeintegration_test
    test/storeintegrationtest.cpp
    store/metadata/configstore.cpp
    store/pointdata/pointtablestore.cpp
    store/metadata/projectstore.cpp
)
target_include_directories(pmg_storeintegration_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_storeintegration_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_storeintegration_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME storeintegration COMMAND pmg_storeintegration_test)
add_subdirectory(test/dbmanagerlifecycle)
add_subdirectory(test/importux)
add_subdirectory(test/sequenceforwardingselection)

# Qt Widgets 主要业务测试：映射管理 Model/Proxy 与工程模式选择对话框。
add_executable(pmg_uibusiness_test
    test/uibusinesstest.cpp
    models/mappingmodel.cpp
    models/columnfilterproxymodel.cpp
    models/mappingfilterproxy.cpp
    pointmatch/common/core/projectmode.cpp
    pointmatch/common/ui/projectmodedialog.cpp
    pointmatch/common/ui/projectmodedialog.ui
    ui/dialogs/projecteditdialog.cpp
    ui/dialogs/projecteditdialog.ui
    custom_widgets/modeslideshow/modecard.cpp
    custom_widgets/modeslideshow/modeslideshow.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_uibusiness_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/custom_widgets
    ${PROJECT_SOURCE_DIR}/custom_widgets/modeslideshow
)
target_link_libraries(pmg_uibusiness_test PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Xml
    Qt5::Test
    PowerComm::Data
)
add_test(NAME uibusiness COMMAND pmg_uibusiness_test)

# IEC 61850 客户端界面回归：覆盖跨域旧变量隔离、列表失败的数据保留、
# SCD 描述/IED 映射注入、报告值回填与类型/关键字过滤。
add_executable(pmg_iec61850clientdialog_test
    test/iec61850clientdialogtest.cpp
    tools/iec61850client/iec61850clientdialog.cpp
    tools/iec61850client/iec61850clientdialog.ui
    ui/theme/themestyle.cpp
    ui/theme/themestyle.h
    custom_widgets/apptheme.cpp
    custom_widgets/apptheme.h
    pointmatchguide.qrc
    custom_widgets/framepreviewbuffer.cpp
    custom_widgets/framepreviewbuffer.h
    custom_widgets/communicationeventwidget.cpp
    custom_widgets/communicationeventwidget.h
    custom_widgets/framepreviewwidget.cpp
    custom_widgets/framepreviewwidget.h
)
target_include_directories(pmg_iec61850clientdialog_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/models
)
target_link_libraries(pmg_iec61850clientdialog_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::Xml Qt5::Test
    PowerComm::IEC61850Client PowerComm::Data)
add_test(NAME iec61850clientdialog COMMAND pmg_iec61850clientdialog_test)

# IEC 61850 InformationReport 解码单元测试：
# 以真实服务端抓包帧为基准，覆盖 BRCB 数据集报告/简单报告/异常输入。
add_executable(pmg_iec61850reportdecoder_test
    test/iec61850reportdecodertest.cpp
)
target_include_directories(pmg_iec61850reportdecoder_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec61850reportdecoder_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Test PowerComm::IEC61850Client)
add_test(NAME iec61850reportdecoder COMMAND pmg_iec61850reportdecoder_test)

# IEC 61850 服务端模拟策略测试：点表过滤谓词与自动模拟取值算法。
# 该策略只依赖 Qt Core，不依赖 61850 协议栈与 Widgets。
add_executable(pmg_iec61850simuhelper_test
    test/iec61850simuhelpertest.cpp
)
target_include_directories(pmg_iec61850simuhelper_test PRIVATE
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec61850simuhelper_test PRIVATE
    Qt5::Core Qt5::Test PowerComm::Data)
add_test(NAME iec61850simuhelper COMMAND pmg_iec61850simuhelper_test)

# 真正的跨线程监控和慢日志回归，不监听现场端口。
add_executable(pmg_iec61850traffic_test
    test/iec61850traffictest.cpp)
target_include_directories(pmg_iec61850traffic_test PRIVATE
    ${POWERCOMMCORE_SOURCE_DIR}/include ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/mmssrc
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/mmssrv
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/p61850srv
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/tool
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/inc
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/mmslite/inc)
target_compile_definitions(pmg_iec61850traffic_test PRIVATE MMS_LITE DEBUG_SISCO P61850SRV_STATIC MMSSRV_STATIC)
target_link_libraries(pmg_iec61850traffic_test PRIVATE
    Qt5::Core Qt5::Test PowerComm::IEC61850Server Threads::Threads)
set_target_properties(pmg_iec61850traffic_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850traffic COMMAND pmg_iec61850traffic_test)
set_tests_properties(iec61850traffic PROPERTIES TIMEOUT 30 LABELS "protocol;integration;stress")

add_executable(pmg_asynclogwriter_test
    test/asynclogwritertest.cpp logging/asynclogwriter.cpp logging/logmanager.cpp)
target_include_directories(pmg_asynclogwriter_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_asynclogwriter_test PRIVATE Qt5::Core Qt5::Test Threads::Threads)
set_target_properties(pmg_asynclogwriter_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME asynclogwriter COMMAND pmg_asynclogwriter_test)
set_tests_properties(asynclogwriter PROPERTIES TIMEOUT 30 LABELS "logging;integration;stress")

# IEC 61850 Server 公共门面：总召摘要信号须能被页面安全订阅。
add_executable(pmg_iec61850serverfacade_test
    test/iec61850serverfacadetest.cpp
)
target_include_directories(pmg_iec61850serverfacade_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec61850serverfacade_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Xml Qt5::Test PowerComm::IEC61850Server
)
add_test(NAME iec61850serverfacade COMMAND pmg_iec61850serverfacade_test)

# 映射重建单元测试（评审项5 跨 worker 公共流程重构的回归）
# 用临时 SQLite 文件库执行 RCD→SCD→主站重建并校验结果；
# 遥控/遥调名称相似度匹配（Control）依赖词典资源且属启发式，不在确定性单测覆盖。
# 注意：运行本测试需要 QSQLITE 驱动插件可加载（ctest 前先 windeployqt 部署）。
add_executable(pmg_mappingrebuild_test
    test/mappingrebuildtest.cpp
    store/pointdata/mappingstore.cpp
    store/pointdata/pointtablestore.cpp
    store/pointdata/iedstore.cpp
    projectdata/mapping/mappingrebuild.cpp
    projectdata/matching/refmatcher.cpp
    core/gatewaynetworkpolicy.cpp
    projectdata/matching/powerdictmanager.cpp
    projectdata/matching/powerpointenginepro.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_mappingrebuild_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_mappingrebuild_test PRIVATE
    Qt5::Core
    Qt5::Sql
    Qt5::Concurrent
)
add_test(NAME mappingrebuild COMMAND pmg_mappingrebuild_test)

# RCD 核心一致性规则：覆盖完整链、缺 SCD、缺主站、合成点、类型冲突和人工确认。
add_executable(pmg_coherencecheckworker_test
    test/coherencecheckworkertest.cpp
    projectdata/validate/coherencecheckworker.h
    projectdata/validate/coherencecheckworker.cpp
    projectdata/validate/signalreferencecheck.cpp
    projectdata/matching/refmatcher.cpp
    core/gatewaynetworkpolicy.cpp
    projectdata/matching/powerdictmanager.cpp
    projectdata/matching/powerpointenginepro.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_coherencecheckworker_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/projectdata/validate
)
target_link_libraries(pmg_coherencecheckworker_test PRIVATE Qt5::Core Qt5::Concurrent)
set_target_properties(pmg_coherencecheckworker_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC ON)
add_test(NAME coherencecheckworker COMMAND pmg_coherencecheckworker_test)

# 文件与页面共用引用规则的集成测试；可附带真实SCD/RCD路径执行离线冒烟。
add_executable(pmg_staticreference_test
    test/staticreferencetest.cpp
    projectdata/validate/mappingvalidator.cpp
    projectdata/validate/rcdvalidator.cpp
    projectdata/validate/signalreferencecheck.cpp
    projectdata/matching/refmatcher.cpp
    core/gatewaynetworkpolicy.cpp
)
target_include_directories(pmg_staticreference_test PRIVATE
    ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/core ${PROJECT_SOURCE_DIR}/projectdata/validate)
target_link_libraries(pmg_staticreference_test PRIVATE Qt5::Core PowerComm::Data)
set_target_properties(pmg_staticreference_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME staticreference COMMAND pmg_staticreference_test)
set_tests_properties(staticreference PROPERTIES LABELS "unit;integration;validation")

# 状态门槛、导出列对齐、主站文件错误的可执行回归，不链接主程序。
add_executable(pmg_staticvalidationstate_test
    test/staticvalidationstatetest.cpp projectdata/validate/validationstate.cpp
    projectdata/validate/pointtablevalidator.cpp report/excelreportwriter.cpp pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    core/gatewaynetworkpolicy.cpp)
target_include_directories(pmg_staticvalidationstate_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_staticvalidationstate_test PRIVATE Qt5::Widgets PowerComm::Data QXlsx::QXlsx)
set_target_properties(pmg_staticvalidationstate_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME staticvalidationstate COMMAND pmg_staticvalidationstate_test)
set_tests_properties(staticvalidationstate PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    LABELS "unit;integration;validation")

# 只编译校验页面接口与报表，不构建/启动主程序。
add_library(pmg_staticvalidation_ui_compile_test OBJECT
    projectdata/validate/validationstate.cpp
    projectdata/import/rcdimportworker.cpp
    ui/controllers/validationcontroller.cpp
    ui/dialogs/mappingmanagerdialog.cpp
    report/excelreportwriter.cpp
    app/mainwindow.ui
    ui/dialogs/mappingmanagerdialog.h
    ui/dialogs/mappingmanagerdialog.ui
    tools/filediff/filediffdialog.h
    tools/filediff/filediffdialog.ui
)
target_include_directories(pmg_staticvalidation_ui_compile_test PRIVATE
    ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/core ${PROJECT_SOURCE_DIR}/app
    ${PROJECT_SOURCE_DIR}/ui/controllers ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/models ${PROJECT_SOURCE_DIR}/custom_widgets)
target_link_libraries(pmg_staticvalidation_ui_compile_test PRIVATE
    Qt5::Widgets Qt5::Sql Qt5::Network Qt5::Concurrent Qt5::Svg PowerComm::Data QXlsx::QXlsx)
set_target_properties(pmg_staticvalidation_ui_compile_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF)

# 既有冒烟测试接入 CTest
add_test(NAME iec104_smoke COMMAND pmg_104_smoke)

# SCD 版本/谱系解析单元测试（Edition 判定 / 厂商混合标记 / 校验 Warning）
add_executable(pmg_scdversion_test
    test/scdversiontest.cpp
)
target_include_directories(pmg_scdversion_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/models
)
target_link_libraries(pmg_scdversion_test PRIVATE
    Qt5::Core Qt5::Xml PowerComm::Data)
add_test(NAME scdversion COMMAND pmg_scdversion_test)

# ModeSlideShow 轮播选择器：布局计算、模式管理、索引切换。
add_executable(pmg_modeslideshow_test
    test/modeslideshowtest.cpp
    custom_widgets/modeslideshow/modecard.cpp
    custom_widgets/modeslideshow/modeslideshow.cpp
)
target_include_directories(pmg_modeslideshow_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/custom_widgets
    ${PROJECT_SOURCE_DIR}/custom_widgets/modeslideshow
)
target_link_libraries(pmg_modeslideshow_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Test)
set_target_properties(pmg_modeslideshow_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME modeslideshow COMMAND pmg_modeslideshow_test)

# 逐列过滤代理基类：单列/多列条件、大小写、空白修剪与边界输入。
add_executable(pmg_columnfilter_test
    test/columnfiltertest.cpp
    models/columnfilterproxymodel.cpp
)
target_include_directories(pmg_columnfilter_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/models
)
target_link_libraries(pmg_columnfilter_test PRIVATE Qt5::Core Qt5::Test)
set_target_properties(pmg_columnfilter_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME columnfilter COMMAND pmg_columnfilter_test)

# 过滤表头：清空时发出空条件，以及字体缩放后的高度自适应。
add_executable(pmg_filterheader_test
    test/filterheaderviewtest.cpp
    custom_widgets/filterheaderview.cpp
)
target_include_directories(pmg_filterheader_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/custom_widgets
)
target_link_libraries(pmg_filterheader_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Test)
set_target_properties(pmg_filterheader_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME filterheader COMMAND pmg_filterheader_test)

# 文件传输核心逻辑单元测试：状态机、按钮矩阵、格式化工具。
add_executable(pmg_filetransfercore_test
    test/filetransfercoretest.cpp
    tools/filetransfer/core/remotefileinfo.cpp
    tools/filetransfer/core/fileformatutil.cpp
    tools/filetransfer/core/filetransferstatemachine.cpp
)
target_include_directories(pmg_filetransfercore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_filetransfercore_test PRIVATE Qt5::Core)
set_target_properties(pmg_filetransfercore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME filetransfercore COMMAND pmg_filetransfercore_test)

# 文件传输生命周期回归：连接中关闭时必须安全停止协议线程并释放客户端。
add_executable(pmg_filetransferlifecycle_test
    test/filetransferlifecycletest.cpp
    tools/filetransfer/core/remotefileinfo.cpp
    tools/filetransfer/core/filetransferstatemachine.cpp
    tools/filetransfer/protocol/ifiletransferclient.cpp
    tools/filetransfer/protocol/filetransferfactory.cpp
    tools/filetransfer/protocol/iec104filetransferclient.cpp
    tools/filetransfer/protocol/iec61850filetransferclient.cpp
    tools/filetransfer/ui/filetransfercontroller.cpp
)
target_include_directories(pmg_filetransferlifecycle_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/tools/filetransfer/protocol
    ${PROJECT_SOURCE_DIR}/tools/filetransfer/ui
)
target_link_libraries(pmg_filetransferlifecycle_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_filetransferlifecycle_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME filetransferlifecycle COMMAND pmg_filetransferlifecycle_test)

# 网络排障输入策略：覆盖 IPv4、域名、IPv6 边界及命令注入文本。
add_executable(pmg_networktoolvalidation_test
    test/networktoolvalidationtest.cpp
    tools/networktool/core/networktoolvalidation.cpp
)
target_include_directories(pmg_networktoolvalidation_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_networktoolvalidation_test PRIVATE Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_networktoolvalidation_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME networktoolvalidation COMMAND pmg_networktoolvalidation_test)

# IEC 61850 A/B 双网纯策略：配置完整性、地址归属冲突和重叠地址边界。
add_executable(pmg_iec61850dualnetworkpolicy_test
    test/iec61850dualnetworkpolicytest.cpp
    core/iec61850dualnetworkpolicy.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_iec61850dualnetworkpolicy_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850dualnetworkpolicy_test PRIVATE Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_iec61850dualnetworkpolicy_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850dualnetworkpolicy COMMAND pmg_iec61850dualnetworkpolicy_test)

# IEC 61850 服务运行期 A/B 网健康状态：链路、别名与服务地址丢失判定。
add_executable(pmg_iec61850networkhealth_test
    test/iec61850networkhealthtest.cpp
    core/iec61850networkhealth.cpp
)
target_include_directories(pmg_iec61850networkhealth_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkhealth_test PRIVATE Qt5::Core Qt5::Test)
set_target_properties(pmg_iec61850networkhealth_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850networkhealth COMMAND pmg_iec61850networkhealth_test)

# IEC 61850 服务网络输入校验：覆盖正常、边界和异常 IPv4/掩码/双网配置。
add_executable(pmg_iec61850receiverconfig_test
    test/iec61850receiverconfigtest.cpp
    core/receivernetworkplan.cpp
    core/iec61850receiverconfig.cpp
    core/iec61850timesyncconfig.cpp
    core/iec61850networkvalidation.cpp
    core/iec61850clientreadinesspolicy.cpp
    ui/pages/network/iec61850receiverconfigwidget.cpp
    ui/pages/network/iec61850receiverconfigwidget.h
    ui/pages/network/iec61850receiverconfigwidget.ui
    custom_widgets/iec61850networkconfigwidget.cpp
    custom_widgets/iec61850networkconfigwidget.h
    custom_widgets/iec61850networkconfigwidget.ui
)
target_include_directories(pmg_iec61850receiverconfig_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850receiverconfig_test PRIVATE
    Qt5::Widgets Qt5::Network Qt5::Test)
set_target_properties(pmg_iec61850receiverconfig_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF)
add_test(NAME iec61850receiverconfig COMMAND pmg_iec61850receiverconfig_test)

# 假网络后端覆盖切换、恢复、中断及写后失败，不修改宿主机网卡。
add_executable(pmg_receivernetworktransaction_test
    core/linuxnetworkresourcecodec.cpp
    test/receivernetworktransactiontest.cpp
    core/managednetworktransaction.cpp
    core/receivernetworkplan.cpp
    core/iec61850receiverconfig.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_receivernetworktransaction_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_receivernetworktransaction_test PRIVATE Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_receivernetworktransaction_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME receivernetworktransaction COMMAND pmg_receivernetworktransaction_test)
set_tests_properties(receivernetworktransaction PROPERTIES TIMEOUT 30 LABELS "unit;integration")

# Windows 原生后端链接检查、只读系统冒烟及假后端事务回归；绝不配置测试机网卡。
add_executable(pmg_windowsreceivernetwork_test
    test/windowsreceivernetworktest.cpp
    platform/network/windowsnetworkbroker.cpp
    platform/timesync/iec61850timesyncservice.cpp
    platform/network/windowsnetworkstate.cpp
    platform/network/windowsnetworkrows.cpp
    platform/network/windowsreceivernetworkexecutor.cpp
    core/windowsnetworkresourcepolicy.cpp
    core/managednetworktransaction.cpp
    core/receivernetworkplan.cpp
    core/iec61850receiverconfig.cpp
    core/iec61850timesyncconfig.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_windowsreceivernetwork_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_windowsreceivernetwork_test PRIVATE
    PowerComm::TimeSync Qt5::Core Qt5::Network Qt5::Test)
if(WIN32)
    target_link_libraries(pmg_windowsreceivernetwork_test PRIVATE ws2_32 iphlpapi advapi32 shell32)
endif()
set_target_properties(pmg_windowsreceivernetwork_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME windowsreceivernetwork COMMAND pmg_windowsreceivernetwork_test)
set_tests_properties(windowsreceivernetwork PROPERTIES TIMEOUT 30 LABELS "unit;integration;smoke;read-only")

# 显式 opt-in 的隔离 namespace 冒烟；默认跳过，不操作宿主机网络。
add_executable(pmg_linuxreceivernetwork_smoke
    core/linuxnetworkresourcecodec.cpp
    test/linuxreceivernetworksmoketest.cpp
    platform/network/linuxreceivernetworkexecutor.cpp
    core/managednetworktransaction.cpp
    core/receivernetworkplan.cpp
    core/iec61850receiverconfig.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_linuxreceivernetwork_smoke PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_linuxreceivernetwork_smoke PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_linuxreceivernetwork_smoke PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME linuxreceivernetwork_smoke COMMAND pmg_linuxreceivernetwork_smoke)
set_tests_properties(linuxreceivernetwork_smoke PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77 LABELS "smoke;linux;opt-in")

add_executable(pmg_iec61850networkvalidation_test
    test/iec61850networkvalidationtest.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_iec61850networkvalidation_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkvalidation_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_iec61850networkvalidation_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850networkvalidation COMMAND pmg_iec61850networkvalidation_test)

# 独立工具网络弹窗 UI 回归：A/B 网切换必须保存离开侧输入并载入目标侧。
add_executable(pmg_iec61850networkconfigdialog_test
    test/iec61850networkconfigdialogtest.cpp
    tools/iec61850server/iec61850networkconfigdialog.cpp
    tools/iec61850server/iec61850networkconfigdialog.ui
    custom_widgets/iec61850networkconfigwidget.cpp
    custom_widgets/iec61850networkconfigwidget.ui
    core/iec61850networkvalidation.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_iec61850networkconfigdialog_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkconfigdialog_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Svg Qt5::Network Qt5::Test)
if(WIN32)
    target_link_libraries(pmg_iec61850networkconfigdialog_test PRIVATE ws2_32 iphlpapi)
endif()
set_target_properties(pmg_iec61850networkconfigdialog_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC ON)
add_test(NAME iec61850networkconfigdialog COMMAND pmg_iec61850networkconfigdialog_test)

# IEC 61850 网络请求构建纯逻辑：主 IP 取界面填写值、IED 侧 IP 作副 IP、
# 单网/双网分支与去重，主页面与独立服务端共用。
add_executable(pmg_iec61850networkrequestbuilder_test
    test/iec61850networkrequestbuildertest.cpp
    core/iec61850networkrequestbuilder.cpp
)
target_include_directories(pmg_iec61850networkrequestbuilder_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkrequestbuilder_test PRIVATE
    Qt5::Core Qt5::Test)
set_target_properties(pmg_iec61850networkrequestbuilder_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850networkrequestbuilder COMMAND pmg_iec61850networkrequestbuilder_test)

add_executable(pmg_channelconfigstoredualnetwork_test
    test/channelconfigstoredualnetworktest.cpp
    store/configuration/channelconfigstore.cpp
    core/iec61850receiverconfig.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_channelconfigstoredualnetwork_test PRIVATE
    ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/core ${PROJECT_SOURCE_DIR}/store)
target_link_libraries(pmg_channelconfigstoredualnetwork_test PRIVATE
    Qt5::Core Qt5::Sql Qt5::Network)
set_target_properties(pmg_channelconfigstoredualnetwork_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME channelconfigstoredualnetwork COMMAND pmg_channelconfigstoredualnetwork_test)

add_executable(pmg_excelimportoffset_test
    test/excelimportoffsettest.cpp
    projectdata/import/excelimportworker.cpp
    projectdata/mapping/mappingrebuild.cpp
    projectdata/matching/refmatcher.cpp
    core/gatewaynetworkpolicy.cpp
    store/pointdata/pointtablestore.cpp
    store/pointdata/mappingstore.cpp
    store/pointdata/iedstore.cpp
    store/configuration/pointtableimportconfigstore.cpp
    ui/dialogs/masteroffsetdialog.cpp
    ui/dialogs/masteroffsetdialog.ui
)
target_include_directories(pmg_excelimportoffset_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
    ${PROJECT_SOURCE_DIR}/projectdata/import
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(pmg_excelimportoffset_test PRIVATE
    PowerComm::Data
    QXlsx
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Sql)
set_target_properties(pmg_excelimportoffset_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF)
add_test(NAME excelimportoffset COMMAND pmg_excelimportoffset_test)

# 网络排障分层编译回归：验证 Controller、对话框、AutoUIC/MOC 的接口一致性。
add_library(pmg_networktool_compile_test OBJECT
    tools/networktool/core/networktoolservices.h
    tools/networktool/core/networktoolvalidation.cpp
    tools/networktool/ui/networktoolcontroller.cpp
    tools/networktool/ui/networktoolcontroller.h
    tools/networktool/ui/networktooldialog.cpp
    tools/networktool/ui/networktooldialog.h
    tools/networktool/ui/networktooldialog.ui
    tools/networktool/ui/networktoolsettingsdialog.cpp
    tools/networktool/ui/networktoolsettingsdialog.h
    tools/networktool/ui/networktoolsettingsdialog.ui
)
target_include_directories(pmg_networktool_compile_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui/controllers
    ${PROJECT_SOURCE_DIR}/ui/dialogs
)
target_link_libraries(pmg_networktool_compile_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network)
set_target_properties(pmg_networktool_compile_test PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC OFF)

# 为本地与 CI 运行提供稳定的分类和失败上限。协议冒烟涉及异步服务启动，
# 超时单独放宽；纯逻辑测试应在较短时间内完成。
set_tests_properties(
    pointtype projectmode pointtablestore sequenceforwardingengine sequenceforwardingstore sequenceforwardingreport corelogic historyeventparser scdvalidator storeintegration
    mappingrebuild scdversion iec61850clientdialog masterstationrowfilter
    modeslideshow columnfilter filterheader filetransfercore filetransferlifecycle
networktoolvalidation iec61850networkvalidation iec61850networkrequestbuilder
    PROPERTIES TIMEOUT 30 LABELS "unit"
)
set_tests_properties(sequenceforwardingengine sequenceforwardingpolicy sequenceforwardingstore
    PROPERTIES TIMEOUT 30 LABELS "unit;sequenceforwarding")
set_tests_properties(sequenceforwardingpersistence
    PROPERTIES TIMEOUT 30 LABELS "integration;sequenceforwarding")
set_tests_properties(sequenceforwardingreport sequenceforwardingpdfreport
    PROPERTIES TIMEOUT 30 LABELS "smoke;report;sequenceforwarding")
# 报告只绘制到文件，不显示窗口；Windows 使用已部署的 qwindows 插件。
if(WIN32)
    set_tests_properties(sequenceforwardingreport sequenceforwardingpdfreport sequenceforwardingtable
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
else()
    set_tests_properties(sequenceforwardingreport sequenceforwardingpdfreport sequenceforwardingtable
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
set_tests_properties(iec104_smoke PROPERTIES TIMEOUT 60 LABELS "smoke;protocol")
set_tests_properties(uibusiness PROPERTIES
    TIMEOUT 30
    LABELS "ui;model"
)
if(WIN32)
    set_tests_properties(uibusiness PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${DEP_ROOT}/bin/platforms")
else()
    set_tests_properties(uibusiness PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
set_tests_properties(modeslideshow PROPERTIES
    TIMEOUT 30
    LABELS "ui;widget"
    ENVIRONMENT "QT_QPA_PLATFORM=windows"
)
set_tests_properties(filterheader PROPERTIES
    TIMEOUT 30
    LABELS "ui;widget"
    ENVIRONMENT "QT_QPA_PLATFORM=windows"
)
if(WIN32)
    # 当前 Qt 5 Windows 部署仅包含 qwindows 平台插件，offscreen 会卡在初始化。
    set_tests_properties(iec61850clientdialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${DEP_ROOT}/bin/platforms"
    )
    # 多配置生成器把测试程序放在 bin/Release，而 Qt 运行库部署在 bin。
    set_property(TEST iec61850clientdialog iec61850reportdecoder
        PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:${DEP_ROOT}/bin")
    set_tests_properties(iec61850networkconfigdialog iec61850receiverconfig PROPERTIES
        TIMEOUT 30 LABELS "ui;widget"
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${DEP_ROOT}/bin/platforms"
    )
else()
    set_tests_properties(iec61850clientdialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    set_tests_properties(iec61850networkconfigdialog iec61850receiverconfig PROPERTIES
        TIMEOUT 30 LABELS "ui;widget"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif()

# 左右网络控件与方案生成在同一回归内联动验证，保留上面的 UI 平台设置。
set_property(TEST iec61850receiverconfig APPEND PROPERTY LABELS integration)

# 构建树直接运行数据库测试时，QSQLITE 尚未由 windeployqt 复制到输出目录。
# 从 Qt5_DIR 推导原始插件目录，保证测试不依赖打包步骤。
get_filename_component(_qt5_root "${Qt5_DIR}/../../.." ABSOLUTE)
set(_qt5_plugin_dir "${_qt5_root}/plugins")
if(EXISTS "${_qt5_plugin_dir}")
    set_tests_properties(mappingrebuild storeintegration sequenceforwardingstore sequenceforwardingpersistence PROPERTIES
        ENVIRONMENT "QT_PLUGIN_PATH=${_qt5_plugin_dir}"
    )
endif()
