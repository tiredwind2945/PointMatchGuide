# Shared by the Qt 6 application and its independent tests; no Qt Widgets dependency.
get_filename_component(PMG_QML_SOURCE_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(PMG_QML_APPLICATION_SOURCES ${PMG_QML_SOURCE_ROOT}/app/qmlmain.cpp)
include(${CMAKE_CURRENT_LIST_DIR}/qmldatadependencies.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/qmlloggingdependencies.cmake)
# QZipWriter/QZipReader need Qt private headers in the workflow and its test entries.
if(NOT TARGET Qt6::GuiPrivate)
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()
# The Store-only regression target also consumes the public point-type header.
find_path(PMG_QML_POWERCOMM_INCLUDE_DIR powercomm/common/pointtype.h
    HINTS "${PMG_QML_POWERCOMM_SOURCE_DIR}/include"
    REQUIRED)
set(PMG_QML_PERFORMANCE_SOURCES
    ${PMG_QML_SOURCE_ROOT}/logging/performancemonitor.cpp
    ${PMG_QML_SOURCE_ROOT}/logging/performancemonitor.h
    ${PMG_QML_SOURCE_ROOT}/logging/performancelog.cpp
    ${PMG_QML_SOURCE_ROOT}/logging/performancelog.h
    ${PMG_QML_SOURCE_ROOT}/platform/diagnostics/processmetrics.cpp
    ${PMG_QML_SOURCE_ROOT}/platform/diagnostics/processmetrics.h)
# Independent module implementations are compiled once for the product and regressions.
# Keep their Qt dependencies small so rule tests do not pull in the workflow or protocols.
function(pmg_add_shared_module target)
    set(sources ${ARGN})
    list(TRANSFORM sources PREPEND "${PMG_QML_SOURCE_ROOT}/")
    add_library(${target} STATIC EXCLUDE_FROM_ALL ${sources})
    target_include_directories(${target} PUBLIC ${PMG_QML_SOURCE_ROOT} ${PMG_QML_POWERCOMM_INCLUDE_DIR})
    target_compile_features(${target} PUBLIC cxx_std_17)
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
    target_link_libraries(${target} PUBLIC Qt6::Core)
    set_target_properties(${target} PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    set(PMG_SHARED_MODULE_SOURCES ${PMG_SHARED_MODULE_SOURCES} ${sources} PARENT_SCOPE)
    set(PMG_SHARED_MODULE_TARGETS ${PMG_SHARED_MODULE_TARGETS} ${target} PARENT_SCOPE)
endfunction()
pmg_add_shared_module(pmg_network_rules
    platform/network/common/networkdhcpconfiguration.cpp
    platform/network/common/networkstaticconfiguration.cpp
    platform/network/common/iec61850dualnetworkpolicy.cpp
    platform/network/common/iec61850networkvalidation.cpp
    platform/network/common/iec61850receiverconfig.cpp
    platform/network/common/iec61850timesyncconfig.cpp
    platform/network/common/receivernetworkplan.cpp)
pmg_add_shared_module(pmg_reference_rules
    projectdata/matching/refmatcher.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp)
pmg_add_shared_module(pmg_point_name_rules
    projectdata/matching/powerdictmanager.cpp
    projectdata/matching/powerpointenginepro.cpp)
pmg_add_shared_module(pmg_scd_validation
    projectdata/validate/scdvalidator.cpp)
pmg_add_shared_module(pmg_point_table_store
    store/pointdata/pointtablestore.cpp
    store/pointdata/baystore.cpp
    store/pointdata/baystore.h
    store/pointdata/bayrecords.h)
pmg_add_shared_module(pmg_store_schema
    store/metadata/storeschema.h
    store/metadata/storeschema.cpp)
pmg_add_shared_module(pmg_project_mode
    pointmatch/common/core/projectmode.cpp)
pmg_add_shared_module(pmg_mms_reference_index
    simulation/mmsreferenceindex.cpp)
pmg_add_shared_module(pmg_report_integrity
    report/reportintegrity.cpp)
pmg_add_shared_module(pmg_sequence_mapping
    pointmatch/sequenceforwarding/core/sequenceforwardingmapping.cpp)
target_link_libraries(pmg_network_rules PUBLIC Qt6::Network)
target_link_libraries(pmg_store_schema PUBLIC Qt6::Sql)
target_link_libraries(pmg_point_table_store PUBLIC pmg_store_schema)
target_link_libraries(pmg_scd_validation PUBLIC pmg_reference_rules)
target_link_libraries(pmg_sequence_mapping PUBLIC pmg_reference_rules)

function(pmg_configure_qml_workflow target)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT WIN32)
        message(FATAL_ERROR "The application supports Linux and Windows demo builds only.")
    endif()
    target_sources(${target} PRIVATE
        ${PMG_QML_SOURCE_ROOT}/logging/communication/communicationlogcopytext.h
        ${PMG_QML_SOURCE_ROOT}/logging/communication/communicationlogexportcoordinator.cpp
        ${PMG_QML_SOURCE_ROOT}/logging/communication/communicationlogexportcoordinator.h
        ${PMG_QML_SOURCE_ROOT}/logging/communication/communicationlogexporter.cpp
        ${PMG_QML_SOURCE_ROOT}/logging/communication/communicationlogexporter.h
        ${PMG_QML_SOURCE_ROOT}/logging/communication/communicationlogjson.h
        ${PMG_QML_SOURCE_ROOT}/logging/communication/communicationlogrecorder.cpp
        ${PMG_QML_SOURCE_ROOT}/logging/communication/communicationlogrecorder.h
        ${PMG_QML_SOURCE_ROOT}/logging/communication/communicationlogrecords.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/communicationlogmodels.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/communicationlogmodels.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/communicationdiagnosticsstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/communicationlogcontroller.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/communicationdiagnosticsstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/communicationlogcontroller.cpp
        ${PMG_QML_SOURCE_ROOT}/integration/powercomm/iec104logrecords.cpp
        ${PMG_QML_SOURCE_ROOT}/integration/powercomm/iec104logrecords.h
        ${PMG_QML_SOURCE_ROOT}/simulation/iec104triage.cpp
        ${PMG_QML_SOURCE_ROOT}/simulation/iec104triage.h
        ${PMG_QML_SOURCE_ROOT}/simulation/iec61850triage.cpp
        ${PMG_QML_SOURCE_ROOT}/simulation/iec61850triage.h
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/communicationpointrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/communicationpointrepository.h

        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/displaytools.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/workbenchtoolbar.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/workbenchviewport.qml
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/bayrepository.h
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/bayrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/filecontentmodel.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/filecontentmodel.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/loglistmodel.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/loglistmodel.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/masterstationvalues.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/masterstationvalues.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/masterstationlogmodel.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/masterstationlogmodel.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/filetransfer/sftptransfer.h
        ${PMG_QML_SOURCE_ROOT}/platform/filetransfer/sftptransfer.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/filetransferstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/filetransferstate.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/report/preacceptancereportbuilder.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/report/preacceptancereportbuilder.cpp

        ${PMG_QML_SOURCE_ROOT}/ui/context/workflowprerequisites.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/preacceptancestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/preacceptancestate.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/preacceptancetypes.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/preacceptancestore.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/preacceptancestore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/preacceptancerepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/preacceptancerepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/core/preacceptancepolicy.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/core/preacceptancepolicy.cpp

        ${PMG_QML_SOURCE_ROOT}/projectdata/compare/filedifference.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/compare/filedifference.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/mapping/mappingmaintenance.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/mapping/mappingmaintenance.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/report/staticreportexport.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/report/staticreportexport.cpp
        ${PMG_QML_SOURCE_ROOT}/report/tablereportwriter.h
        ${PMG_QML_SOURCE_ROOT}/report/tablereportwriter.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/bayassignmentstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/bayassignmentstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/mappingpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/mappingpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/filecomparisonstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/filecomparisonstate.cpp

        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/store/masterstationrepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/store/masterstationrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwardingmapping.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/store/sequencemanualrepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/store/sequencemanualrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/masterstationpointmatchstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/masterstationpointmatchstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/masterstationtaskstate.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/core/masterstationtask.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/sequencemanualstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/sequencemanualstate.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/projectdatabase.h
        ${PMG_QML_SOURCE_ROOT}/store/metadata/projectdatabase.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/models/pointmatchtablemodel.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/models/pointmatchtablemodel.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/report/masterstationreportbuilder.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/report/masterstationreportbuilder.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.cpp
        ${PMG_QML_PERFORMANCE_SOURCES}
        ${PMG_QML_SOURCE_ROOT}/store/metadata/accountrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/accountrepository.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/accountstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/accountstate.h
        ${PMG_QML_SOURCE_ROOT}/logging/logarchive.cpp
        ${PMG_QML_SOURCE_ROOT}/logging/logarchive.h
        ${PMG_QML_SOURCE_ROOT}/logging/logrecord.cpp
        ${PMG_QML_SOURCE_ROOT}/logging/logrecord.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/logexportstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/logexportstate.h
        ${PMG_QML_SOURCE_ROOT}/logging/logconfiguration.cpp
        ${PMG_QML_SOURCE_ROOT}/logging/logconfiguration.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/logpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/logpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/masterstationdiagnostics.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/masterstationdiagnostics.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/masterstationcommandstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/masterstationcommandstate.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/masterstationpointrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/masterstationpointrepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/ui/masterstationpointimport.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/ui/masterstationpointimport.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/masterstationmonitor.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/masterstationmonitor.h
        ${PMG_QML_SOURCE_ROOT}/store/facade/projectsessionrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/facade/projectsessionrepository.h
        ${PMG_QML_SOURCE_ROOT}/store/metadata/recentprojectrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/recentprojectrepository.h
        ${PMG_QML_SOURCE_ROOT}/store/facade/projectmaintenancerepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/facade/projectmaintenancerepository.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/filecontenttask.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/filecontenttask.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/projectmanagementstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/projectmanagementstate.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwarding.cpp

        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportdata.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportreader.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportreader.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportexport.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportexport.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportmodel.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportmodel.h
        ${PMG_QML_SOURCE_ROOT}/report/reportexcelwriter.cpp
        ${PMG_QML_SOURCE_ROOT}/report/reportexcelwriter.h
        ${PMG_QML_SOURCE_ROOT}/report/reportpdfwriter.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/configstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/passwordsecurity.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/reportauditstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/reportauditstore.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/reportpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/reportpagestate.h

        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/backendverifier.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationautoyx.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationautoyx.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationautosummary.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationautosummary.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationautoprojection.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationautoprojection.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/models/stationautomodel.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/models/stationautomodel.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/stationautorepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/stationautorepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/stationcapturewritelock.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/stationremoteautostate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/stationremoteautostate.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/backendverifier.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/backendverificationtypes.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/backendverificationstore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/backendverificationstore.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/backendverificationrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/backendverificationrepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/ui/backendverificationtask.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/ui/backendverificationtask.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/models/backendverificationmodel.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/models/backendverificationmodel.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/report/backendverificationexport.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/report/backendverificationexport.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/backendverificationstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/backendverificationstate.h

        ${PMG_QML_SOURCE_ROOT}/simulation/mmsreferenceindex.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/simulationpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/simulationpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/qmlpointmatchtransport.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/qmlpointmatchtransport.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationremotecheckdata.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/yxautoresetpolicy.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/yxautoresetpolicy.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationsequence.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationsequence.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/simulationsequence.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/simulationsoecapture.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/yxbatch.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/yxbatch.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/yxbatchstore.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/yxbatchstore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/yxcompositepolicy.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/yxcompositepolicy.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/yxstrategy.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/yxstrategy.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/yxstrategystore.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/yxstrategystore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationremotecheckengine.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationremotecheckengine.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/ui/stationremotecheckasyncdata.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/ui/stationremotecheckasyncdata.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/stationremotecheckrepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/stationremotecheckrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/models/stationremotetablemodel.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/models/stationremotetablemodel.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/core/pointmatchtransport.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/core/ptmverifier.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/core/ptmverifier.h
        ${PMG_QML_SOURCE_ROOT}/store/configuration/pointmatchconfigstore.cpp
        ${PMG_QML_SOURCE_ROOT}/logging/logcategories.cpp

        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/networkpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/networkpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/networkdevicestate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/networkiedmodel.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/models/networkiedmodel.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/receivernetworkhelper.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/qmlnetworkoperation.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850dualnetworkpolicy.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850networkvalidation.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850receiverconfig.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850timesyncconfig.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/receivernetworkplan.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/managednetworktransaction.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/managednetworktransaction.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/networkinterfacerebuild.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/networkinterfacerebuild.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/managednetworkrecovery.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/managednetworkrecovery.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/networkinterfacequery.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/networkinterfacequery.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/networkdhcpconfiguration.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/networkstaticconfiguration.h
        ${PMG_QML_SOURCE_ROOT}/platform/privilege/privilegedsockettransfer.h
        ${PMG_QML_SOURCE_ROOT}/platform/privilege/privilegedsockettransfer.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/privilege/privilegedprocesslauncher.h
        ${PMG_QML_SOURCE_ROOT}/platform/privilege/privilegedprocesslauncher.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/timesync/iec61850timesyncservice.h
        ${PMG_QML_SOURCE_ROOT}/platform/timesync/iec61850timesyncservice.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/timesync/continuoussntprunner.h
        ${PMG_QML_SOURCE_ROOT}/platform/timesync/continuoussntprunner.cpp
        ${PMG_QML_SOURCE_ROOT}/store/configuration/channelconfigstore.h
        ${PMG_QML_SOURCE_ROOT}/store/configuration/channelconfigstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/configuration/channelconfigrepository.h
        ${PMG_QML_SOURCE_ROOT}/store/configuration/channelconfigrepository.cpp

        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/menu.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/menuitem.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/menuseparator.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/menubackground.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/networkdevicepanel.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/filecheckpanel.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/coherencepanel.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/projectmodediagram.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/projectmodediagrams.js
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/validationpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/validationpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/validationtask.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/validationtask.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/coherencecheckworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/coherencecheckworker.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/filevalidationworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/filevalidationworker.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/scdvalidator.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/rcdvalidator.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/rcdvalidator.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/mappingvalidator.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/mappingvalidator.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/pointtablevalidator.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/pointtablevalidator.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/cimevalidator.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/cimevalidator.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/signalreferencecheck.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/signalreferencecheck.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/validationstate.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/validationstate.cpp

        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/importpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/importpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/projectcreationtask.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/projectcreationtask.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/engineeringimporttask.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/engineeringimporttask.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/scdwriteworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/scdwriteworker.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/rcdimportworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/rcdimportworker.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/excelimportworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/excelimportworker.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/rcdpointtablepreview.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/masterpointtablepreview.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/mapping/mappingrebuild.cpp
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/iedstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/mappingstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/configuration/pointtableimportconfigstore.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/cimeimporttask.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/cimeimporttask.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/cimeimportworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/cimeimportworker.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/projectoverviewreader.h
        ${PMG_QML_SOURCE_ROOT}/store/metadata/projectoverviewreader.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/reacceptancestore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/reacceptancestore.h
        ${PMG_QML_SOURCE_ROOT}/store/metadata/projectstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/filecontentreader.h
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/filecontentreader.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/filecontentstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/filecontentstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/workflowstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/workflowstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/documentationstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/states/documentationstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/documentationwindow.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/mappingwindow.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/filecomparisonwindow.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/markdowndocumentstyle.h
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/markdowndocumentstyle.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/quickwindowchrome.h
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/quickwindowchrome.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/tableclipboard.h
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/tableclipboard.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/tablecopymenu.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/tablecopyhandler.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/windowchrome.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/spinbox.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/scrollbar.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/checkbox.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/qmldir
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/button.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/themeddialog.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/promptdialog.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/dialogfooter.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/field.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/combo.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/tab.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/segmented.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/connectionstatus.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/displayfilter.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/appbutton.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/appcheckbox.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/appcombobox.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/appdialog.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/appmenu.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/appmenuitem.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/appscrollbar.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/apptextfield.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/apptoolbutton.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/modernicon.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/panel.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/qmldir
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/powercomm/theme.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/communicationlogpanel.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/communicationtriageview.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/communicationlogwindow.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/mmsaccesspanel.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/pages/mmsdiagnosticswindow.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/workflow.qrc)
    if(WIN32)
        target_sources(${target} PRIVATE
            ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkoperation.cpp
            ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkinterfacequery.cpp)
        target_compile_definitions(${target} PUBLIC PMG_WINDOWS_DEMO=1)
    else()
        target_sources(${target} PRIVATE
            ${PMG_QML_SOURCE_ROOT}/platform/network/common/receivernetworkhelper.cpp
            ${PMG_QML_SOURCE_ROOT}/platform/network/common/qmlnetworkoperation.cpp
            ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxreceivernetworkexecutor.h
            ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxreceivernetworkexecutor.cpp
            ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxinterfacerebuild.h
            ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxinterfacerebuild.cpp
            ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxnetworkresourcecodec.h
            ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxnetworkresourcecodec.cpp
            ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxnetworkinterfacequery.cpp)
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
    target_link_libraries(${target} PUBLIC ${PMG_SHARED_MODULE_TARGETS})
    target_link_libraries(${target} PUBLIC Qt6::GuiPrivate PowerComm::Logging PowerComm::IEC104 PowerComm::IEC61850Server PowerComm::TimeSync)
    target_include_directories(${target} PUBLIC ${PMG_QML_SOURCE_ROOT} ${PMG_QML_POWERCOMM_INCLUDE_DIR})
    target_compile_features(${target} PUBLIC cxx_std_17)
    target_compile_definitions(${target} PUBLIC POINTMATCH_ENABLE_TEST_SECURITY=$<BOOL:${POINTMATCH_ENABLE_TEST_SECURITY}>)
    target_link_libraries(${target} PUBLIC Qt6::Quick Qt6::QuickControls2 Qt6::Svg Qt6::Sql Qt6::Concurrent Qt6::QuickDialogs2 PowerComm::Data QXlsx::QXlsx)
    set_target_properties(${target} PROPERTIES AUTOMOC ON AUTORCC ON)

endfunction()

# Link the objects directly so QRC and meta-object registration cannot be discarded.
# Security settings are shared within one build directory; ON/OFF use separate builds.
add_library(pmg_qml_workflow OBJECT EXCLUDE_FROM_ALL)
pmg_configure_qml_workflow(pmg_qml_workflow)
function(pmg_add_qml_workflow target)
    target_link_libraries(${target} PRIVATE pmg_qml_workflow)
    set_target_properties(${target} PROPERTIES AUTOMOC ON AUTORCC ON)
endfunction()
