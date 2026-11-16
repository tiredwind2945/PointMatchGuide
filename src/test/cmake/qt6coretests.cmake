# Business regressions retained after retiring the Widgets application. This list is
# shared by the Qt 6 product's BUILD_TESTING and the independent qmlshell test entry.
set(PMG_QT6_CORE_TEST_SOURCES
    logging/logconfiguration.cpp logging/logcategories.cpp
    logging/performancelog.cpp logging/performancemonitor.cpp
    platform/diagnostics/processmetrics.cpp
    platform/network/common/networkdhcpconfiguration.cpp
    platform/network/common/networkstaticconfiguration.cpp
    platform/network/common/iec61850dualnetworkpolicy.cpp
    platform/network/common/iec61850networkvalidation.cpp
    platform/network/common/iec61850receiverconfig.cpp
    platform/network/common/iec61850timesyncconfig.cpp
    platform/network/common/receivernetworkplan.cpp
    platform/network/common/managednetworktransaction.cpp
    platform/network/common/networkinterfacerebuild.cpp
    platform/network/common/managednetworkrecovery.cpp
    platform/network/linux/linuxnetworkresourcecodec.cpp
    platform/network/linux/linuxreceivernetworkexecutor.cpp
    platform/network/linux/linuxinterfacerebuild.cpp
    platform/privilege/privilegedprocesslauncher.cpp
    platform/privilege/privilegedsockettransfer.cpp
    platform/timesync/iec61850timesyncservice.cpp
    store/metadata/configstore.cpp store/metadata/passwordsecurity.cpp
    store/metadata/reacceptancestore.cpp
    store/metadata/projectstore.cpp store/pointdata/iedstore.cpp
    store/pointdata/pointtablestore.cpp store/pointdata/mappingstore.cpp
    store/configuration/channelconfigstore.cpp
    store/configuration/pointmatchconfigstore.cpp
    store/configuration/pointtableimportconfigstore.cpp
    projectdata/import/excelimportworker.cpp
    projectdata/import/rcdimportworker.cpp
    projectdata/import/masterpointtablepreview.cpp
    projectdata/import/rcdpointtablepreview.cpp
    projectdata/mapping/mappingrebuild.cpp
    projectdata/matching/refmatcher.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp
    projectdata/matching/powerdictmanager.cpp
    projectdata/matching/powerpointenginepro.cpp
    projectdata/validate/scdvalidator.cpp
    projectdata/validate/rcdvalidator.cpp
    projectdata/validate/mappingvalidator.cpp
    projectdata/validate/signalreferencecheck.cpp
    projectdata/validate/validationstate.cpp
    projectdata/validate/pointtablevalidator.cpp
    pointmatch/common/core/projectmode.cpp
    pointmatch/common/core/ptmverifier.cpp
    pointmatch/common/core/pointmatchtransport.h
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    pointmatch/masterstationpointmatch/report/masterstationreportbuilder.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp
    pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.cpp
    pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.cpp
    pointmatch/stationremotecheck/core/backendverifier.cpp
    pointmatch/stationremotecheck/store/backendverificationstore.cpp)
list(TRANSFORM PMG_QT6_CORE_TEST_SOURCES PREPEND "${PMG_SOURCE_ROOT}/")
list(REMOVE_ITEM PMG_QT6_CORE_TEST_SOURCES ${PMG_SHARED_MODULE_SOURCES})
add_library(pmg_qt6core_test_support STATIC ${PMG_QT6_CORE_TEST_SOURCES})
target_link_libraries(pmg_qt6core_test_support PUBLIC
    pmg_network_rules pmg_reference_rules pmg_point_name_rules pmg_scd_validation
    pmg_point_table_store pmg_project_mode)
target_include_directories(pmg_qt6core_test_support PUBLIC
    ${PMG_SOURCE_ROOT} ${PMG_QML_POWERCOMM_INCLUDE_DIR})
target_compile_features(pmg_qt6core_test_support PUBLIC cxx_std_17)
target_link_libraries(pmg_qt6core_test_support PUBLIC
    Qt6::Core Qt6::Gui Qt6::Sql Qt6::Network Qt6::Concurrent
    PowerComm::Data PowerComm::Logging PowerComm::TimeSync QXlsx::QXlsx)
set_target_properties(pmg_qt6core_test_support PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)


function(pmg_add_qt6_rule_test name source)
    add_executable(pmg_${name}_test "${PMG_SOURCE_ROOT}/test/${source}" ${ARGN})
    target_include_directories(pmg_${name}_test PRIVATE
        ${PMG_SOURCE_ROOT} ${PMG_QML_POWERCOMM_INCLUDE_DIR})
    target_compile_features(pmg_${name}_test PRIVATE cxx_std_17)
    target_link_libraries(pmg_${name}_test PRIVATE Qt6::Core Qt6::Test)

    set_target_properties(pmg_${name}_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC ON)
    add_test(NAME ${name} COMMAND pmg_${name}_test)
    set_tests_properties(${name} PROPERTIES TIMEOUT 60 LABELS "core;qt6"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endfunction()

function(pmg_add_qt6_core_test name source)
    pmg_add_qt6_rule_test(${name} ${source} ${ARGN})
    target_link_libraries(pmg_${name}_test PRIVATE pmg_qt6core_test_support)
endfunction()

pmg_add_qt6_core_test(loggingintegration logging/asynclogwritertest.cpp)
pmg_add_qt6_rule_test(networkdhcpconfiguration platform/network/networkdhcpconfigurationtest.cpp)
target_link_libraries(pmg_networkdhcpconfiguration_test PRIVATE pmg_network_rules)
pmg_add_qt6_rule_test(networkstaticconfiguration platform/network/networkstaticconfigurationtest.cpp)
target_link_libraries(pmg_networkstaticconfiguration_test PRIVATE pmg_network_rules)
pmg_add_qt6_rule_test(networkinterfacerebuild platform/network/networkinterfacerebuildtest.cpp
    ${PMG_SOURCE_ROOT}/platform/network/common/networkinterfacerebuild.cpp)
target_link_libraries(pmg_networkinterfacerebuild_test PRIVATE pmg_network_rules)
pmg_add_qt6_rule_test(linuxinterfacerebuild platform/network/linuxinterfacerebuildtest.cpp
    ${PMG_SOURCE_ROOT}/platform/network/linux/linuxinterfacerebuild.cpp
    ${PMG_SOURCE_ROOT}/platform/network/common/networkinterfacerebuild.cpp
    ${PMG_SOURCE_ROOT}/platform/network/common/managednetworkrecovery.cpp)
target_link_libraries(pmg_linuxinterfacerebuild_test PRIVATE pmg_network_rules)
pmg_add_qt6_rule_test(linuxinterfacerebuild_kernel platform/network/linuxinterfacerebuildkerneltest.cpp
    ${PMG_SOURCE_ROOT}/platform/network/linux/linuxinterfacerebuild.cpp
    ${PMG_SOURCE_ROOT}/platform/network/common/networkinterfacerebuild.cpp
    ${PMG_SOURCE_ROOT}/platform/network/common/managednetworkrecovery.cpp)
target_link_libraries(pmg_linuxinterfacerebuild_kernel_test PRIVATE pmg_network_rules)
set_tests_properties(linuxinterfacerebuild_kernel PROPERTIES SKIP_RETURN_CODE 77 LABELS "network;linux;opt-in")

pmg_add_qt6_core_test(privilegedlaunch platform/network/privilegedlaunchtest.cpp)
pmg_add_qt6_core_test(privilegedsockettransfer platform/network/privilegedsockettransfertest.cpp)
pmg_add_qt6_rule_test(iec61850dualnetworkpolicy platform/network/iec61850dualnetworkpolicytest.cpp)
target_link_libraries(pmg_iec61850dualnetworkpolicy_test PRIVATE pmg_network_rules)
pmg_add_qt6_rule_test(iec61850networkvalidation platform/network/iec61850networkvalidationtest.cpp)
target_link_libraries(pmg_iec61850networkvalidation_test PRIVATE pmg_network_rules)
pmg_add_qt6_rule_test(iec61850receiverconfig platform/network/iec61850receiverconfigtest.cpp)
target_link_libraries(pmg_iec61850receiverconfig_test PRIVATE pmg_network_rules)
pmg_add_qt6_core_test(receivernetworktransaction platform/network/receivernetworktransactiontest.cpp)
pmg_add_qt6_core_test(managednetworkrecovery platform/network/managednetworkrecoverytest.cpp)
pmg_add_qt6_core_test(linuxreceivernetwork_smoke platform/network/linuxreceivernetworksmoketest.cpp)
set_tests_properties(linuxreceivernetwork_smoke PROPERTIES
    TIMEOUT 60 SKIP_RETURN_CODE 77 LABELS "smoke;linux;opt-in;qt6")
add_test(NAME linuxreceiverexistingaddress COMMAND pmg_linuxreceivernetwork_smoke_test --existing-address)
set_tests_properties(linuxreceiverexistingaddress PROPERTIES
    TIMEOUT 60 SKIP_RETURN_CODE 77 LABELS "smoke;linux;opt-in;qt6")

pmg_add_qt6_core_test(storeintegration store/storeintegrationtest.cpp)
pmg_add_qt6_core_test(baystore store/baystoretest.cpp
    ${PMG_SOURCE_ROOT}/store/pointdata/bayrepository.cpp
    ${PMG_SOURCE_ROOT}/store/metadata/projectdatabase.cpp)
pmg_add_qt6_core_test(channelconfigstoredualnetwork store/channelconfigstoredualnetworktest.cpp)
pmg_add_qt6_core_test(channelconfigunified store/channelconfigunifiedtest.cpp
    ${PMG_SOURCE_ROOT}/store/configuration/channelconfigrepository.cpp)
pmg_add_qt6_rule_test(pointtype projectdata/pointtypetest.cpp)
pmg_add_qt6_rule_test(mmsreferenceindex simulation/mmsreferenceindextest.cpp)
target_link_libraries(pmg_mmsreferenceindex_test PRIVATE pmg_mms_reference_index)
pmg_add_qt6_rule_test(powerpointmatching projectdata/powerpointmatchingtest.cpp
    "${PMG_SOURCE_ROOT}/ui/qml/workflow.qrc")
target_link_libraries(pmg_powerpointmatching_test PRIVATE pmg_point_name_rules)
pmg_add_qt6_core_test(importdatabaseconnection projectdata/importdatabaseconnectiontest.cpp)
pmg_add_qt6_core_test(historyeventparser projectdata/historyeventparsertest.cpp)
pmg_add_qt6_core_test(rcdparser projectdata/rcdparsertest.cpp)
pmg_add_qt6_rule_test(scdvalidator projectdata/scdvalidatortest.cpp)
target_link_libraries(pmg_scdvalidator_test PRIVATE pmg_scd_validation)
pmg_add_qt6_core_test(mappingrebuild projectdata/mappingrebuildtest.cpp "${PMG_SOURCE_ROOT}/ui/qml/workflow.qrc")
pmg_add_qt6_core_test(staticreference projectdata/staticreferencetest.cpp)
pmg_add_qt6_core_test(staticvalidationstate projectdata/staticvalidationstatetest.cpp)
pmg_add_qt6_core_test(scdversion projectdata/scdversiontest.cpp)
pmg_add_qt6_core_test(excelimportoffset projectdata/excelimportoffsettest.cpp)
set_property(TARGET pmg_excelimportoffset_test APPEND PROPERTY LINK_DEPENDS
    "${PMG_SOURCE_ROOT}/test/projectdata/legacymasterpoints.xls")
add_custom_command(TARGET pmg_excelimportoffset_test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PMG_SOURCE_ROOT}/test/projectdata/legacymasterpoints.xls"
        "$<TARGET_FILE_DIR:pmg_excelimportoffset_test>/legacy-master-points.xls")
pmg_add_qt6_core_test(rcdimportoffset projectdata/rcdimportoffsettest.cpp)

pmg_add_qt6_rule_test(projectmode pointmatch/projectmodetest.cpp)
target_link_libraries(pmg_projectmode_test PRIVATE pmg_project_mode)
pmg_add_qt6_core_test(corelogic pointmatch/corelogictest.cpp "${PMG_SOURCE_ROOT}/ui/qml/workflow.qrc")
pmg_add_qt6_core_test(masterstationpointmatchstore pointmatch/masterstationpointmatchstoretest.cpp
    ${PMG_SOURCE_ROOT}/pointmatch/masterstationpointmatch/store/masterstationrepository.cpp
    ${PMG_SOURCE_ROOT}/store/metadata/projectdatabase.cpp)
pmg_add_qt6_core_test(masterstationreportbuilder pointmatch/masterstationreportbuildertest.cpp)
pmg_add_qt6_core_test(pointmatchconfigstore pointmatch/pointmatchconfigstoretest.cpp)
pmg_add_qt6_rule_test(pointmatchselection pointmatch/pointmatchselectiontest.cpp)
pmg_add_qt6_rule_test(stationremotecheckpolicy pointmatch/stationremotecheckpolicytest.cpp)
pmg_add_qt6_core_test(backendverificationstore pointmatch/backendverificationstoretest.cpp)
pmg_add_qt6_core_test(sequenceforwardingstore pointmatch/sequenceforwardingstoretest.cpp)
pmg_add_qt6_core_test(sequenceforwardingreport pointmatch/sequenceforwardingreporttest.cpp)
pmg_add_qt6_rule_test(simu104commandpolicy simulation/simu104commandpolicytest.cpp)
pmg_add_qt6_rule_test(reportintegrity report/reportintegritytest.cpp)
target_link_libraries(pmg_reportintegrity_test PRIVATE pmg_report_integrity)
pmg_add_qt6_rule_test(sequenceforwardingmapping pointmatch/sequenceforwardingmappingtest.cpp)
target_link_libraries(pmg_sequenceforwardingmapping_test PRIVATE pmg_sequence_mapping)
